#pragma once

#include <cstddef>
#include <cstdint>

namespace FloatingDamageBridge
{
	// Order is shared with the per-kind presentation settings.
	enum class Kind : std::uint8_t
	{
		kPhysical, kFire, kFrost, kShock, kMagic, kPoison, kAbsorb, kBleed, kReflect, kHeal, kDrowning, kTotal
	};
	inline constexpr std::size_t kKindCount = static_cast<std::size_t>(Kind::kTotal);
	constexpr bool IsGain(Kind kind) { return kind == Kind::kHeal || kind == Kind::kAbsorb; }

	struct Event
	{
		RE::ActorHandle target;
		RE::ActorHandle attacker;
		Kind kind{ Kind::kPhysical };
		float amount{ 0.0f };    // Positive damage, healing, or absorbed Magicka.
		bool critical{ false };
		bool hasPoint{ false };
		RE::NiPoint3 point{};
		bool dot{ false };
		bool blocked{ false };
		bool sneak{ false };
		bool weaponHit{ false };
		bool power{ false };
		std::uintptr_t source{ 0 };  // Identity only, never dereferenced by the renderer.
		bool targetDead{ false };    // Dead before this event; do not discard killing blows.
		bool deferWhilePaused{ false };  // Instant player potion healing; show once the HUD returns.
	};

	void Push(const Event& event);  // Any thread.
}
