#include <spdlog/sinks/basic_file_sink.h>

#include "Focus.h"
#include "Settings.h"

namespace
{
	void InitLogging()
	{
		auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		*path /= "TrueHUDFocus.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%H:%M:%S] [%l] %v");
	}

	// The player's per-frame update. This is the only hook in the plugin, and
	// all it does is hand the frame delta to the manager, which does real work
	// at 30 Hz and returns immediately the rest of the time.
	struct PlayerUpdateHook
	{
		static void thunk(RE::PlayerCharacter* a_player, float a_delta)
		{
			func(a_player, a_delta);
			Focus::Manager::GetSingleton()->Update(a_delta);
		}
		static inline REL::Relocation<decltype(thunk)> func;

		static void Install()
		{
			// 0xAD is a hand-counted index into the SE/AE PlayerCharacter
			// vtable. VR's vtable has a different layout, so the same index
			// would patch the WRONG function - a crash, not a degraded mode.
			// Refuse loudly rather than install something unsafe.
			if (REL::Module::IsVR()) {
				logs::warn("VR runtime detected - the update hook's vtable index is SE/AE only, "
				           "so TrueHUD Focus will not install. No bars will be filtered.");
				return;
			}
			REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
			func = vtbl.write_vfunc(0xAD, thunk);
			logs::info("player update hook installed");
		}
	};

	// Bound to the MCM script: closing our config menu re-reads the ini, so
	// changes apply immediately instead of on the next launch.
	void OnConfigClose(RE::TESQuest*)
	{
		Focus::Settings::ReadSettings();
	}

	bool RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm)
	{
		a_vm->RegisterFunction("OnConfigClose", "TrueHUDFocus_MCM", OnConfigClose);
		return true;
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			// MUST run before kDataLoaded: TrueHUD reads its settings there,
			// and it is registered ahead of us, so repairing its ini now is
			// what makes the fix apply on THIS launch.
			Focus::Settings::EnsureTrueHUDPrerequisite();
			break;

		case SKSE::MessagingInterface::kPostPostLoad:
			// Both APIs must be requested after every plugin has loaded.
			Focus::Manager::GetSingleton()->LoadAPIs();
			break;

		case SKSE::MessagingInterface::kDataLoaded:
			Focus::Settings::ReadSettings();
			PlayerUpdateHook::Install();
			break;

		case SKSE::MessagingInterface::kNewGame:
		case SKSE::MessagingInterface::kPostLoadGame:
			// Never carry a handle across a load.
			Focus::Manager::GetSingleton()->Reset();
			break;

		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	InitLogging();

	auto* plugin = SKSE::PluginDeclaration::GetSingleton();
	logs::info("{} v{} loading", plugin->GetName(), plugin->GetVersion());

	SKSE::Init(a_skse);

	if (auto papyrus = SKSE::GetPapyrusInterface(); !papyrus || !papyrus->Register(RegisterPapyrus)) {
		logs::error("failed to register papyrus functions");
	}

	auto messaging = SKSE::GetMessagingInterface();
	if (!messaging || !messaging->RegisterListener(OnMessage)) {
		logs::error("failed to register messaging listener");
		return false;
	}

	return true;
}
