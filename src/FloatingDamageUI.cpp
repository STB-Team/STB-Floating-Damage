#include "PCH.h"
#include "FloatingDamageUI.h"
#include "Localization.h"
#include "NumberMotion.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <random>
#include <unordered_map>
#include <utility>

using namespace RE;
using namespace PrismaWidgets::Api;

namespace FloatingDamageUI
{
	namespace
	{
		using Kind = FloatingDamageBridge::Kind;
		static_assert(FloatingDamageKindCount == FloatingDamageBridge::kKindCount);


		// Текст Archery Locational Damage («В голову x1.2»): точка экрана уже посчитана им самим.
		struct TextEvent
		{
			std::string text;
			std::uint32_t color{ 0xFFFFFF };
			float x{ 0.5f };
			float y{ 0.5f };
		};
		std::atomic_uint32_t suppliedTagColor{ 0xFFD200 };

		struct Sample
		{
			Kind kind;
			bool critical, blocked, sneak, power, player, headshot;
		};
		std::optional<Sample> pendingPreview;  // Protected by queueLock; last request wins.
		bool worldActive = true;              // Suspended across a save-game load; protected by queueLock.
		std::mutex queueLock;
		std::vector<FloatingDamageBridge::Event> queue;
		std::vector<TextEvent> textQueue;

		std::mutex settingsLock;
		FloatingDamageSettings pendingSettings;
		std::atomic_bool settingsChanged{ true };
		FloatingDamageSettings settings;  // копия главного потока

		// Урон и лечение одного источника по одной цели копятся до выпуска числа.
		struct Bucket
		{
			ActorHandle target;
			Kind kind{};
			std::uintptr_t source{};
			bool dot{};
			bool incoming{};
			float amount{};
			bool critical{};
			bool hasPoint{};
			NiPoint3 point;
			bool blocked{};
			bool sneak{};
			bool power{};
			bool weaponHit{};
			float age{};
			float window{};
		};
		std::vector<Bucket> buckets;
		std::unordered_map<std::uint64_t, float> lastDotRelease;  // цель+источник ДоТа -> время последнего тика
		float elapsed{ 0.0f };

		// Метка под числом: текст или иконка вместо него, у каждой свой цвет.
		struct Tag
		{
			std::string text;
			std::string color;
			std::string icon;  // DDS; пусто — текст
			float scale{ 1.0f };
		};

		// Живое число: все, что нужно для отрисовки, считается при выпуске.
		struct Popup
		{
			ActorHandle target;
			NiPoint3 world;   // точка на момент появления
			NiPoint3 offset;  // от позиции цели, чтобы число шло за ней
			bool screenFixed{};
			float sx{}, sy{};  // доля экрана, если screenFixed
			float age{};
			float lifetime{};
			std::string text;
			std::string color;
			std::string icon;      // файл DDS или пусто
			std::string iconBase;  // иконка вида без краски — для перекраски после метки
			float iconScale{ 1.0f };
			bool blockTag{ false };  // показана метка блока
			bool crit{};
			std::vector<Tag> tags;  // метки блока и скрытной атаки
			float scale{ 1.0f };
			float pop{ 1.0f };
			float jitter{};
			int stack{};
			bool hasSmooth{};
			float smoothX{}, smoothY{};
			int slot{ -1 };
			int animation{ 0 };
			bool hasHitPoint{};
			NiPoint3 hitPoint;
			bool ownOffset{};  // свой сдвиг на экране вместо общего (отдельный текст ALD)
			float offX{}, offY{};
			bool noStack{};
			bool hit{};       // удар оружием или снаряд с точкой попадания: к нему цепляется текст ALD
			std::string loc;  // текст Archery Locational Damage («В голову x1.2»)
			std::string locColor;
			std::string locIcon;  // иконка вместо текста ALD
		};
		std::mutex popupsLock;  // Update (главный поток) и AdvanceMovie меню
		std::vector<Popup> popups;
		FloatingDamageSettings renderSettings;  // копия для отрисовки, под popupsLock

		bool wasVisible{ false };
		std::mt19937 rng{ std::random_device{}() };

		float Random(float a_min, float a_max) { return std::uniform_real_distribution<float>(a_min, a_max)(rng); }

		std::size_t Index(Kind a_kind) { return static_cast<std::size_t>(a_kind); }

		bool IsFollower(Actor* a_actor, Actor* a_player)
		{
			if (!a_actor || a_actor == a_player)
				return false;
			if (a_actor->IsPlayerTeammate())
				return true;
			const auto commander = a_actor->GetCommandingActor();
			return commander && commander.get() == a_player;
		}

		bool IsWidgetVisible()
		{
			const auto ui = UI::GetSingleton();
			return settings.Enabled && ui && ui->IsShowingMenus() && !ui->GameIsPaused() &&
			       ui->IsMenuOpen(HUDMenu::MENU_NAME) && !ui->IsMenuOpen(LoadingMenu::MENU_NAME) &&
			       !ui->IsMenuOpen(MainMenu::MENU_NAME);
		}

		// --- иконки: картинки Scaleform по img:// ------------------------------------------------
		// Загрузчик картинок Scaleform (BSScaleformImageLoader) отдает по img://<имя> только заранее
		// зарегистрированные картинки — так BookMenu (50124) готовит иллюстрации книг: грузит текстуру,
		// дает ей имя-путь и регистрирует объект ImageData (80295). Объект держит текстуру, пока жив.
		struct ScaleformImage  // ImageData движка
		{
			NiTexture* texture{ nullptr };
			std::uint32_t type{ 0 };
			std::uint32_t pad0C{ 0 };
			BSFixedString path;
		};
		static_assert(sizeof(ScaleformImage) == 0x18);

		std::deque<ScaleformImage> images;  // адреса не должны меняться: загрузчик хранит указатели
		std::unordered_map<std::string, bool> imageLoaded;

		// Имя иконки в настройках — файл из папки иконок; рисуется DDS с тем же именем. Путь в нижнем
		// регистре и с обратными слешами — как BookMenu приводит адрес картинки.
		std::string IconDds(const std::string& a_icon)
		{
			if (a_icon.empty())
				return {};
			auto path = "textures\\stb\\floatingdamage\\" + std::filesystem::path(a_icon).replace_extension(".dds").string();
			std::ranges::transform(path, path.begin(),
				[](unsigned char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(c)); });
			const auto [it, fresh] = imageLoaded.try_emplace(path, false);
			if (fresh) {
				NiPointer<NiTexture> texture;
				BSShaderManager::GetTexture(path.c_str(), true, texture, false);
				if (!texture) {
					logger::warn("FloatingDamage: icon {} not loaded", path);
					return {};
				}
				texture->name = path;
				auto& image = images.emplace_back();
				using SetTexture_t = std::int32_t(ScaleformImage*, NiTexture*);
				REL::Relocation<SetTexture_t> setTexture{ RELOCATION_ID(80295, 82318) };
				setTexture(&image, texture.get());
				it->second = true;
			}
			return it->second ? path : std::string{};
		}

		// Обводка в копии текстуры: GlowFilter в Scaleform красит только глифы текстового поля, картинку <img> — нет.
		struct IconOutline
		{
			int radius{ 0 };         // текселей; 0 — нет
			float strength{ 0.0f };  // как GlowFilter.strength: множитель спада от контура
		};

		// Квадрат расстояния до ближайшего непрозрачного пикселя: проход по строкам и столбцам (Felzenszwalb).
		std::vector<float> DistanceSquared(const std::vector<std::uint8_t>& a_mask, int a_width, int a_height)
		{
			constexpr float kInf = 1e12f;
			std::vector<float> field(a_mask.size());
			for (std::size_t i = 0; i < field.size(); ++i) field[i] = a_mask[i] ? 0.0f : kInf;
			const auto pass = [&](int a_count, const auto& a_get, const auto& a_set) {
				std::vector<float> f(a_count), z(a_count + 1);
				std::vector<int> v(a_count);
				for (int q = 0; q < a_count; ++q) f[q] = a_get(q);
				int k = 0;
				v[0] = 0;
				z[0] = -kInf;
				z[1] = kInf;
				for (int q = 1; q < a_count; ++q) {
					float cross = 0.0f;
					while (true) {
						const int p = v[k];
						cross = ((f[q] + q * q) - (f[p] + p * p)) / (2.0f * (q - p));
						if (cross > z[k] || k == 0)
							break;
						--k;
					}
					++k;
					v[k] = q;
					z[k] = cross;
					z[k + 1] = kInf;
				}
				k = 0;
				for (int q = 0; q < a_count; ++q) {
					while (z[k + 1] < q) ++k;
					const int p = v[k];
					a_set(q, (q - p) * (q - p) + f[p]);
				}
			};
			for (int x = 0; x < a_width; ++x)
				pass(
					a_height, [&](int y) { return field[y * a_width + x]; }, [&](int y, float d) { field[y * a_width + x] = d; });
			for (int y = 0; y < a_height; ++y)
				pass(a_width, [&](int x) { return field[y * a_width + x]; }, [&](int x, float d) { field[y * a_width + x] = d; });
			return field;
		}

		// Копия DDS без сжатия (32 бита на пиксель) пишется в tint/ рядом с иконками и рисуется как обычная иконка.
		// Краска: светотень сохраняется, самый яркий пиксель становится ровно a_tint, тени — темнее. Обводка: холст шире
		// на радиус с каждой стороны, поэтому такая иконка рисуется крупнее (IconPad), чтобы сама картинка не сжалась.
		bool WriteIconCopy(const std::filesystem::path& a_source, const std::filesystem::path& a_target,
			std::optional<std::uint32_t> a_tint, IconOutline a_outline, float& a_pad)
		{
			std::ifstream in(a_source, std::ios::binary);
			std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			const auto u32 = [&](std::size_t a_offset) {
				std::uint32_t v;
				std::memcpy(&v, data.data() + a_offset, sizeof(v));
				return v;
			};
			constexpr std::size_t kHeader = 128;
			if (data.size() <= kHeader || std::memcmp(data.data(), "DDS ", 4) != 0 || u32(84) != 0 || u32(88) != 32)
				return false;
			// Байт канала в пикселе — по маске формата: R, G, B, A.
			std::array<int, 4> at{};
			for (int c = 0; c < 4; ++c) {
				switch (u32(92 + c * 4)) {
				case 0x000000FF:
					at[c] = 0;
					break;
				case 0x0000FF00:
					at[c] = 1;
					break;
				case 0x00FF0000:
					at[c] = 2;
					break;
				case 0xFF000000:
					at[c] = 3;
					break;
				default:
					return false;
				}
			}
			const auto luma = [&](const std::uint8_t* a_px) {
				return 0.299f * a_px[at[0]] + 0.587f * a_px[at[1]] + 0.114f * a_px[at[2]];
			};
			if (a_tint) {
				float brightest = 1.0f;
				for (std::size_t i = kHeader; i + 4 <= data.size(); i += 4)
					if (data[i + at[3]] > 32)
						brightest = std::max(brightest, luma(&data[i]));
				const float rgb[3]{ static_cast<float>((*a_tint >> 16) & 0xFF), static_cast<float>((*a_tint >> 8) & 0xFF),
					static_cast<float>(*a_tint & 0xFF) };
				for (std::size_t i = kHeader; i + 4 <= data.size(); i += 4) {
					// Темная однотонная иконка (черный силуэт) светотени не несет — заливается целиком.
					const float k = brightest < 48.0f ? 1.0f : std::min(1.0f, luma(&data[i]) / brightest);
					for (int c = 0; c < 3; ++c) data[i + at[c]] = static_cast<std::uint8_t>(std::lround(rgb[c] * k));
				}
			}
			a_pad = 1.0f;
			const int width = static_cast<int>(u32(16));
			const int height = static_cast<int>(u32(12));
			if (a_outline.radius > 0 && width > 0 && height > 0 &&
				data.size() >= kHeader + static_cast<std::size_t>(width) * height * 4) {
				const int r = a_outline.radius;
				const int newWidth = width + r * 2;
				const int newHeight = height + r * 2;
				std::vector<std::uint8_t> mask(static_cast<std::size_t>(newWidth) * newHeight, 0);
				for (int y = 0; y < height; ++y)
					for (int x = 0; x < width; ++x)
						mask[static_cast<std::size_t>(y + r) * newWidth + x + r] =
							data[kHeader + (static_cast<std::size_t>(y) * width + x) * 4 + at[3]] >= 128 ? 1 : 0;
				const auto distance = DistanceSquared(mask, newWidth, newHeight);
				std::vector<std::uint8_t> result(kHeader + mask.size() * 4);
				std::memcpy(result.data(), data.data(), kHeader);
				for (int y = 0; y < newHeight; ++y) {
					for (int x = 0; x < newWidth; ++x) {
						const std::size_t index = static_cast<std::size_t>(y) * newWidth + x;
						const float glow =
							std::clamp((1.0f - std::sqrt(distance[index]) / (r + 0.5f)) * a_outline.strength, 0.0f, 1.0f);
						float sa = 0.0f;
						std::array<float, 3> color{};
						if (x >= r && y >= r && x < width + r && y < height + r) {
							const auto* src = &data[kHeader + (static_cast<std::size_t>(y - r) * width + (x - r)) * 4];
							sa = src[at[3]] / 255.0f;
							for (int c = 0; c < 3; ++c) color[c] = src[at[c]];
						}
						// Картинка поверх черной обводки.
						const float alpha = sa + glow * (1.0f - sa);
						auto* dst = &result[kHeader + index * 4];
						for (int c = 0; c < 3; ++c)
							dst[at[c]] = alpha > 0.0f ? static_cast<std::uint8_t>(std::lround(color[c] * sa / alpha)) : 0;
						dst[at[3]] = static_cast<std::uint8_t>(std::lround(alpha * 255.0f));
					}
				}
				const auto put = [&](std::size_t a_offset, std::uint32_t a_value) {
					std::memcpy(result.data() + a_offset, &a_value, sizeof(a_value));
				};
				put(12, static_cast<std::uint32_t>(newHeight));
				put(16, static_cast<std::uint32_t>(newWidth));
				put(20, static_cast<std::uint32_t>(newWidth) * 4);
				put(28, 1);  // без мип-уровней: их у копии нет
				data = std::move(result);
				a_pad = static_cast<float>(newWidth) / width;
			}
			std::error_code error;
			std::filesystem::create_directories(a_target.parent_path(), error);
			std::ofstream out(a_target, std::ios::binary | std::ios::trunc);
			out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
			return out.good();
		}

		std::mutex iconCopyLock;
		std::unordered_map<std::string, float> iconPads;  // путь картинки -> во сколько раз холст шире самой иконки

		// Рисовать такую картинку во столько раз крупнее: обводка лежит на полях холста.
		float IconPad(const std::string& a_path)
		{
			std::scoped_lock guard(iconCopyLock);
			const auto it = iconPads.find(a_path);
			return it != iconPads.end() ? it->second : 1.0f;
		}

		// Обводка из настроек — та же, что GlowFilter у цифр: blur — полная ширина размытия, то есть радиус вдвое меньше,
		// а прозрачность спадает от контура, насыщенность умножает ее. Радиус — в тексели иконки размером a_drawScale от числа.
		IconOutline CurrentIconOutline(float a_drawScale)
		{
			if (!settings.OutlineIcons)
				return {};
			constexpr float kIconTexels = 128.0f;
			const float texelsPerPixel = kIconTexels / std::max(1.0f, settings.FontSize * 16.0f * a_drawScale);
			return { std::clamp(static_cast<int>(std::lround(settings.IconOutlineBlur * 0.5f * texelsPerPixel)), 1, 48),
				settings.IconOutlineStrength };
		}

		// Иконка с краской и обводкой из настроек: имя для img://. Не вышло сделать копию — исходная иконка.
		std::string IconWithTint(const std::string& a_icon, std::optional<std::uint32_t> a_tint, float a_drawScale)
		{
			if (a_icon.empty())
				return {};
			const auto outline = CurrentIconOutline(a_drawScale);
			if (!a_tint && outline.radius == 0)
				return IconDds(a_icon);
			auto name = std::format("tint/{}", std::filesystem::path(a_icon).stem().string());
			if (a_tint)
				name += std::format("_{:06X}", *a_tint & 0xFFFFFF);
			if (outline.radius > 0)
				name += std::format("_o{}_{}", outline.radius, static_cast<int>(std::lround(outline.strength * 10.0f)));
			name += ".dds";
			struct Made
			{
				bool ok{ false };
				float pad{ 1.0f };
			};
			static std::unordered_map<std::string, Made> made;
			Made result;
			{
				std::scoped_lock guard(iconCopyLock);
				const auto [it, fresh] = made.try_emplace(name);
				if (fresh) {
					const std::filesystem::path dir(kIconDirectory);
					it->second.ok =
						WriteIconCopy((dir / a_icon).replace_extension(".dds"), dir / name, a_tint, outline, it->second.pad);
					if (!it->second.ok)
						logger::warn("FloatingDamage: icon {} can't be recolored (need uncompressed 32-bit DDS)", a_icon);
					else if (outline.radius > 0)
						logger::info("FloatingDamage: icon outline {}: radius {}, strength {:.1f}, canvas x{:.2f}", name,
							outline.radius, outline.strength, it->second.pad);
				}
				result = it->second;
			}
			if (!result.ok)
				return IconDds(a_icon);
			const auto path = IconDds(name);
			std::scoped_lock guard(iconCopyLock);
			iconPads[path] = result.pad;
			return path;
		}

		std::string LocIcon()
		{
			return IconWithTint(settings.LocationalIcon,
				settings.LocationalIconTint ? std::optional(settings.LocationalIconColor) : std::nullopt,
				0.75f * settings.LocationalIconScale);
		}

		// --- точка числа -----------------------------------------------------------------------
		// Кость скелета людей и меров; у существ своих имен нет — тогда доля роста.
		std::optional<NiPoint3> NodePosition(Actor* a_actor, const char* a_node)
		{
			const auto root = a_actor->Get3D();
			if (!root)
				return std::nullopt;
			const auto node = root->GetObjectByName(a_node);
			return node ? std::optional<NiPoint3>(node->world.translate) : std::nullopt;
		}

		NiPoint3 AnchorPoint(Actor* a_actor, int a_anchor, bool a_hasPoint, const NiPoint3& a_point)
		{
			const auto anchor = static_cast<FloatingDamageAnchor>(a_anchor);
			if (anchor == FloatingDamageAnchor::kHead || (anchor == FloatingDamageAnchor::kHitPoint && !a_hasPoint) ||
				anchor == FloatingDamageAnchor::kBody) {
				const bool head = anchor == FloatingDamageAnchor::kHead;
				if (const auto node = NodePosition(a_actor, head ? "NPC Head [Head]" : "NPC Spine1 [Spn1]"))
					return head ? *node + NiPoint3(0.0f, 0.0f, 12.0f) : *node;
			}
			auto pos = a_actor->GetPosition();
			float height = a_actor->GetHeight();
			if (height < 1.0f)
				height = 120.0f;
			switch (static_cast<FloatingDamageAnchor>(a_anchor)) {
			case FloatingDamageAnchor::kHitPoint:
				if (a_hasPoint)
					return a_point;
				pos.z += height * settings.BodyHeight;
				break;
			case FloatingDamageAnchor::kHead:
				pos.z += height * 0.95f;
				break;
			case FloatingDamageAnchor::kFeet:
				pos.z += 10.0f;
				break;
			default:
				pos.z += height * settings.BodyHeight;
				break;
			}
			return pos;
		}

		bool Project(const NiPoint3& a_point, float& a_x, float& a_y)
		{
			const auto camera = Main::WorldRootCamera();
			if (!camera)
				return false;
			float x = 0.0f, y = 0.0f, z = 0.0f;
			if (!NiCamera::WorldPtToScreenPt3(camera->worldToCam, camera->port, a_point, x, y, z, 1e-5f) || z < 0.0f)
				return false;
			a_x = x;
			a_y = 1.0f - y;
			return a_x > -0.2f && a_x < 1.2f && a_y > -0.2f && a_y < 1.2f;
		}

		bool PlayerInFirstPerson()
		{
			const auto camera = PlayerCamera::GetSingleton();
			return camera && camera->IsInFirstPerson();
		}

		// --- выпуск числа ----------------------------------------------------------------------
		std::string FormatAmount(float a_amount, bool a_heal)
		{
			const auto number =
				a_amount < 1.0f ? std::format("{:.1f}", a_amount) : std::format("{}", static_cast<int>(std::lround(a_amount)));
			return a_heal ? "+" + number : number;
		}

		Popup MakePopup(Kind a_kind, float a_amount, bool a_critical, bool a_incoming, bool a_onPlayer)
		{
			const auto& style = settings.Kinds[Index(a_kind)];
			Popup popup{ .lifetime = settings.Lifetime,
				.text = FormatAmount(a_amount, FloatingDamageBridge::IsGain(a_kind)),
				.color = FloatingDamageColor(style.Color),
				.iconScale = style.IconScale,
				.scale = style.Scale,
				.pop = settings.PopScale,
				.jitter = Random(-1.0f, 1.0f),
				.animation = settings.Animation };
			if (a_critical) {
				popup.pop = settings.CritPopScale;
				popup.scale *= settings.CriticalScale;
				popup.crit = settings.ShowCritMult;
				if (settings.CritRecolor)
					popup.color = FloatingDamageColor(settings.CritColor);
			}
			if (a_incoming && settings.IncomingRecolor && !FloatingDamageBridge::IsGain(a_kind))
				popup.color = FloatingDamageColor(settings.IncomingColor);
			if (a_onPlayer ? settings.ShowIconsOnPlayer : settings.ShowIcons) {
				std::optional<std::uint32_t> tint;
				if (settings.IconsNumberColor)
					tint = std::stoul(popup.color.substr(1), nullptr, 16);
				else if (style.IconTint)
					tint = style.IconColor;
				popup.iconBase = style.Icon;
				popup.icon = IconWithTint(style.Icon, tint, style.IconScale);
			}
			return popup;
		}

		// Иконка числа другим цветом (метки блока, скрытной атаки, «В голову»).
		void RetintIcon(Popup& a_popup, std::uint32_t a_color)
		{
			if (!a_popup.iconBase.empty())
				a_popup.icon = IconWithTint(a_popup.iconBase, a_color, a_popup.iconScale);
		}

		// «Иконки цвета числа»: число перекрасили после выпуска — иконка следом.
		void FollowNumberColor(Popup& a_popup)
		{
			if (settings.IconsNumberColor)
				RetintIcon(a_popup, std::stoul(a_popup.color.substr(1), nullptr, 16));
		}

		Tag BlockTag()
		{
			return { Localization::BlockTagText(settings.BlockTag), FloatingDamageColor(settings.BlockColor),
				IconWithTint(settings.BlockIcon, settings.BlockIconTint ? std::optional(settings.BlockIconColor) : std::nullopt,
					0.75f * settings.BlockTagScale),
				settings.BlockTagScale };
		}

		Tag SneakTag()
		{
			return { settings.SneakTag, FloatingDamageColor(settings.SneakColor),
				IconWithTint(settings.SneakIcon, settings.SneakIconTint ? std::optional(settings.SneakIconColor) : std::nullopt,
					0.75f * settings.SneakTagScale),
				settings.SneakTagScale };
		}

		void DecorateLocational(Popup* popup, const TextEvent& text);

		void Push(Popup&& a_popup, const TextEvent* headshot)
		{
			std::scoped_lock lock(popupsLock);
			// Числа одной цели, появившиеся почти разом (удар и первый тик ДоТ), не ложатся друг на друга.
			if (a_popup.target && !a_popup.noStack) {
				for (const auto& other : popups)
					if (other.target == a_popup.target && !other.noStack && other.age < settings.Lifetime * 0.5f)
						++a_popup.stack;
				a_popup.stack = std::min(a_popup.stack, 4);
			}
			popups.push_back(std::move(a_popup));
			if (headshot) DecorateLocational(&popups.back(), *headshot);
		}

		// Почему число не показано — в лог (первые 200 за запуск): тестеры ловят пропавшие числа.
		void LogDrop(std::string_view a_reason, Kind a_kind, float a_amount)
		{
			static int logged = 0;
			if (logged++ < 200)
				logger::debug("FloatingDamage: dropped kind {} amount {:.1f}: {}", static_cast<int>(a_kind), a_amount, a_reason);
		}

		void Release(const Bucket& a_bucket, bool preview = false, const TextEvent* headshot = nullptr)
		{
			const bool heal = a_bucket.kind == Kind::kHeal;
			if (!preview && a_bucket.amount < (heal ? settings.MinHeal : settings.MinDamage))
				return;
			const auto target = a_bucket.target.get();
			if (!preview && (!target || !target->Is3DLoaded()))
				return LogDrop("target not loaded", a_bucket.kind, a_bucket.amount);
			const bool onPlayer = target && target->IsPlayerRef();
			auto popup = MakePopup(a_bucket.kind, a_bucket.amount, a_bucket.critical, a_bucket.incoming, onPlayer);
			popup.target = a_bucket.target;
			// Метка блока заменяет остальные: и скрытную атаку, и «В голову» (см. AttachLocational).
			popup.blockTag = a_bucket.blocked && settings.ShowBlockTag;
			if (popup.blockTag)
				popup.tags.push_back(BlockTag());
			else if (a_bucket.sneak && settings.ShowSneakTag)
				popup.tags.push_back(SneakTag());
			const bool critColor = a_bucket.critical && settings.CritRecolor;
			const bool incomingColor = a_bucket.incoming && settings.IncomingRecolor;
			if (a_bucket.blocked) {
				popup.scale *= settings.BlockScale;
				if (settings.BlockRecolor && !incomingColor && !critColor)
					popup.color = FloatingDamageColor(settings.BlockNumberColor);
			}
			if (a_bucket.sneak) {
				popup.scale *= settings.SneakScale;
				if (settings.SneakRecolor && !incomingColor)
					popup.color = FloatingDamageColor(settings.SneakNumberColor);
			}
			if (onPlayer && settings.FirstPersonFixed && PlayerInFirstPerson()) {
				popup.screenFixed = true;
				popup.sx = settings.FirstPersonX / 100.0f;
				popup.sy = settings.FirstPersonY / 100.0f;
			} else if (preview && (!target || !target->Is3DLoaded())) {
				popup.screenFixed = true;
				popup.sx = 0.5f;
				popup.sy = 0.5f;
			} else {
				const auto anchor = onPlayer && settings.PlayerAnchor >= 0 ? settings.PlayerAnchor :
				                    settings.AllKindsAnchor >= 0 ? settings.AllKindsAnchor :
				                                                   settings.Kinds[Index(a_bucket.kind)].Anchor;
				popup.world = AnchorPoint(target.get(), anchor, a_bucket.hasPoint, a_bucket.point);
				popup.world.z += settings.OffsetZ;
				popup.offset = popup.world - target->GetPosition();
			}
			popup.hit = a_bucket.weaponHit && a_bucket.kind == Kind::kPhysical;
			popup.hasHitPoint = a_bucket.hasPoint;
			popup.hitPoint = a_bucket.point;
			if (a_bucket.power) {
				popup.scale *= settings.PowerScale;
				popup.pop = std::max(popup.pop, settings.PowerPopScale);
				if (settings.PowerRecolor && !incomingColor && !critColor)
					popup.color = FloatingDamageColor(settings.PowerColor);
			}
			if (onPlayer) {
				popup.scale *= settings.PlayerScale;
				if (settings.PlayerAnimation >= 0)
					popup.animation = settings.PlayerAnimation;
			}
			FollowNumberColor(popup);
			if (a_bucket.blocked && settings.BlockIconRecolor)
				RetintIcon(popup, settings.BlockKindIconColor);
			if (a_bucket.sneak && settings.SneakIconRecolor)
				RetintIcon(popup, settings.SneakKindIconColor);
			Push(std::move(popup), headshot);
		}

		// --- отбор событий ---------------------------------------------------------------------
		void Accept(const FloatingDamageBridge::Event& a_event)
		{
			const auto drop = [&](std::string_view a_reason) {
				LogDrop(a_reason, a_event.kind, a_event.amount);
			};
			const auto& style = settings.Kinds[Index(a_event.kind)];
			if (!style.Enabled)
				return drop("kind disabled");
			const auto player = PlayerCharacter::GetSingleton();
			const auto target = a_event.target.get();
			if (!player || !target)
				return drop("target gone");
			// Труп: ДоТ и прочее по уже мертвой цели не нужны. Добивающий удар сюда не попадает: в момент удара
			// цель была жива, хотя к этому кадру уже мертва.
			if (a_event.targetDead)
				return;
			const auto attacker = a_event.attacker.get();
			const bool targetPlayer = target.get() == player;
			const bool targetFollower = IsFollower(target.get(), player);
			const bool selfDamage = attacker.get() == target.get() && !FloatingDamageBridge::IsGain(a_event.kind);
			if (selfDamage && targetPlayer && !settings.ShowSelfDamage)
				return drop("self-damage filter");

			if (a_event.kind == Kind::kHeal) {
				const bool allowed = targetPlayer   ? settings.HealOnPlayer :
				                     targetFollower ? settings.HealOnFollowers :
				                                      settings.HealOnOthers;
				if (!allowed)
					return drop("heal filter");
			} else if (!selfDamage || targetPlayer) {
				const bool attackerPlayer = attacker.get() == player;
				const bool attackerFollower = attacker && IsFollower(attacker.get(), player);
				const bool allowed =
					(attackerPlayer && settings.ShowPlayerDealt) || (targetPlayer && settings.ShowPlayerTaken) ||
					((targetFollower || attackerFollower) && settings.ShowFollowers) ||
					(!attackerPlayer && !targetPlayer && !targetFollower && !attackerFollower && settings.ShowNpcVsNpc);
				if (!allowed)
					return drop(std::format("whose-numbers filter, attacker {:08X}, target {:08X}",
						attacker ? attacker->GetFormID() : 0, target->GetFormID()));
			}
			if (settings.MaxDistance > 0.0f && !targetPlayer &&
				target->GetPosition().GetDistance(player->GetPosition()) > settings.MaxDistance)
				return drop("too far");

			float window = a_event.dot ? 1.0f / std::max(0.1f, settings.DotTicksPerSecond) : style.MergeWindow;
			// Первое число ДоТа почти сразу: иначе урон мороза и прочих заклинаний с длительностью ждет целый тик.
			if (a_event.dot && settings.DotFirstFast) {
				const auto key = (static_cast<std::uint64_t>(a_event.target.native_handle()) << 32) ^ a_event.source;
				const auto last = lastDotRelease.find(key);
				if (last == lastDotRelease.end() || elapsed - last->second > window * 1.5f)
					window = std::min(window, 0.2f);
				lastDotRelease[key] = elapsed;
			}
			for (auto& bucket : buckets) {
				if (window <= 0.f) break;
				if (bucket.window > 0.f && bucket.target == a_event.target && bucket.kind == a_event.kind && bucket.source == a_event.source &&
					bucket.dot == a_event.dot) {
					bucket.amount += a_event.amount;
					bucket.critical |= a_event.critical;
					bucket.blocked |= a_event.blocked;
					bucket.sneak |= a_event.sneak;
					bucket.power |= a_event.power;
					bucket.weaponHit |= a_event.weaponHit;
					if (a_event.hasPoint) {
						bucket.hasPoint = true;
						bucket.point = a_event.point;
					}
					return;
				}
			}
			buckets.push_back(Bucket{ .target = a_event.target,
				.kind = a_event.kind,
				.source = a_event.source,
				.dot = a_event.dot,
				.incoming = (targetPlayer || targetFollower),
				.amount = a_event.amount,
				.critical = a_event.critical,
				.hasPoint = a_event.hasPoint,
				.point = a_event.point,
				.blocked = a_event.blocked,
				.sneak = a_event.sneak,
				.power = a_event.power,
				.weaponHit = a_event.weaponHit,
				.window = window });
		}

		// Текст ALD — строкой под числом урона того же попадания. ALD шлет его в тот же кадр или чуть позже
		// урона; без готового числа даем соседней очереди еще кадр, а суммируемому удару — его окно.
		struct PendingLoc
		{
			TextEvent text;
			float age{};
			bool retried{};
		};
		std::vector<PendingLoc> pendingLocs;
		constexpr float kLocWait = 0.5f;

		std::string LocationalText(const TextEvent& a_text)
		{
			return settings.LocationalText.empty() ? a_text.text : settings.LocationalText;
		}

		std::string LocationalColor(const TextEvent& a_text)
		{
			return FloatingDamageColor(settings.LocationalOwnColor ? settings.LocationalColor :
				settings.LocationalText.empty() ? a_text.color : 0xFFFFFFu);
		}

		// Числа подходящего удара нет (ALD опоздал или удар без HitData): текст — отдельно, в точке экрана от ALD.
		void ShowLocationalAlone(const TextEvent& a_text)
		{
			Popup popup{ .screenFixed = true,
				.sx = a_text.x,
				.sy = a_text.y,
				.lifetime = settings.Lifetime,
				.text = LocationalText(a_text),
				.color = LocationalColor(a_text),
				.icon = LocIcon(),
				.iconScale = settings.LocationalIconScale,
				.scale = settings.LocationalScale,
				.pop = settings.PopScale,
				.animation = settings.Animation };
			if (!popup.icon.empty())
				popup.text.clear();
			popup.noStack = true;
			std::scoped_lock lock(popupsLock);
			popups.push_back(std::move(popup));
		}

		NiPoint3 LocationalPoint(Actor* target, int anchor, const Popup& hit)
		{
			if (anchor == static_cast<int>(FloatingDamageAnchor::kHitPoint) && !hit.hasHitPoint) {
				if (const auto head = NodePosition(target, "NPC Head [Head]")) return *head;
				return AnchorPoint(target, static_cast<int>(FloatingDamageAnchor::kHead), false, {});
			}
			return AnchorPoint(target, anchor, hit.hasHitPoint, hit.hitPoint);
		}

		// Число попадания в голову — свой размер и цвет. Число уже на экране: меняется в первые доли секунды.
		void MarkHeadshotNumber(Popup& a_popup)
		{
			a_popup.scale *= settings.LocationalNumberScale;
			// Своя точка появления. ALD присылает текст сразу за ударом: число успело показаться на кадр-другой.
			if (const auto target = a_popup.target.get(); target && target->Is3DLoaded() && !a_popup.screenFixed) {
				if (settings.LocationalNumberAnchor >= 0)
					a_popup.world =
						LocationalPoint(target.get(), settings.LocationalNumberAnchor, a_popup);
				a_popup.world.z += settings.LocationalNumberOffsetZ;
				a_popup.offset = a_popup.world - target->GetPosition();
			}
			a_popup.ownOffset = true;
			a_popup.offX = settings.OffsetX + settings.LocationalNumberOffsetX;
			a_popup.offY = settings.OffsetY + settings.LocationalNumberOffsetY;
			a_popup.hasSmooth = false;
			if (settings.LocationalRecolor)
				a_popup.color = FloatingDamageColor(settings.LocationalNumberColor);
			if (settings.LocationalIconRecolor)
				RetintIcon(a_popup, settings.LocationalKindIconColor);
		}

		// Вызывается под popupsLock; добавление отдельной метки может переместить popups.
		void DecorateLocational(Popup* it, const TextEvent& a_text)
		{
			if (it->blockTag) {
				it->loc = " ";  // метка блока заменяет «В голову»
				MarkHeadshotNumber(*it);
				return;
			}
			if (!settings.LocationalAttached) {
				// Отдельно: своя точка на той же цели и свой сдвиг.
				Popup popup{ .target = it->target,
					.lifetime = settings.Lifetime,
					.text = LocationalText(a_text),
					.color = LocationalColor(a_text),
					.icon = LocIcon(),
					.iconScale = settings.LocationalIconScale,
					.scale = settings.LocationalScale,
					.pop = settings.PopScale,
					.animation = settings.Animation };
				if (!popup.icon.empty())
					popup.text.clear();
				popup.ownOffset = true;
				popup.offX = settings.LocationalOffsetX;
				popup.offY = settings.LocationalOffsetY;
				popup.noStack = true;
				it->loc = " ";  // занято: второй текст ALD не цепляется к тому же удару
				MarkHeadshotNumber(*it);
				if (const auto target = it->target.get(); target && target->Is3DLoaded()) {
					popup.world = LocationalPoint(target.get(), settings.LocationalAnchor, *it);
					popup.world.z += settings.LocationalOffsetZ;
					popup.offset = popup.world - target->GetPosition();
				} else {
					popup.screenFixed = true;
					popup.sx = a_text.x;
					popup.sy = a_text.y;
				}
				popups.push_back(std::move(popup));
				return;
			}
			it->loc = LocationalText(a_text);
			it->locColor = LocationalColor(a_text);
			it->locIcon = LocIcon();
			MarkHeadshotNumber(*it);
		}

		bool AttachLocational(const TextEvent& a_text)
		{
			std::scoped_lock lock(popupsLock);
			for (auto it = popups.rbegin(); it != popups.rend(); ++it) {
				if (it->hit && it->loc.empty() && it->age < kLocWait + settings.Kinds[0].MergeWindow) {
					DecorateLocational(&*it, a_text);
					return true;
				}
			}
			return false;
		}

		void ReleaseTexts(std::vector<TextEvent>& a_new, float a_delta)
		{
			if (!settings.ShowLocational) {
				pendingLocs.clear();
				return;
			}
			for (auto& text : a_new)
				if (!text.text.empty())
					pendingLocs.push_back({ std::move(text) });
			for (auto it = pendingLocs.begin(); it != pendingLocs.end();) {
				it->age += a_delta;
				if (AttachLocational(it->text)) {
					it = pendingLocs.erase(it);
				} else if (it->retried && (it->age > kLocWait + settings.Kinds[0].MergeWindow ||
					std::none_of(buckets.begin(), buckets.end(), [](const Bucket& b) { return b.weaponHit; }))) {
					if (!settings.LocationalAttached)
						ShowLocationalAlone(it->text);
					it = pendingLocs.erase(it);
				} else {
					it->retried = true;
					++it;
				}
			}
		}

		// --- отрисовка в Scaleform ---------------------------------------------------------------
		// Числа — текстовые поля мувика нашего меню, двигаются в его AdvanceMovie по камере этого же кадра,
		// как в старом флешовом Floating Damage: PrismaUI рисует на кадр-два позже, число отставало от цели.
		// На число — пять полей: само число с критом, иконка вида урона, метки блока и скрытной атаки, множитель крита
		// сбоку и метка «В голову» (свое положение). Картинки — <img src='img://...'> в HTML.
		constexpr int kPoolSize = 64;
		constexpr float kRem = 16.0f;  // единиц сцены 1280×720 в rem: как 1 rem PrismaUI на 720p
		constexpr float kFieldWidth = 640.0f;
		constexpr float kFieldHeight = 240.0f;
		constexpr float kGutter = 2.0f;  // отступ текста от края поля во Flash
		constexpr auto kIconUrl = "img://";

		struct Slot
		{
			GFxValue main;
			GFxValue icon;
			GFxValue extra;
			GFxValue crit;  // множитель крита справа от числа (метки справа)
			GFxValue loc;   // текст или иконка Archery Locational Damage
		};

		struct Pool
		{
			GFxMovieView* movie{ nullptr };
			std::array<Slot, kPoolSize> slots;
			std::array<bool, kPoolSize> busy{};
			bool outline{ false };
			float outlineBlur{ 0.0f };
			float outlineStrength{ 0.0f };
			bool ready{ false };
		};
		Pool pool;
		std::vector<int> pendingHide;  // слоты ушедших чисел: прячутся в Render, на потоке мувика

		// Обводка поля: GlowFilter(color, alpha, blurX, blurY, strength, quality); выключена — пустой список фильтров.
		void SetFieldOutline(GFxValue& a_field, bool a_enabled, float a_blur, float a_strength)
		{
			GFxValue filters;
			pool.movie->CreateArray(&filters);
			if (a_enabled) {
				std::array<GFxValue, 6> args;
				args[0].SetNumber(0x000000);
				args[1].SetNumber(1.0);
				args[2].SetNumber(a_blur);
				args[3].SetNumber(a_blur);
				args[4].SetNumber(a_strength);
				args[5].SetNumber(1.0);
				GFxValue glow;
				pool.movie->CreateObject(&glow, "flash.filters.GlowFilter", args.data(), static_cast<std::uint32_t>(args.size()));
				filters.PushBack(glow);
			}
			a_field.SetMember("filters", filters);
		}

		void SetOutline(bool a_enabled, float a_blur, float a_strength)
		{
			pool.outline = a_enabled;
			pool.outlineBlur = a_blur;
			pool.outlineStrength = a_strength;
			for (auto& slot : pool.slots)
				for (auto* field : { &slot.main, &slot.extra, &slot.crit, &slot.loc })
					SetFieldOutline(*field, a_enabled, a_blur, a_strength);
		}

		void CreateField(GFxMovieView& a_movie, GFxValue& a_root, GFxValue& a_field, const std::string& a_name, int a_depth)
		{
			std::array<GFxValue, 6> args;
			args[0].SetString(a_name.c_str());
			args[1].SetNumber(static_cast<double>(a_depth));
			args[2].SetNumber(-9999.0);
			args[3].SetNumber(-9999.0);
			args[4].SetNumber(kFieldWidth);
			args[5].SetNumber(kFieldHeight);
			a_root.Invoke("createTextField", nullptr, args.data(), args.size());
			a_movie.GetVariable(&a_field, std::format("_root.{}", a_name).c_str());
			a_field.SetMember("html", GFxValue(true));
			a_field.SetMember("embedFonts", GFxValue(true));
			a_field.SetMember("selectable", GFxValue(false));
			a_field.SetMember("multiline", GFxValue(true));
			a_field.SetMember("wordWrap", GFxValue(false));
			GFxValue::DisplayInfo hide;
			hide.SetVisible(false);
			a_field.SetDisplayInfo(hide);
		}

		void InitPool(GFxMovieView* a_movie)
		{
			pool = {};
			pool.movie = a_movie;
			GFxValue root;
			if (!a_movie->GetVariable(&root, "_root"))
				return;
			for (int i = 0; i < kPoolSize; ++i) {
				CreateField(*a_movie, root, pool.slots[i].main, std::format("fd_{}", i), 100 + i * 5);
				CreateField(*a_movie, root, pool.slots[i].icon, std::format("fdi_{}", i), 101 + i * 5);
				CreateField(*a_movie, root, pool.slots[i].extra, std::format("fde_{}", i), 102 + i * 5);
				CreateField(*a_movie, root, pool.slots[i].crit, std::format("fdc_{}", i), 103 + i * 5);
				CreateField(*a_movie, root, pool.slots[i].loc, std::format("fdl_{}", i), 104 + i * 5);
			}
			pool.ready = true;
			SetOutline(renderSettings.OutlineText, renderSettings.OutlineBlur, renderSettings.OutlineStrength);
		}

		void HideField(GFxValue& a_field)
		{
			GFxValue::DisplayInfo hide;
			hide.SetVisible(false);
			a_field.SetDisplayInfo(hide);
		}

		void Hide(int a_slot)
		{
			HideField(pool.slots[a_slot].main);
			HideField(pool.slots[a_slot].icon);
			HideField(pool.slots[a_slot].extra);
			HideField(pool.slots[a_slot].crit);
			HideField(pool.slots[a_slot].loc);
			pool.busy[a_slot] = false;
		}

		int ClaimSlot()
		{
			for (int i = 0; i < kPoolSize; ++i)
				if (!pool.busy[i]) {
					pool.busy[i] = true;
					return i;
				}
			return -1;
		}

		using NumberMotion::EaseOut;
		using NumberMotion::Motion;


		int Px(float a_value) { return std::max(1, static_cast<int>(std::lround(a_value))); }

		// a_inline — картинка в строке текста (метки): опущена к базовой линии; отдельная иконка — без сдвига.
		std::string ImageHtml(const std::string& a_icon, int a_size, float a_pad, bool a_inline)
		{
			const int size = std::max(1, static_cast<int>(std::lround(a_size * a_pad)));
			return std::format("<img src='{}{}' width='{}' height='{}' vspace='{}'>", kIconUrl, a_icon, size, size,
				a_inline ? -size / 5 : 0);
		}

		std::string ImageHtml(const std::string& a_icon, int a_size)
		{
			return ImageHtml(a_icon, a_size, IconPad(a_icon), true);
		}

		// Число и множитель крита.
		std::string CritMultColor(const Popup& a_popup, const FloatingDamageSettings& s)
		{
			return s.CritMultNumberColor ? a_popup.color : FloatingDamageColor(s.CritMultColor);
		}

		std::string MainHtml(const Popup& a_popup, const FloatingDamageSettings& s, float a_size)
		{
			return std::format("<p align='center'><font face='{}' size='{}' color='{}'>{}</font></p>", s.FontFace, Px(a_size),
				a_popup.color, a_popup.text);
		}

		// The critical label has its own position, font size and opacity.
		std::string CritHtml(const Popup& a_popup, const FloatingDamageSettings& s, float a_size, std::string_view a_align)
		{
			return std::format("<p align='{}'><font face='{}' size='{}' color='{}'>{}</font></p>", a_align, s.FontFace,
				Px(a_size * s.CritMultScale), CritMultColor(a_popup, s), Localization::Text("CRIT"));
		}

		// Строка меток целиком из картинок — непрозрачность иконок; прозрачность задается полю, а не картинке внутри него.
		bool RowIsIcons(const Popup& a_popup, bool a_withLoc)
		{
			return (!a_withLoc || !a_popup.locIcon.empty()) &&
			       std::ranges::all_of(a_popup.tags, [](const Tag& a_tag) { return !a_tag.icon.empty(); });
		}

		bool HasLoc(const Popup& a_popup) { return !a_popup.locIcon.empty() || (!a_popup.loc.empty() && a_popup.loc != " "); }

		// Метка «В голову» в одной строке с другими метками.
		std::string LocInline(const Popup& a_popup, const FloatingDamageSettings& s, float a_size)
		{
			if (!a_popup.locIcon.empty())
				return ImageHtml(a_popup.locIcon, Px(a_size * 0.75f * s.LocationalIconScale));
			return std::format("<font size='{}' color='{}'>{}</font>", Px(a_size * 0.6f * s.LocationalScale), a_popup.locColor,
				a_popup.loc);
		}

		// Между иконками «В голову» и скрытной атаки — 80% обычного пробела; текстовые метки без изменений.
		void AppendLocTagGap(std::string& a_html, const Popup& a_popup, float a_size)
		{
			if (!a_popup.locIcon.empty() && !a_popup.tags.front().icon.empty())
				std::format_to(std::back_inserter(a_html), "<font size='{}'> </font>", Px(a_size * 0.6f * 0.8f));
			else
				a_html += " ";
		}

		// Метки сбоку от числа — одной строкой: «В голову» (a_withLoc), дальше блок или скрытная атака.
		std::string SideHtml(const Popup& a_popup, const FloatingDamageSettings& s, float a_size, bool a_withLoc, bool left)
		{
			std::string html = std::format("<p align='{}'><font face='{}' size='{}'>", left ? "right" : "left", s.FontFace,
				Px(a_size * 0.6f));
			bool first = true;
			const auto separate = [&] {
				if (!first)
					html += " ";
				first = false;
			};
			if (a_withLoc) {
				html += LocInline(a_popup, s, a_size);
				AppendLocTagGap(html, a_popup, a_size);
			}
			for (const auto& tag : a_popup.tags) {
				separate();
				if (!tag.icon.empty())
					html += ImageHtml(tag.icon, Px(a_size * 0.75f * tag.scale));
				else
					html +=
						std::format("<font size='{}' color='{}'>{}</font>", Px(a_size * 0.6f * tag.scale), tag.color, tag.text);
			}
			html += "</font></p>";
			return html;
		}

		// Высота строки меток сбоку — по самой крупной метке.
		float SideHeight(const Popup& a_popup, float a_size)
		{
			float height = 0.0f;
			for (const auto& tag : a_popup.tags)
				height = std::max(height, tag.icon.empty() ? a_size * 0.6f * tag.scale * 1.2f : a_size * 0.75f * tag.scale);
			return height;
		}

		// Метка «В голову»: иконка или текст ALD. Сбоку — чуть мельче, чем под числом.
		std::string LocHtml(const Popup& a_popup, const FloatingDamageSettings& s, float a_size, std::string_view a_align,
			bool a_side)
		{
			if (!a_popup.locIcon.empty())
				return std::format("<p align='{}'>{}</p>", a_align,
					ImageHtml(a_popup.locIcon, Px(a_size * (a_side ? 0.75f : 1.0f) * s.LocationalIconScale)));
			return std::format("<p align='{}'><font face='{}' size='{}' color='{}'>{}</font></p>", a_align, s.FontFace,
				Px(a_size * (a_side ? 0.6f : 0.7f) * s.LocationalScale), a_popup.locColor, a_popup.loc);
		}

		float LocHeight(const Popup& a_popup, const FloatingDamageSettings& s, float a_size, bool a_side)
		{
			if (!a_popup.locIcon.empty())
				return a_size * (a_side ? 0.75f : 1.0f) * s.LocationalIconScale;
			return a_size * (a_side ? 0.72f : 0.85f) * s.LocationalScale;
		}

		// Строка под числом: «В голову» (a_withLoc), дальше метки блока / скрытной атаки.
		std::string ExtraHtml(const Popup& a_popup, const FloatingDamageSettings& s, float a_size, bool a_withLoc)
		{
			std::string html;
			if (!a_popup.tags.empty()) {
				html += std::format("<p align='center'><font face='{}' size='{}'>", s.FontFace, Px(a_size * 0.6f));
				if (a_withLoc) {
					html += LocInline(a_popup, s, a_size);
					AppendLocTagGap(html, a_popup, a_size);
				}
				for (std::size_t i = 0; i < a_popup.tags.size(); ++i) {
					const auto& tag = a_popup.tags[i];
					if (i > 0)
						html += " ";
					if (!tag.icon.empty())
						html += ImageHtml(tag.icon, Px(a_size * 0.75f * tag.scale));
					else
						html += std::format("<font size='{}' color='{}'>{}</font>", Px(a_size * 0.6f * tag.scale), tag.color,
							tag.text);
				}
				html += "</font></p>";
			}
			return html;
		}

		// Перекраска иконки: сплошной цвет по ее форме (умножение 0, прибавка — цвет), иначе исходные цвета.
		void Render(GFxMovieView* a_movie)
		{
			std::scoped_lock lock(popupsLock);
			if (popups.empty() && pendingHide.empty())
				return;
			if (!pool.ready || pool.movie != a_movie) {
				InitPool(a_movie);
				pendingHide.clear();
				for (auto& popup : popups) popup.slot = -1;
			}
			if (!pool.ready)
				return;
			for (const int slot : pendingHide) Hide(slot);
			pendingHide.clear();
			const auto& s = renderSettings;
			if (pool.outline != s.OutlineText || pool.outlineBlur != s.OutlineBlur || pool.outlineStrength != s.OutlineStrength)
				SetOutline(s.OutlineText, s.OutlineBlur, s.OutlineStrength);

			if (popups.empty())
				return;
			const auto camera = s.DistanceScaling ? Main::WorldRootCamera() : nullptr;
			const auto rect = a_movie->GetVisibleFrameRect();
			const float width = rect.right - rect.left;
			const float height = rect.bottom - rect.top;

			for (auto& popup : popups) {
				float nx = popup.sx, ny = popup.sy;
				bool onScreen = true;
				float distanceScale = 1.0f;
				if (!popup.screenFixed) {
					auto point = popup.world;
					if (s.Track) {
						if (const auto target = popup.target.get(); target && target->Is3DLoaded())
							point = target->GetPosition() + popup.offset;
					}
					onScreen = Project(point, nx, ny);
					// Дальше от камеры — мельче, и сдвиги в пикселях меньше: иначе число уходит от далекой цели.
					if (s.DistanceScaling && camera) {
						const float distance = point.GetDistance(camera->world.translate);
						if (distance > s.DistanceFull)
							distanceScale = std::max(s.DistanceMinScale, s.DistanceFull / distance);
					}
					// Сглаживание: гасит дрожь камеры ценой небольшого отставания.
					if (onScreen && popup.hasSmooth && s.ScreenSmoothing > 0.0f) {
						const float k = 1.0f - s.ScreenSmoothing;
						popup.smoothX += (nx - popup.smoothX) * k;
						popup.smoothY += (ny - popup.smoothY) * k;
						nx = popup.smoothX;
						ny = popup.smoothY;
					} else {
						popup.smoothX = nx;
						popup.smoothY = ny;
					}
					popup.hasSmooth = onScreen;
				}
				if (popup.slot < 0)
					popup.slot = ClaimSlot();
				if (popup.slot < 0)
					continue;
				auto& slot = pool.slots[popup.slot];
				if (!onScreen) {
					HideField(slot.main);
					HideField(slot.icon);
					HideField(slot.extra);
					HideField(slot.crit);
					HideField(slot.loc);
					continue;
				}

				const float t = std::clamp(popup.age / std::max(0.05f, popup.lifetime), 0.0f, 1.0f);
				float mx = 0.0f, my = 0.0f, alpha = 1.0f;
				Motion(popup.animation, t, mx, my, alpha);
				const float popT = std::clamp(popup.age / std::max(0.01f, s.PopDuration), 0.0f, 1.0f);
				const float pop = popup.pop + (1.0f - popup.pop) * EaseOut(popT);
				const float size = s.FontSize * kRem * popup.scale * pop * distanceScale;
				const float rem = kRem * distanceScale;
				const float opacity = alpha * s.Opacity * 100.0f;
				const float iconOpacity = alpha * s.IconOpacity * 100.0f;
				const float critOpacity = alpha * s.CritMultOpacity * 100.0f;

				// Опорная точка — низ всего блока; строки под числом — ниже строки с числом.
				const float offX = popup.ownOffset ? popup.offX : s.OffsetX;
				const float offY = popup.ownOffset ? popup.offY : s.OffsetY;
				const float x = rect.left + nx * width + (offX + popup.jitter * s.Spread * mx) * rem;
				const float mainHeight = size * 1.2f;
				const bool hasLoc = HasLoc(popup);
				const bool hasSide = !popup.tags.empty();
				const int tagPlace = !hasSide ? 0 : popup.blockTag ? s.BlockPlace : s.SneakPlace;
				const int tagAlign = popup.blockTag ? s.BlockVAlign : s.SneakVAlign;
				const bool tagLeft = tagPlace == 2;
				// «В голову» там же, где другие метки, — с ними в один ряд, в их поле.
				const bool locWithTags = hasLoc && hasSide &&
				                         s.LocationalPlace == tagPlace && (!tagPlace || s.LocationalVAlign == tagAlign);
				const bool locBelow = hasLoc && !locWithTags && s.LocationalPlace == 0;
				const float locBelowHeight = locBelow ? LocHeight(popup, s, size, false) : 0.0f;
				const float extraHeight = tagPlace || !hasSide ? 0.0f :
				                          locWithTags ? std::max(size * 0.75f, LocHeight(popup, s, size, true)) :
				                                        size * 0.75f;
				const float yMain = rect.top + ny * height - (offY + popup.stack * s.FontSize * 1.15f) * rem + my * s.Rise * rem -
				                    mainHeight - locBelowHeight - extraHeight;

				const auto fieldTextWidth = [](GFxValue& a_field, float a_fallback) {
					GFxValue width;
					return a_field.GetMember("textWidth", &width) && width.IsNumber() ? static_cast<float>(width.GetNumber()) :
					                                                                    a_fallback;
				};
				slot.main.SetTextHTML(MainHtml(popup, s, size).c_str());
				// Поле цифр центрируется независимо от ширины текста; ширина нужна соседним элементам.
				const bool iconShown = !popup.icon.empty() && !popup.text.empty();
				const bool needDigitsWidth = popup.crit || tagPlace || (hasLoc && !locWithTags && !locBelow) || iconShown;
				const float digitsWidth = needDigitsWidth ? fieldTextWidth(slot.main, size) : 0.0f;
				// Множитель в строке с числом — своим полем справа от цифр, вся пара по центру.
				const bool critInline = popup.crit && s.CritPlace == 0;
				float critInlineWidth = 0.0f;
				if (critInline) {
					slot.crit.SetTextHTML(CritHtml(popup, s, size, "left").c_str());
					critInlineWidth = size * s.CritMultScale * 0.25f + fieldTextWidth(slot.crit, size);
				}
				const float digitsCenter = x - critInlineWidth * 0.5f;
				GFxValue::DisplayInfo mainInfo;
				mainInfo.SetPosition(digitsCenter - kFieldWidth * 0.5f, yMain);
				mainInfo.SetAlpha(opacity);
				mainInfo.SetVisible(true);
				slot.main.SetDisplayInfo(mainInfo);
				if (critInline) {
					GFxValue::DisplayInfo info;
					// Базовая линия как у цифр: мельче шрифт — ниже верх поля.
					info.SetPosition(
						digitsCenter + digitsWidth * 0.5f + size * s.CritMultScale * 0.25f - kGutter + s.CritMultOffsetX * rem,
						yMain + size * 0.95f * (1.0f - s.CritMultScale) - s.CritMultOffsetY * rem);
					info.SetAlpha(critOpacity);
					info.SetVisible(true);
					slot.crit.SetDisplayInfo(info);
				}

				if (extraHeight > 0.0f) {
					slot.extra.SetTextHTML(ExtraHtml(popup, s, size, locWithTags).c_str());
					GFxValue::DisplayInfo info;
					info.SetPosition(x - kFieldWidth * 0.5f, yMain + mainHeight + locBelowHeight);
					info.SetAlpha(RowIsIcons(popup, locWithTags) ? iconOpacity : opacity);
					info.SetVisible(true);
					slot.extra.SetDisplayInfo(info);
				} else
					HideField(slot.extra);

				const float numberWidth = digitsWidth + critInlineWidth;
				const float iconSize = size * popup.iconScale;
				const float gap = iconSize * 0.15f;
				// Края цифр по вертикали (без межстрочного запаса поля).
				const float digitsTop = yMain + kGutter + size * 0.2f;
				const float digitsBottom = yMain + kGutter + size * 0.95f;
				// Середина между прежним yMain + size * 0.08 и привязкой над цифрами yMain + size * 0.2 - height * 0.9.
				const auto topFieldY = [&](float a_height, float a_taken = 0.0f) {
					return yMain + size * 0.14f - a_height * 0.45f - a_taken;
				};
				const float iconOffsetX = iconShown ? s.IconOffsetX * rem : 0.0f;
				const float iconOffsetY = iconShown ? s.IconOffsetY * rem : 0.0f;
				// Колонка сбоку: метки у одного края цифр, множитель крита — у другого. Снаружи от иконки, если она с той же стороны.
				// Поле слева выровнено по правому краю: его правая граница — у колонки.
				const auto sideFieldX = [&](bool a_left) {
					float sideX = a_left ? x - numberWidth * 0.5f - size * 0.12f : x + numberWidth * 0.5f + size * 0.12f;
					if (iconShown && (s.IconSide == 0) == a_left)
						sideX += a_left ? -std::max(0.0f, iconSize + gap - iconOffsetX) :
						                  std::max(0.0f, iconSize + gap + iconOffsetX);
					return a_left ? sideX - kFieldWidth + kGutter : sideX - kGutter;
				};
				// Сколько уже занято у каждого края колонки: [слева/справа][верх/низ]. Метка «В голову» с той же стороны
				// и у того же края встает следом, а не поверх.
				float used[2][2]{};
				const bool tagsBottom = tagAlign == 1;
				if (tagPlace) {
					slot.extra.SetTextHTML(SideHtml(popup, s, size, locWithTags, tagLeft).c_str());
					const float rowHeight = locWithTags ? std::max(SideHeight(popup, size), LocHeight(popup, s, size, true)) :
					                                      SideHeight(popup, size);
					GFxValue::DisplayInfo info;
					info.SetPosition(sideFieldX(tagLeft),
						tagsBottom ? digitsBottom - kGutter - rowHeight * 0.9f : topFieldY(rowHeight));
					info.SetAlpha(RowIsIcons(popup, locWithTags) ? iconOpacity : opacity);
					info.SetVisible(true);
					slot.extra.SetDisplayInfo(info);
					used[tagLeft][tagsBottom] += rowHeight;
				}
				if (s.CritPlace != 0 && popup.crit) {
					const bool critLeft = s.CritPlace == 2;
					slot.crit.SetTextHTML(CritHtml(popup, s, size, critLeft ? "right" : "left").c_str());
					const bool critBottom = s.CritAtBottom(tagPlace, tagAlign);
					const float taken = used[critLeft][critBottom];
					GFxValue::DisplayInfo info;
					info.SetPosition(sideFieldX(critLeft) + s.CritMultOffsetX * rem,
						(critBottom ? yMain + mainHeight - size * s.CritMultScale * 1.2f + taken :
						              topFieldY(size * s.CritMultScale * 1.2f, taken)) -
							s.CritMultOffsetY * rem);
					info.SetAlpha(critOpacity);
					info.SetVisible(true);
					slot.crit.SetDisplayInfo(info);
					used[critLeft][critBottom] += size * s.CritMultScale * 1.2f;
				} else if (!critInline)
					HideField(slot.crit);
				if (hasLoc && !locWithTags) {
					GFxValue::DisplayInfo info;
					if (locBelow) {
						slot.loc.SetTextHTML(LocHtml(popup, s, size, "center", false).c_str());
						info.SetPosition(x - kFieldWidth * 0.5f, yMain + mainHeight);
					} else {
						const bool locLeft = s.LocationalPlace == 2;
						const bool locBottom = s.LocationalVAlign == 1;
						const float rowHeight = LocHeight(popup, s, size, true);
						slot.loc.SetTextHTML(LocHtml(popup, s, size, locLeft ? "right" : "left", true).c_str());
						const float taken = used[locLeft][locBottom];
						info.SetPosition(sideFieldX(locLeft),
							locBottom ? digitsBottom - kGutter - rowHeight * 0.9f - taken : topFieldY(rowHeight, taken));
					}
					info.SetAlpha(popup.locIcon.empty() ? opacity : iconOpacity);
					info.SetVisible(true);
					slot.loc.SetDisplayInfo(info);
				} else
					HideField(slot.loc);

				// Иконка — своим размером рядом с числом; растет только с расстоянием и вспышкой, не с критом.
				if (!popup.icon.empty()) {
					// С обводкой холст шире самой иконки: рисуется крупнее и смещается на поля, сама картинка на том же месте.
					const float pad = IconPad(popup.icon);
					const float drawSize = iconSize * pad;
					const float iconX = (popup.text.empty() ? x - iconSize * 0.5f :
											s.IconSide == 1 ? x + numberWidth * 0.5f + gap :
															  x - numberWidth * 0.5f - gap - iconSize) -
					                    (drawSize - iconSize) * 0.5f;
					slot.icon.SetTextHTML(ImageHtml(popup.icon, Px(iconSize), pad, false).c_str());
					// Поле с картинкой бывает выше самой картинки (строка шрифта): ставится по середине своего текста.
					GFxValue iconHeight;
					const float boxHeight = slot.icon.GetMember("textHeight", &iconHeight) && iconHeight.IsNumber() ?
					                            std::max(drawSize, static_cast<float>(iconHeight.GetNumber())) :
					                            drawSize;
					const float iconCenter = popup.text.empty() || s.IconVAlign == 0 ? (digitsTop + digitsBottom) * 0.5f :
					                         s.IconVAlign == 1                       ? digitsTop + iconSize * 0.5f :
					                                                                   digitsBottom - iconSize * 0.5f;
					const float iconTop = iconCenter - boxHeight * 0.5f;
					GFxValue::DisplayInfo info;
					info.SetPosition(iconX - kGutter + iconOffsetX, iconTop - kGutter - iconOffsetY);
					info.SetAlpha(alpha * s.IconOpacity * 100.0f);
					info.SetVisible(true);
					slot.icon.SetDisplayInfo(info);
				} else
					HideField(slot.icon);
			}
		}

		void ReleaseSlots(std::vector<Popup>& a_removed)
		{
			for (const auto& popup : a_removed)
				if (popup.slot >= 0)
					pendingHide.push_back(popup.slot);
		}

		void ClearPopups()
		{
			std::scoped_lock lock(popupsLock);
			ReleaseSlots(popups);
			popups.clear();
		}

		// --- меню «Floating Damage V2» -----------------------------------------------------------
		// Имя — от старого мода: Archery Locational Damage ищет открытое меню с ним и зовет в его мувике
		// _root.widget.PopupText(тексты[], размеры[], цвета[], x, y, ...). Мувик почти пустой
		// (Interface/STB_FloatingDamageV2.swf, сцена 1280×720), функция — наша, числа рисуем в нем же.
		constexpr std::string_view kMenuName = "Floating Damage V2";
		std::atomic_bool menuRegistered{ false };

		class PopupTextHandler : public GFxFunctionHandler
		{
		public:
			void Call(Params& a_params) override
			{
				if (a_params.argCount < 5 || !a_params.args[0].IsArray())
					return;
				const auto& texts = a_params.args[0];
				const auto& colors = a_params.args[2];
				const float x = a_params.args[3].IsNumber() ? static_cast<float>(a_params.args[3].GetNumber()) : 0.5f;
				const float y = a_params.args[4].IsNumber() ? static_cast<float>(a_params.args[4].GetNumber()) : 0.75f;
				static std::atomic_int logged{ 0 };
				if (logged++ < 5)
					logger::info("FloatingDamage: ALD PopupText, {} texts at {:.3f} {:.3f}", texts.GetArraySize(), x, y);
				std::scoped_lock lock(queueLock);
				if (!worldActive)
					return;
				if (textQueue.size() >= 512) return;
				TextEvent event{ .x = x, .y = y };
				for (std::uint32_t i = 0; i < texts.GetArraySize(); ++i) {
					GFxValue text, color;
					if (!texts.GetElement(i, &text) || !text.IsString() || !*text.GetString())
						continue;
					if (event.text.empty()) {
						if (colors.IsArray() && colors.GetElement(i, &color) && color.IsNumber())
							event.color = static_cast<std::uint32_t>(color.GetNumber());
					} else {
						event.text += ' ';
					}
					event.text += text.GetString();
				}
				// Строки одного PopupText описывают одно попадание с общей позицией.
				if (!event.text.empty()) {
					suppliedTagColor.store(event.color, std::memory_order_relaxed);
					textQueue.push_back(std::move(event));
				}
			}
		};

		class FloatingDamageMenu : public IMenu
		{
		public:
			FloatingDamageMenu()
			{
				menuFlags.set(UI_MENU_FLAGS::kAlwaysOpen, UI_MENU_FLAGS::kAllowSaving, UI_MENU_FLAGS::kRequiresUpdate);
				depthPriority = 0;
				inputContext = Context::kNone;
				if (!BSScaleformManager::GetSingleton()->LoadMovieEx(this, "STB_FloatingDamageV2", [](GFxMovieDef*) {}) ||
					!uiMovie) {
					logger::warn("FloatingDamage: Interface/STB_FloatingDamageV2.swf not loaded, floating damage is off");
					return;
				}
				InstallWidget();
				logger::info("FloatingDamage: \"{}\" menu created", kMenuName);
			}

			void AdvanceMovie(float a_interval, std::uint32_t a_currentTime) override
			{
				IMenu::AdvanceMovie(a_interval, a_currentTime);
				if (!uiMovie)
					return;
				FloatingDamageUI::Update(a_interval);
				// Корень мувика перестраивается на первом кадре: функцию для ALD ставим заново, если ее там нет.
				GFxValue existing;
				if (!uiMovie->GetVariable(&existing, "_root.widget.PopupText") || existing.IsUndefined())
					InstallWidget();
				Render(uiMovie.get());
			}

			void InstallWidget()
			{
				static GPtr<PopupTextHandler> handler{ new PopupTextHandler() };
				GFxValue root, widget, function;
				uiMovie->CreateObject(&widget);
				uiMovie->CreateFunction(&function, handler.get());
				widget.SetMember("PopupText", function);
				if (uiMovie->GetVariable(&root, "_root"))
					root.SetMember("widget", widget);
			}

			static IMenu* Create() { return new FloatingDamageMenu(); }
		};

		// При старте через coc / быстрый старт kPostLoadGame не приходит — меню открываем сами.
		void EnsureMenuOpen()
		{
			if (!menuRegistered || UI::GetSingleton()->IsMenuOpen(kMenuName))
				return;
			UIMessageQueue::GetSingleton()->AddMessage(kMenuName, UI_MESSAGE_TYPE::kShow, nullptr);
			static int requests = 0;
			if (requests++ < 3)
				logger::info("FloatingDamage: \"{}\" menu requested", kMenuName);
		}
	}

	void Initialize()
	{
		auto ui = UI::GetSingleton();
		if (ui->menuMap.contains(BSFixedString(kMenuName))) {
			logger::warn("FloatingDamage: menu \"{}\" is already registered (old Floating Damage V2?), floating damage is off",
				kMenuName);
			return;
		}
		ui->Register(kMenuName, FloatingDamageMenu::Create);
		menuRegistered = true;
	}

	void Reset()
	{
		{
			std::scoped_lock lock(queueLock);
			worldActive = false;
			queue.clear();
			textQueue.clear();
			pendingPreview.reset();
		}
		buckets.clear();
		pendingLocs.clear();
		lastDotRelease.clear();
		elapsed = 0.0f;
		wasVisible = false;
		ClearPopups();
	}

	void OnGameLoaded()
	{
		{
			std::scoped_lock lock(queueLock);
			worldActive = true;
		}
		EnsureMenuOpen();
	}

	void OnLoadingScreenClosed()
	{
		const auto ui = UI::GetSingleton();
		if (ui && ui->IsMenuOpen(HUDMenu::MENU_NAME) && !ui->IsMenuOpen(MainMenu::MENU_NAME))
			EnsureMenuOpen();
	}

	void SetSettings(const FloatingDamageSettings& a_settings)
	{
		std::scoped_lock lock(settingsLock);
		pendingSettings = a_settings;
		settingsChanged = true;
	}

	std::uint32_t SuppliedTagColor() { return suppliedTagColor.load(std::memory_order_relaxed); }

	void Preview(Kind kind, bool critical, bool blocked, bool sneak, bool power, bool player, bool headshot)
	{
		std::scoped_lock lock(queueLock);
		if (worldActive && Index(kind) < FloatingDamageKindCount)
			pendingPreview = Sample{ kind, critical, blocked, sneak, power, player, headshot };
	}

	std::vector<std::string> IconFiles()
	{
		std::vector<std::string> files;
		std::error_code error;
		for (std::filesystem::directory_iterator it(kIconDirectory, error), end; !error && it != end; it.increment(error)) {
			if (!it->is_regular_file(error))
				continue;
			auto ext = it->path().extension().string();
			std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (ext == ".dds")
				files.push_back(it->path().filename().string());
		}
		std::ranges::sort(files);
		return files;
	}


	void Update(float a_delta)
	{
		if (settingsChanged.exchange(false)) {
			std::scoped_lock lock(settingsLock, popupsLock);
			settings = pendingSettings;
			renderSettings = settings;
		}

		const bool visible = IsWidgetVisible();
		auto* ui = UI::GetSingleton();
		const bool keepPotionHeals = !visible && settings.Enabled && ui && ui->GameIsPaused() &&
			!ui->IsMenuOpen(LoadingMenu::MENU_NAME) && !ui->IsMenuOpen(MainMenu::MENU_NAME);
		std::optional<Sample> preview;
		// Retain both queue buffers instead of allocating/freeing them on each hit.
		static std::vector<FloatingDamageBridge::Event> events;
		static std::vector<TextEvent> texts;
		events.clear();
		texts.clear();
		{
			std::scoped_lock lock(queueLock);
			if (!worldActive)
				return;
			if (!settings.Enabled)
				pendingPreview.reset();
			else if (visible)
				preview = std::exchange(pendingPreview, std::nullopt);
			if (visible) {
				events.swap(queue);
				texts.swap(textQueue);
			} else {
				std::erase_if(queue, [keepPotionHeals](const auto& event) {
					return !keepPotionHeals || !event.deferWhilePaused;
				});
				textQueue.clear();
			}
		}


		if (!visible) {
			if (wasVisible) {
				buckets.clear();
				pendingLocs.clear();
				lastDotRelease.clear();
				ClearPopups();
			}
			wasVisible = false;
			return;
		}
		wasVisible = true;

		const float delta = a_delta;
		elapsed += delta;
		if (lastDotRelease.size() > 1024)
			lastDotRelease.clear();

		for (const auto& event : events) Accept(event);
		for (auto it = buckets.begin(); it != buckets.end();) {
			it->age += delta;
			if (it->age >= it->window) {
				Release(*it);
				it = buckets.erase(it);
			} else
				++it;
		}
		ReleaseTexts(texts, delta);
		if (preview && settings.Kinds[Index(preview->kind)].Enabled) {
			auto* player = preview->player ? PlayerCharacter::GetSingleton() : nullptr;
			ActorHandle target = player ? player->GetHandle() : ActorHandle{};
			const bool headshot = preview->headshot && settings.ShowLocational;
			if (headshot) {
				if (const auto* pick = CrosshairPickData::GetSingleton()) {
					if (const auto ref = pick->targetActor.get(); ref && ref->As<Actor>())
						target = ref->As<Actor>()->GetHandle();
				}
			}
			if (!preview->player || player) {
				TextEvent label;
				if (headshot) {
					label.color = SuppliedTagColor();
					label.text = Localization::Text("Head");
					label.y = 0.5f;
				}
				Release(Bucket{ .target = target,
					.kind = preview->kind, .incoming = preview->player, .amount = PreviewValue(preview->kind).amount,
					.critical = preview->critical, .blocked = preview->blocked, .sneak = preview->sneak,
					.power = preview->power }, true, headshot ? &label : nullptr);
			}
		}

		std::scoped_lock lock(popupsLock);
		std::erase_if(popups, [delta](Popup& popup) {
			popup.age += delta;
			if (popup.age <= popup.lifetime)
				return false;
			if (popup.slot >= 0)
				pendingHide.push_back(popup.slot);
			return true;
		});
	}
}

namespace FloatingDamageBridge
{
	void Push(const Event& a_event)
	{
		if (!FloatingDamageUI::menuRegistered)
			return;
		std::scoped_lock lock(FloatingDamageUI::queueLock);
		if (FloatingDamageUI::worldActive && FloatingDamageUI::queue.size() < 512)
			FloatingDamageUI::queue.push_back(a_event);
	}
}
