#pragma once

#include "FontCatalog.h"
#include "FontPreviewTexture.h"
#include "Localization.h"
#include "SettingsFields.h"
#include "NumberMotion.h"
#include "vendor/SKSEMenuFramework.h"

#include <algorithm>
#include <filesystem>
#include <unordered_map>

namespace Settings::Menu
{
	namespace Gui = ImGuiMCP;
	namespace Draw = Gui::ImDrawListManager;
	using Fields::FloatingDamageSettings;

	struct Assets
	{
		std::vector<std::string> icons;
		FontCatalog::Catalog fonts;
		std::unordered_map<std::string, Gui::ImTextureID> textures;
		bool loaded{};
		void Scan()
		{
			icons = FloatingDamageUI::IconFiles();
			fonts = FontCatalog::Read();
			FontPreviewTexture::Invalidate();
			// Older framework releases cannot evict live textures. Keep their handles;
			// on all versions allow a previously missing PNG to appear on rescan.
			const bool canDispose = ::GetProcAddress(menuFramework, "DisposeTexture") != nullptr;
			std::erase_if(textures, [&](const auto& entry) {
				if (canDispose && entry.second) SKSEMenuFramework::DisposeTexture((std::filesystem::path(FloatingDamageUI::kIconDirectory) / entry.first).replace_extension(".png").string());
				return canDispose || !entry.second;
			});
			loaded = true;
		}
		Gui::ImTextureID Texture(const std::string& icon)
		{
			if (icon.empty()) return nullptr;
			auto [it, inserted] = textures.try_emplace(icon, nullptr);
			if (inserted) {
				const auto path = (std::filesystem::path(FloatingDamageUI::kIconDirectory) / icon).replace_extension(".png");
				std::error_code ec;
				if (std::filesystem::is_regular_file(path, ec)) it->second = SKSEMenuFramework::LoadTexture(path.string(), { 64, 64 });
			}
			return it->second;
		}
	};

	inline Gui::ImU32 Ink(std::uint32_t rgb, float opacity = 1.f)
	{
		return ((rgb & 0xFFu) << 16) | (rgb & 0xFF00u) | ((rgb >> 16) & 0xFFu) |
			(static_cast<Gui::ImU32>(opacity * 255.f + 0.5f) << 24);
	}

	template <class DrawSilhouette>
	void DrawOutline(Gui::ImVec2 at, float width, float strength, float opacity, DrawSilhouette drawSilhouette)
	{
		// Соседние пиксели образуют непрерывный мягкий контур без разнесенных копий силуэта.
		const float sigma = std::clamp((0.52f + width * 0.165f) * Gui::GetFontSize() / 16.f, 0.6f, 1.8f);
		const int radius = std::min(4, static_cast<int>(std::ceil(2.5f * sigma)));
		float weights[5]{ 1.f };
		float sum = 1.f;
		for (int i = 1; i <= radius; ++i) {
			weights[i] = std::exp(-(i * i) / (2.f * sigma * sigma));
			sum += 2.f * weights[i];
		}
		// Нормируем по сечению штриха, чтобы тонкие цифры не теряли обводку при большом размытии.
		const float weight = 1.15f * opacity * strength / ((strength + 1.5f) * sum);
		for (int y = -radius; y <= radius; ++y) {
			for (int x = -radius; x <= radius; ++x) {
				if (x == 0 && y == 0) continue;
				const auto ink = Ink(0x000000, weight * weights[std::abs(x)] * weights[std::abs(y)]);
				if (ink) drawSilhouette({ at.x + x, at.y + y }, ink);
			}
		}
	}

	struct Preview
	{
		enum class Mode { Normal, Gallery };

		int kind{};
		bool player{}, critical{}, blocked{}, sneak{}, power{};

		void Render(const FloatingDamageSettings& s, Assets& assets, Fields::Page page, Mode mode = Mode::Normal)
		{
			using namespace Gui;
			const bool gallery = mode == Mode::Gallery;
			const auto damageKind = static_cast<FloatingDamageBridge::Kind>(kind);
			const bool gain = FloatingDamageBridge::IsGain(damageKind);
			const bool playerPlacement = page == Fields::Page::PlayerPlacement;
			const bool placement = playerPlacement || page == Fields::Page::EnemyPlacement;
			const bool movement = page == Fields::Page::Movement || (gallery && placement);
			if (movement && !gallery) {
				RadioButton(Localization::Text("On enemy"), &playerIndex_, 0);
				RadioButton(Localization::Text("On player"), &playerIndex_, 1);
			}
			player = playerPlacement || (movement && playerIndex_ == 1);
			ImVec2 avail{}, origin{};
			GetContentRegionAvail(&avail); GetCursorScreenPos(&origin);
			const auto display = GetIO()->DisplaySize;
			const float aspect = display.x > 0.f && display.y > 0.f ? display.x / display.y : (16.f / 9.f);
			const float width = std::max(1.f, gallery ? avail.x : std::min(avail.x, 240.f));
			const bool compactKind = gallery && page == Fields::Page::Kinds;
			const float height = gallery ? 2.6f * GetFontSize() : std::min(width / aspect, 145.f);
			const float rem = height * 16.f / 720.f;
			const ImVec2 end{ origin.x + width, origin.y + height };
			const ImVec2 mid{ origin.x + width / 2.f, origin.y + height / 2.f };
			Dummy({ width, height });
			if (!IsItemVisible()) return;
			const bool fontPage = page == Fields::Page::Font;
			const bool contrastPage = page == Fields::Page::Icons;
			const bool headshot = page == Fields::Page::Headshot && s.ShowLocational;
			const auto& style = s.Kinds[static_cast<std::size_t>(kind)];
			auto* draw = GetWindowDrawList();
			Draw::PushClipRect(draw, origin, end, true);
			Draw::AddRectFilled(draw, origin, end, Ink(contrastPage ? 0x73787C : 0x16191C), 3.f, 0);
			Draw::AddRect(draw, origin, end, Ink(0x52585C), 3.f, 0, 1.f);
			if (!fontPage && !style.Enabled) {
				if (gallery) {
					const char* label = Localization::Text("Disabled");
					ImVec2 size;
					CalcTextSize(&size, label, nullptr, false, -1.f);
					Draw::AddText(draw, GetFont(), GetFontSize(), { mid.x - size.x * 0.5f, mid.y - size.y * 0.5f }, Ink(0xB0B0B0), label);
				}
				Draw::PopClipRect(draw);
				return;
			}
			const char* sample = FloatingDamageUI::PreviewValue(damageKind).label;
			const auto font = std::ranges::find(assets.fonts.options, s.FontFace, &FontCatalog::Option::face);
			const std::string_view family = font != assets.fonts.options.end() ? std::string_view(font->family) :
				std::string_view(s.FontFace).starts_with('$') ? std::string_view{} : std::string_view(s.FontFace);
			const auto image = FontPreviewTexture::Get(family, font == assets.fonts.options.end() ? 0u : font->style,
				assets.fonts.libraries, sample);
			const auto drawNumber = [&](ImVec2 at, ImVec2 size, float em, std::uint32_t color, float opacity) {
				const auto silhouette = [&](ImVec2 pos, ImU32 ink) {
					if (image.texture)
						Draw::AddImage(draw, image.texture, pos, { pos.x + size.x, pos.y + size.y }, { 0, 0 }, { 1, 1 }, ink);
					else
						Draw::AddText(draw, GetFont(), em, pos, ink, sample);
				};
				if (s.OutlineText) DrawOutline(at, s.OutlineBlur, s.OutlineStrength, opacity, silhouette);
				silhouette(at, Ink(color, opacity));
			};
			const auto drawIcon = [&](ImTextureID texture, ImVec2 at, float side, std::uint32_t color, float opacity) {
				const auto silhouette = [&](ImVec2 pos, ImU32 ink) {
					Draw::AddImage(draw, texture, pos, { pos.x + side, pos.y + side }, { 0, 0 }, { 1, 1 }, ink);
				};
				if (s.OutlineIcons) DrawOutline(at, s.IconOutlineBlur, s.IconOutlineStrength, opacity, silhouette);
				silhouette(at, Ink(color, opacity));
			};
			const auto drawLabel = [&](const char* text, ImVec2 at, float em, std::uint32_t color, float opacity) {
				const auto silhouette = [&](ImVec2 pos, ImU32 ink) { Draw::AddText(draw, GetFont(), em, pos, ink, text); };
				if (s.OutlineText) DrawOutline(at, s.OutlineBlur, s.OutlineStrength, opacity, silhouette);
				silhouette(at, Ink(color, opacity));
			};
			const auto textExtent = [](const char* text, float em) {
				ImVec2 extent{};
				CalcTextSize(&extent, text, nullptr, false, -1.f);
				const float scale = em / GetFontSize();
				return ImVec2{ extent.x * scale, extent.y * scale };
			};
			const auto numberExtent = [&](float em) {
				return image.texture ? ImVec2{ image.widthEm * em, image.heightEm * em } : textExtent(sample, em);
			};
			if (fontPage) {
				float em = s.FontSize * GetFontSize();
				const ImVec2 natural = numberExtent(em);
				em *= std::min({ 1.f, width * 0.8f / natural.x, height * 0.8f / natural.y });
				const ImVec2 size = numberExtent(em);
				drawNumber({ mid.x - size.x * 0.5f, mid.y - size.y * 0.5f }, size, em, 0xFFFFFF, s.Opacity);
				Draw::PopClipRect(draw);
				if (!image.texture) TextWrapped("%s", Localization::Text("No in-menu sample for this font."));
				return;
			}
			// Приближенная проекция фигуры для карточки без игровой камеры.
			const auto project = [&](int point, float x, float y, float z) {
				using Anchor = PrismaWidgets::Api::FloatingDamageAnchor;
				const float anchorHeight = point == static_cast<int>(Anchor::kHead) ? 64.f :
					point == static_cast<int>(Anchor::kFeet) ? -96.f :
					point == static_cast<int>(Anchor::kBody) ? -24.f : 0.f;
				return ImVec2{ mid.x + x * rem, mid.y - (y + (z + anchorHeight) / 16.f) * rem };
			};
			const ImVec2 anchor = placement && player && s.FirstPersonFixed ?
				ImVec2{ origin.x + width * s.FirstPersonX / 100.f, origin.y + height * s.FirstPersonY / 100.f } : mid;
			ImVec2 number = mid;
			if (placement) {
				number = { anchor.x + s.OffsetX * rem, anchor.y - s.OffsetY * rem };
				Draw::AddLine(draw, { mid.x, origin.y }, { mid.x, end.y }, Ink(0x33383B), 1.f);
				Draw::AddLine(draw, { origin.x, mid.y }, { end.x, mid.y }, Ink(0x33383B), 1.f);
				Draw::AddLine(draw, anchor, number, Ink(0x907A4E), 1.f);
				Draw::AddCircleFilled(draw, anchor, 3.f, Ink(0xE0C990), 12);
			}
			if (headshot) {
				const int defaultAnchor = s.AllKindsAnchor >= 0 ? s.AllKindsAnchor : style.Anchor;
				number = project(s.LocationalNumberAnchor >= 0 ? s.LocationalNumberAnchor : defaultAnchor,
					s.OffsetX + s.LocationalNumberOffsetX, s.OffsetY + s.LocationalNumberOffsetY, s.LocationalNumberOffsetZ);
			}
			float alpha = 1.f;
			float pop = 1.f;
			if (movement) {
				const float age = static_cast<float>(std::fmod(GetTime(), s.Lifetime + 0.55f));
				float x, y;
				NumberMotion::Motion(player && s.PlayerAnimation >= 0 ? s.PlayerAnimation : s.Animation,
					std::min(age / s.Lifetime, 1.f), x, y, alpha);
				number.x += x * s.Spread * rem * 0.65f;
				number.y += y * s.Rise * rem;
				pop = std::lerp(s.PopScale, 1.f, NumberMotion::EaseOut(std::min(age / s.PopDuration, 1.f)));
			}
			const float scale = style.Scale * (player ? s.PlayerScale : 1.f) * (critical ? s.CriticalScale : 1.f) *
				(power ? s.PowerScale : 1.f) * (blocked ? s.BlockScale : 1.f) * (sneak ? s.SneakScale : 1.f) *
				(headshot ? s.LocationalNumberScale : 1.f);
			const float maxTextSize = contrastPage ? std::min(width * 0.24f, height * 0.55f) : height * 0.75f + 8.f;
			const float zoom = contrastPage ? 1.9f : 1.f;
			const float textSize = std::clamp(s.FontSize * GetFontSize() * scale * pop * zoom, 5.f, std::max(5.f, maxTextSize));
			const bool incoming = player && !gain && s.IncomingRecolor;
			const auto baseColor = incoming ? s.IncomingColor : sneak && s.SneakRecolor ? s.SneakNumberColor : critical && s.CritRecolor ? s.CritColor :
				blocked && s.BlockRecolor ? s.BlockNumberColor : power && s.PowerRecolor ? s.PowerColor : style.Color;
			const auto color = headshot && s.LocationalRecolor ? s.LocationalNumberColor : baseColor;
			const auto extent = numberExtent(textSize);
			const ImVec2 at{ number.x - extent.x * 0.5f,
				compactKind || contrastPage ? number.y - extent.y * 0.5f : number.y - extent.y - 2.f };
			drawNumber(at, extent, textSize, color, s.Opacity * alpha);
			float left = at.x, right = at.x + extent.x;
			if (player ? s.ShowIconsOnPlayer : s.ShowIcons) {
				if (const auto tex = assets.Texture(style.Icon)) {
					const float side = textSize * style.IconScale;
					const float x = (s.IconSide == 0 ? left - side - 2.f : right + 2.f) + s.IconOffsetX * rem;
					const float y = at.y + (s.IconVAlign == 1 ? 0.f : s.IconVAlign == 2 ? extent.y - side : (extent.y - side) / 2.f) - s.IconOffsetY * rem;
					const auto tint = headshot && s.LocationalIconRecolor ? s.LocationalKindIconColor :
						sneak && s.SneakIconRecolor ? s.SneakKindIconColor : blocked && s.BlockIconRecolor ? s.BlockKindIconColor :
						s.IconsNumberColor ? baseColor : style.IconTint ? style.IconColor : 0xFFFFFFu;
					drawIcon(tex, { x, y }, side, tint, s.IconOpacity * alpha);
					if (s.IconSide == 0) left = std::min(left, x);
					else right = std::max(right, x + side);
				}
			}
			if (critical && s.ShowCritMult) {
				const char* label = Localization::Text("CRIT");
				const float em = textSize * s.CritMultScale;
				const auto labelSize = textExtent(label, em);
				const float x = s.CritPlace == 2 ? left - labelSize.x - 3.f :
					(s.CritPlace == 1 ? right : at.x + extent.x) + 3.f;
				const float y = s.CritPlace == 0 || s.CritAtBottom(0, 0) ? at.y + extent.y - labelSize.y : at.y;
				drawLabel(label, { x + s.CritMultOffsetX * rem, y - s.CritMultOffsetY * rem }, em,
					s.CritMultNumberColor ? color : s.CritMultColor, s.CritMultOpacity * alpha);
			}
			const auto drawTag = [&](const std::string& icon, const char* text, float iconEm, float textEm,
				std::uint32_t iconColor, std::uint32_t textColor, int place, int align, const ImVec2* separate = nullptr) {
				const bool useIcon = !icon.empty();
				const auto texture = useIcon ? assets.Texture(icon) : nullptr;
				if ((useIcon && !texture) || (!useIcon && !*text)) return;
				const ImVec2 size = useIcon ? ImVec2{ iconEm, iconEm } : textExtent(text, textEm);
				ImVec2 pos{ number.x - size.x * 0.5f, at.y + extent.y + 2.f };
				if (separate)
					pos = { separate->x - size.x * 0.5f, separate->y - size.y };
				else if (place != 0)
					pos = { place == 2 ? left - size.x - 3.f : right + 3.f, at.y + (align == 1 ? extent.y - size.y : 0.f) };
				if (texture)
					drawIcon(texture, pos, iconEm, iconColor, s.IconOpacity * alpha);
				else
					drawLabel(text, pos, textEm, textColor, s.Opacity * alpha);
			};
			if (blocked && s.ShowBlockTag) {
				drawTag(s.BlockIcon, Localization::BlockTagText(s.BlockTag), textSize * s.BlockTagScale * 0.75f, textSize * s.BlockTagScale * 0.6f,
					s.BlockIconTint ? s.BlockIconColor : 0xFFFFFFu, s.BlockColor, s.BlockPlace, s.BlockVAlign);
			} else if (sneak && s.ShowSneakTag) {
				drawTag(s.SneakIcon, s.SneakTag.c_str(), textSize * s.SneakTagScale * 0.75f, textSize * s.SneakTagScale * 0.6f,
					s.SneakIconTint ? s.SneakIconColor : 0xFFFFFFu, s.SneakColor, s.SneakPlace, s.SneakVAlign);
			}
			if (headshot) {
				const ImVec2 separate = project(s.LocationalAnchor, s.LocationalOffsetX, s.LocationalOffsetY, s.LocationalOffsetZ);
				const float tagEm = s.LocationalAttached ? textSize : s.FontSize * GetFontSize();
				const bool sideTag = s.LocationalAttached && s.LocationalPlace != 0;
				const float labelScale = sideTag ? 0.6f : s.LocationalAttached ? 0.7f : 1.f;
				drawTag(s.LocationalIcon, s.LocationalText.empty() ? Localization::Text("Head") : s.LocationalText.c_str(),
					tagEm * s.LocationalIconScale * (sideTag ? 0.75f : 1.f), tagEm * s.LocationalScale * labelScale,
					s.LocationalIconTint ? s.LocationalIconColor : 0xFFFFFFu, s.LocationalOwnColor ? s.LocationalColor :
						s.LocationalText.empty() ? FloatingDamageUI::SuppliedTagColor() : 0xFFFFFFu,
					s.LocationalPlace, s.LocationalVAlign, s.LocationalAttached ? nullptr : &separate);
			}
			Draw::PopClipRect(draw);
			if (mode == Mode::Normal && !image.texture) TextWrapped("%s", Localization::Text("No in-menu sample for this font."));
		}
	private:
		int playerIndex_{};
	};
}
