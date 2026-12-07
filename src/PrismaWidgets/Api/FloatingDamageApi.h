#pragma once

#include <array>
#include <cstdint>
#include <format>
#include <string>

namespace PrismaWidgets::Api
{
	// Виды урона — в порядке FloatingDamageBridge::Kind.
	inline constexpr std::array<const char*, 11> FloatingDamageKindIds{ "physical", "fire", "frost", "shock", "magic", "poison",
		"absorb", "bleed", "reflect", "heal", "drowning" };
	inline constexpr std::array<const char*, 11> FloatingDamageKindNames{ "Physical", "Fire", "Frost", "Shock", "Magic", "Poison",
		"Spell absorption", "Bleeding", "Reflection", "Healing", "Drowning" };
	inline constexpr std::size_t FloatingDamageKindCount = FloatingDamageKindIds.size();

	// Где висит число: точка попадания есть только у ударов оружием и снарядов, у остальных — центр тела.
	enum class FloatingDamageAnchor : int
	{
		kHitPoint,
		kBody,
		kHead,
		kFeet
	};
	inline constexpr std::array<const char*, 4> FloatingDamageAnchorNames{ "Impact point", "Body", "Head",
		"Feet" };

	struct FloatingDamageKindStyle
	{
		bool Enabled{ true };
		std::uint32_t Color{ 0xFFFFFF };
		float Scale{ 1.0f };
		std::string Icon;           // DDS из Data/Textures/STB/FloatingDamage; пусто — без иконки
		float IconScale{ 1.0f };    // размер иконки от размера числа: растет с ним (вид, крит, силовая...)
		float MergeWindow{ 0.0f };  // с: урон одного источника по цели за это время — одним числом
		int Anchor{ static_cast<int>(FloatingDamageAnchor::kHitPoint) };
		bool IconTint{ false };  // перекрасить иконку в IconColor
		std::uint32_t IconColor{ 0xFFFFFF };
	};

	struct FloatingDamageSettings
	{
		bool Enabled{ true };
		std::array<FloatingDamageKindStyle, FloatingDamageKindCount> Kinds{};

		// Вид
		std::string FontFace{ "$EverywhereMediumFont" };  // имя из fontconfig.txt ($...) или шрифта в его библиотеках
		float FontSize{ 1.5f };                           // rem
		float Opacity{ 0.9f };
		float Lifetime{ 1.4f };          // с на экране
		int Animation{ 3 };              // 0 подъем, 1 на месте, 2 ускорение, 3 подскок, 4 падение
		float Rise{ 4.0f };              // rem: путь числа за время жизни
		float Spread{ 1.5f };            // rem: случайный разброс, чтобы числа не накладывались
		bool ShowIcons{ true };          // иконки на числах врагов и всех, кроме игрока
		bool ShowIconsOnPlayer{ true };  // иконки на уроне и лечении самого игрока
		int IconSide{ 0 };               // 0 слева, 1 справа
		int IconVAlign{ 0 };             // 0 по центру числа, 1 по верху цифр, 2 по низу
		float IconOffsetX{ 0.0f };       // rem от выбранного положения: вправо
		float IconOffsetY{ 0.0f };       // rem от выбранного выравнивания: вверх
		bool IconsNumberColor{ false };  // иконки цвета своего числа
		float IconOpacity{ 0.9f };       // непрозрачность иконки вида урона, отдельно от числа
		bool OutlineText{ false };       // как у старого Floating Damage и Untarnished UI — без обводки
		float OutlineStrength{ 4.0f };   // насыщенность обводки (GlowFilter.strength)
		float OutlineBlur{ 2.0f };       // ширина обводки, пикселей
		// Обводка иконок (вида урона и меток) — своя, как у текста; рисуется в копии текстуры
		bool OutlineIcons{ false };
		float IconOutlineStrength{ 4.0f };
		float IconOutlineBlur{ 2.0f };
		// Вспышка при появлении: число появляется крупнее и за PopDuration сжимается до обычного
		float PopScale{ 1.35f };     // 1 — без вспышки
		float CritPopScale{ 1.6f };  // у крита
		float PopDuration{ 0.25f };  // с

		// Крит
		bool ShowCritMult{ true };  // Vanilla's flat critical bonus is marked "CRIT", never as a multiplier.
		std::uint32_t CritMultColor{ 0xFF8C00 };
		bool CritMultNumberColor{ false };
		float CritMultOpacity{ 0.9f };
		float CritMultScale{ 0.62f };       // Badge size relative to the damage number.
		float CritMultOffsetX{ 0.0f };     // rem от исходного положения: вправо
		float CritMultOffsetY{ 0.0f };     // rem от исходного положения: вверх
		float CriticalScale{ 1.4f };
		bool CritRecolor{ false };  // перекрашивать само число крита
		std::uint32_t CritColor{ 0xFF8C00 };

		// Силовая атака
		float PowerScale{ 1.25f };
		float PowerPopScale{ 1.5f };
		bool PowerRecolor{ false };
		std::uint32_t PowerColor{ 0xFFC04D };

		// Метки
		// Метки (блок, скрытная атака, «В голову») справа от числа по его верху, множитель крита — справа снизу;
		// иначе метки строками под числом, множитель — рядом с числом
		bool TagsRight{ false };  // сбоку от числа (имя ключа INI осталось от «справа»)
		bool TagsLeft{ false };   // сбоку — слева от числа
		int TagsVAlign{ 0 };      // сбоку: 0 по верху цифр, 1 по низу; множитель крита — у другого края
		bool ShowBlockTag{ true };
		std::string BlockTag{ "Block" };
		bool ShowSneakTag{ true };
		std::string SneakTag{ "Sneak" };
		std::uint32_t BlockColor{ 0xE2E2E2 };
		std::uint32_t SneakColor{ 0xFF8C00 };
		std::string BlockIcon{ "stb-block.dds" };  // DDS вместо текста; пусто — текст
		std::string SneakIcon{ "stb-sneak-white.dds" };
		// Перекраска иконок меток; выключено — исходные цвета картинки
		bool BlockIconTint{ false };
		std::uint32_t BlockIconColor{ 0xE2E2E2 };
		bool SneakIconTint{ false };
		std::uint32_t SneakIconColor{ 0xFF8C00 };
		float BlockTagScale{ 1.0f };
		float SneakTagScale{ 1.0f };
		// Удар в блок и скрытный — еще и самим числом: размер и цвет
		float BlockScale{ 1.0f };
		bool BlockRecolor{ false };
		std::uint32_t BlockNumberColor{ 0xE2E2E2 };
		float SneakScale{ 1.0f };
		bool SneakRecolor{ false };
		std::uint32_t SneakNumberColor{ 0xFF8C00 };
		// И иконка вида урона у такого числа
		bool BlockIconRecolor{ false };
		std::uint32_t BlockKindIconColor{ 0xE2E2E2 };
		bool SneakIconRecolor{ false };
		std::uint32_t SneakKindIconColor{ 0xFF8C00 };

		// Чьи числа
		bool ShowPlayerDealt{ true };
		bool ShowPlayerTaken{ true };
		bool ShowFollowers{ true };  // урон компаньонов и по ним
		bool ShowNpcVsNpc{ false };
		bool IncomingRecolor{ true };  // урон по игроку и компаньонам своим цветом
		std::uint32_t IncomingColor{ 0xFF0000 };
		bool HealOnPlayer{ true };
		bool HealOnFollowers{ true };
		bool HealOnOthers{ true };
		float MinHeal{ 10.0f };
		float MinDamage{ 0.5f };
		float MaxDistance{ 0.0f };  // 0 — без ограничения

		// Длительный урон и лечение (DoT / HoT): тики копятся и показываются этим числом в секунду
		float DotTicksPerSecond{ 1.0f };
		bool DotFirstFast{ true };  // первое число ДоТа — через 0.2 с, дальше по тикам

		// Положение
		bool Track{ true };             // число следует за целью
		float OffsetX{ 0.0f };          // rem
		float OffsetY{ 0.0f };          // rem, вверх
		float OffsetZ{ 0.0f };          // ед. мира, вверх
		float BodyHeight{ 0.6f };       // «середина модели»: доля роста
		int AllKindsAnchor{ -1 };       // положение всех видов разом; -1 — свое у каждого вида
		float ScreenSmoothing{ 0.0f };  // 0..0.95: сглаживание движения по экрану
		// Размер от расстояния до камеры, как у старого Floating Damage
		bool DistanceScaling{ true };
		float DistanceFull{ 400.0f };     // ед. мира: ближе — полный размер
		float DistanceMinScale{ 0.45f };  // наименьший множитель размера
		// Числа на игроке от первого лица: модели в кадре нет — в точку экрана, как у старого мода
		// Урон и лечение на самом игроке
		float PlayerScale{ 1.0f };
		int PlayerAnimation{ -1 };    // -1 — как у всех
		int PlayerAnchor{ -1 };       // -1 — как у вида урона
		bool ShowSelfDamage{ true };  // урон, который игрок наносит сам себе (заклинания с ценой здоровьем)
		bool FirstPersonFixed{ true };
		float FirstPersonX{ 50.0f };  // % ширины экрана
		float FirstPersonY{ 75.0f };  // % высоты сверху

		// Хедшоты Archery Locational Damage
		bool ShowLocational{ true };
		bool LocationalOwnColor{ false };
		std::string LocationalText;                        // свой текст вместо текста ALD; пусто — как прислал ALD
		std::string LocationalIcon{ "stb-headshot.dds" };  // DDS вместо текста ALD; пусто — текст
		bool LocationalIconTint{ false };
		std::uint32_t LocationalIconColor{ 0xFFD200 };
		bool LocationalAttached{ true };  // при числе (см. LocationalPlace); иначе — отдельно, со своим положением
		int LocationalPlace{ 0 };         // при числе: 0 под ним, 1 справа, 2 слева
		int LocationalVAlign{ 0 };        // сбоку: 0 по верху цифр, 1 по низу
		// Где появляется само число при попадании в голову: -1 — как у вида урона; сдвиги — поверх общих
		int LocationalNumberAnchor{ -1 };
		float LocationalNumberOffsetX{ 0.0f };  // rem
		float LocationalNumberOffsetY{ 0.0f };  // rem, вверх
		float LocationalNumberOffsetZ{ 0.0f };  // ед. мира
		int LocationalAnchor{ static_cast<int>(FloatingDamageAnchor::kHitPoint) };
		float LocationalOffsetX{ 0.0f };  // rem
		float LocationalOffsetY{ 1.5f };  // rem, вверх
		float LocationalOffsetZ{ 0.0f };  // ед. мира
		std::uint32_t LocationalColor{ 0xFFD200 };
		float LocationalScale{ 1.0f };      // размер текста
		float LocationalIconScale{ 1.0f };  // размер иконки
		// Число урона попадания в голову — как у блока и скрытной атаки: размер и цвет
		float LocationalNumberScale{ 1.0f };
		bool LocationalRecolor{ false };
		std::uint32_t LocationalNumberColor{ 0xFFD200 };
		bool LocationalIconRecolor{ false };  // иконка вида урона у числа попадания в голову
		std::uint32_t LocationalKindIconColor{ 0xFFD200 };

		FloatingDamageSettings()
		{
			constexpr std::array<std::uint32_t, FloatingDamageKindCount> colors{ 0xFFFFFF, 0xFF7A2E, 0x86D6FF, 0xC9A2FF, 0xCAB2FF,
				0xA6D13A, 0x4FA3FF, 0xE0B85A, 0xFF5C7A, 0x00FF00, 0x58BCE1 };
			// У поглощения своей иконки пока нет
			constexpr std::array<const char*, FloatingDamageKindCount> icons{ "stb-physical.dds", "stb-fire.dds", "stb-frost.dds",
				"stb-shock.dds", "stb-magic.dds", "stb-poison.dds", "", "stb-bleed.dds", "stb-reflect.dds", "stb-heal.dds", "stb-breath.dds" };
			for (std::size_t i = 0; i < FloatingDamageKindCount; ++i) {
				Kinds[i].Color = colors[i];
				Kinds[i].Icon = icons[i];
				Kinds[i].IconColor = colors[i];
			}
			// Черные иконки яда и отражения на темном фоне не видны — красятся в цвет своего вида
			Kinds[5].IconTint = true;
			Kinds[8].IconTint = true;
			Kinds[7].Anchor = static_cast<int>(FloatingDamageAnchor::kBody);  // кровотечение
			Kinds[9].Anchor = static_cast<int>(FloatingDamageAnchor::kBody);  // лечение
			Kinds[8].Anchor = static_cast<int>(FloatingDamageAnchor::kBody);  // отражение
			Kinds[6].Anchor = static_cast<int>(FloatingDamageAnchor::kBody);  // поглощение
			Kinds[10].Anchor = static_cast<int>(FloatingDamageAnchor::kBody);  // утопление
		}
	};

	inline std::string FloatingDamageColor(std::uint32_t a_rgb) { return std::format("#{:06X}", a_rgb & 0xFFFFFF); }
}
