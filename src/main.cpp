#include "PCH.h"
#include "Events.h"
#include "FloatingDamageUI.h"
#include "Localization.h"
#include "Settings.h"

namespace
{
	bool active = false;
	bool loading = false;

	class HudEvents final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
	{
		RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* event,
			RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
		{
			if (active && !loading && event) {
				// При coc из главного меню SKSE не присылает kPostLoadGame.
				if (event->opening && event->menuName == RE::HUDMenu::MENU_NAME)
					FloatingDamageUI::OnGameLoaded();
				else if (!event->opening && event->menuName == RE::LoadingMenu::MENU_NAME)
					FloatingDamageUI::OnLoadingScreenClosed();
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	void Start()
	{
		auto* ui = RE::UI::GetSingleton();
		if (REX::W32::GetModuleHandleW(L"STB.dll") || ui->menuMap.contains(RE::BSFixedString("Floating Damage V2"))) {
			logger::warn("Another floating damage widget is installed; standalone plugin disabled");
			return;
		}
		SKSE::AllocTrampoline(4096);
		Events::Install();
		Localization::Load();
		FloatingDamageUI::Initialize();
		Settings::Initialize();
		static HudEvents hudEvents;
		ui->AddEventSink<RE::MenuOpenCloseEvent>(&hudEvents);
		active = true;
		logger::info("STB Floating Damage 1.1.45 initialized on {}", REL::Module::get().version().string());
	}

	void Message(SKSE::MessagingInterface::Message* message)
	{
		using M = SKSE::MessagingInterface;
		switch (message->type) {
		case M::kDataLoaded: Start(); break;
		case M::kPreLoadGame:
			loading = true;
			if (active) { Events::ClearHits(); FloatingDamageUI::Reset(); }
			break;
		case M::kNewGame:
			loading = false;
			if (active) {
				Events::ClearHits();
				FloatingDamageUI::Reset();
				FloatingDamageUI::OnGameLoaded();
			}
			break;
		case M::kPostLoadGame:
			loading = false;
			if (active && message->data) FloatingDamageUI::OnGameLoaded();
			break;
		}
	}
}

extern "C" __declspec(dllexport) constinit auto SKSEPlugin_Version = [] {
	SKSE::PluginVersionData version;
	version.PluginVersion(REL::Version{ 1, 1, 45, 0 });
	// NG exposes bit 1 of SKSE's versionIndependenceEx as the first padding bit.
	version.padding1 = 1;  // kVersionIndependentEx_AddressLibraryV5
	version.PluginName("STB Floating Damage");
	version.AuthorName("STB");
	version.UsesAddressLibrary(true);
	version.UsesStructsPost629(true);
	return version;
}();

extern "C" __declspec(dllexport) bool SKSEAPI SKSEPlugin_Query(const SKSE::QueryInterface* skse, SKSE::PluginInfo* info)
{
	info->infoVersion = SKSE::PluginInfo::kVersion;
	info->name = "STB Floating Damage";
	info->version = 1;
	return !skse->IsEditor() && skse->RuntimeVersion() >= SKSE::RUNTIME_SSE_1_5_97;
}

extern "C" __declspec(dllexport) bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* skse)
{
	if (skse->RuntimeVersion() < SKSE::RUNTIME_SSE_1_5_97 || REL::Module::IsVR()) return false;
	SKSE::Init(skse);
	if (auto dir = logger::log_directory()) {
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>((*dir / "STB_FloatingDamage.log").string(), true);
		auto log = std::make_shared<spdlog::logger>("FloatingDamage", std::move(sink));
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
	}
	auto* messages = SKSE::GetMessagingInterface();
	return messages && messages->RegisterListener(Message);
}
