#pragma once

#include "REL/Pattern.h"

namespace CallContext
{
	// rel32 самого хука намеренно не входит ни в один шаблон.
	template <SKSE::stl::nttp::string Before, SKSE::stl::nttp::string After>
	struct Context
	{
		static constexpr auto before = (Before.length() + 1) / 3;
		static constexpr auto after = (After.length() + 1) / 3;

		static bool Match(std::uintptr_t site)
		{
			return REL::make_pattern<Before>().match(site - before) &&
			       REL::make_pattern<After>().match(site + 5);
		}
	};

	inline constexpr Context<"48 8D 54 24 ?? 48 8B CF", "F3 0F 10 8C 24 ?? 00 00 00 0F 2F CE"> melee;
	inline constexpr Context<"48 8D 55 80 49 8B CC", "90 48 8D 4D 80 E8"> projectile;
	inline constexpr Context<"48 8D 55 C0 48 8B CE", "90 48 8D 4D C0 E8"> projectileOther;
	inline constexpr Context<"45 33 C9 4C 8B C7 48 8B CB", "8B 83 ?? 00 00 00 25 00 00 00 F0"> reflect;
	inline constexpr Context<"0F 28 DE 48 89 7C 24 20 48 8B CB 44 8D 42 16", "E8 ?? ?? ?? ?? 84 C0"> damage;
	inline constexpr Context<"48 89 5C 24 20 45 8B ?? BA 02 00 00 00 49 8B ??", "4C 8B"> hitDamage;
	// Якорь: перевод расчета воздуха в int, вызов, умножение и подготовка DoDamage.
	inline constexpr Context<"F3 0F 2C C8 E8 ?? ?? ?? ?? F3 0F 59 C6 45 33 C9 45 33 C0 0F 28 C8 ?? 8B ??", "C7 44 24 ?? FF FF FF FF C6 44 24 ?? 00"> drowning;
}
