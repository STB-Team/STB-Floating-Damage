#pragma once

#include "FloatingDamageBridge.h"
#include "PrismaWidgets/Api/FloatingDamageApi.h"

namespace FloatingDamageUI
{
	void Initialize();     // kDataLoaded: register the Scaleform menu.
	void Reset();          // Discard transient world/preview state before a load or new game.
	void OnGameLoaded();   // Open the menu after a successful load or new game.
	void OnLoadingScreenClosed();
	void Update(float delta);  // Main frame update, including menus.

	void SetSettings(const PrismaWidgets::Api::FloatingDamageSettings& settings);
	// One-shot sample: hand off to the gameplay thread, do not create a recurring HUD preview.
	struct SampleValue { float amount; const char* label; };
	constexpr SampleValue PreviewValue(FloatingDamageBridge::Kind kind) {
		return FloatingDamageBridge::IsGain(kind) ? SampleValue{42.f, "+42"} : SampleValue{87.f, "87"};
	}
	void Preview(FloatingDamageBridge::Kind kind, bool critical, bool blocked, bool sneak, bool power, bool player, bool headshot);
	std::uint32_t SuppliedTagColor();

	inline constexpr auto kIconDirectory = "Data/Textures/STB/FloatingDamage";
	std::vector<std::string> IconFiles();
}
