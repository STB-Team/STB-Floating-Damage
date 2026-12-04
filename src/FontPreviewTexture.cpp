#include "PCH.h"
#include "FontPreviewTexture.h"
#include "SwfFontSample.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>

namespace FontPreviewTexture
{
	namespace
	{
		using namespace REX::W32;
		using Texture = REX::W32::ID3D11Texture2D;
		using ShaderView = REX::W32::ID3D11ShaderResourceView;
		using SwfFontSample::Edge;
		constexpr int supersample = 8;
		// Один растр на образец: анимация меняет размер квада, а не пересоздает SRV.
		constexpr float pixelsPerEm = 96.f;

		struct Release
		{
			template <class T>
			void operator()(T* object) const { object->Release(); }
		};

		struct Raster
		{
			std::unique_ptr<ShaderView, Release> view;
			int width{}, height{};
		};

		struct Entry
		{
			std::string family;
			unsigned style;
			std::string sample;
			Raster raster;
		};

		std::vector<Entry> cache;
		ID3D11Device* cacheDevice = nullptr;
		bool invalidated = false;

		Raster Rasterize(ID3D11Device& device, std::span<const Edge> edges)
		{
			if (edges.empty()) return {};
			float left = edges.front().x0, right = left;
			float top = edges.front().y0, bottom = top;
			for (const auto& e : edges) {
				left = std::min({ left, e.x0, e.x1 });
				right = std::max({ right, e.x0, e.x1 });
				top = std::min({ top, e.y0, e.y1 });
				bottom = std::max({ bottom, e.y0, e.y1 });
			}
			const float w = right - left, h = bottom - top;
			if (!(w > 0 && h > 0 && w < 8.f && h < 8.f)) return {};
			const int width = static_cast<int>(std::ceil(w * pixelsPerEm)) + 2;
			const int height = static_cast<int>(std::ceil(h * pixelsPerEm)) + 2;
			std::vector<float> coverage(static_cast<std::size_t>(width) * height);
			struct Crossing { float x; int direction; };
			std::vector<Crossing> crossings;
			crossings.reserve(edges.size());
			const float step = 1.f / (pixelsPerEm * supersample);
			for (int sy = 0; sy < height * supersample; ++sy) {
				const float y = top + (sy + 0.5f - supersample) * step;
				crossings.clear();
				for (const auto& e : edges) {
					const bool down = e.y0 <= y && y < e.y1;
					if (down || (e.y1 <= y && y < e.y0))
						crossings.push_back({ std::lerp(e.x0, e.x1, (y - e.y0) / (e.y1 - e.y0)), down ? 1 : -1 });
				}
				std::ranges::sort(crossings, {}, &Crossing::x);
				int winding = 0;
				float start = 0.f;
				const auto toPixel = [&](float x) {
					return std::clamp((x - left) * pixelsPerEm + 1.f, 0.f, static_cast<float>(width));
				};
				auto* row = coverage.data() + static_cast<std::size_t>(sy / supersample) * width;
				for (const auto& c : crossings) {
					if (winding == 0) start = c.x;
					winding += c.direction;
					if (winding == 0) {
						const float a = toPixel(start), b = toPixel(c.x);
						for (int px = static_cast<int>(a), end = static_cast<int>(std::ceil(b)); px < end; ++px)
							row[px] += std::max(0.f, std::min(b, px + 1.f) - std::max(a, static_cast<float>(px)));
					}
				}
			}
			if (std::ranges::none_of(coverage, [](float alpha) { return alpha > 0.f; })) return {};

			// Белый RGB и отдельно покрытие, без повторного умножения краев на альфу.
			std::vector<std::uint32_t> rgba;
			rgba.reserve(coverage.size());
			for (const float area : coverage) {
				const auto alpha = static_cast<std::uint32_t>(std::lround(std::clamp(area / supersample, 0.f, 1.f) * 255.f));
				rgba.push_back(0x00FFFFFFu | (alpha << 24));
			}
			D3D11_TEXTURE2D_DESC desc{};
			desc.width = static_cast<std::uint32_t>(width);
			desc.height = static_cast<std::uint32_t>(height);
			desc.mipLevels = desc.arraySize = desc.sampleDesc.count = 1;
			desc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.usage = D3D11_USAGE_IMMUTABLE;
			desc.bindFlags = D3D11_BIND_SHADER_RESOURCE;
			const D3D11_SUBRESOURCE_DATA data{ rgba.data(), desc.width * 4, 0 };
			Texture* rawTexture = nullptr;
			if (device.CreateTexture2D(&desc, &data, &rawTexture) < 0) return {};
			std::unique_ptr<Texture, Release> texture(rawTexture);
			ShaderView* view = nullptr;
			if (device.CreateShaderResourceView(texture.get(), nullptr, &view) < 0) return {};
			return { std::unique_ptr<ShaderView, Release>(view), width, height };
		}
	}

	Image Get(std::string_view family, unsigned style, const std::vector<std::string>& libraries,
		std::string_view sample)
	{
		auto* device = RE::BSGraphics::Renderer::GetDevice();
		if (!device || family.empty()) return {};
		if (invalidated || cacheDevice != device) {
			cache.clear();
			cacheDevice = device;
			invalidated = false;
		}
		const auto matches = [&](const Entry& entry) {
			return entry.family == family && entry.style == style && entry.sample == sample;
		};
		auto it = std::ranges::find_if(cache, matches);
		if (it == cache.end()) {
			Raster raster;
			for (const auto& library : libraries) {
				const auto edges = SwfFontSample::Read(library, family, style, sample);
				if (!edges.empty()) {
					raster = Rasterize(*device, edges);
					break;
				}
			}
			cache.push_back({ std::string(family), style, std::string(sample), std::move(raster) });
			it = cache.end() - 1;
		}
		return { it->raster.view.get(), it->raster.width / pixelsPerEm, it->raster.height / pixelsPerEm };
	}

	void Invalidate() { invalidated = true; }
}
