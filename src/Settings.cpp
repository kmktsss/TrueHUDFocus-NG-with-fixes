#include "Settings.h"

#include <cmath>
#include <filesystem>
#include <numbers>

namespace Focus
{
	static inline long uInfoBarDisplayHostiles = -1;
	static inline long uInfoBarDisplayTeammates = -1;
	static inline long uInfoBarDisplayOthers = -1;

	namespace
	{
		constexpr auto kDefaultsPath = "Data/MCM/Config/TrueHUDFocus/settings.ini";
		constexpr auto kUserPath = "Data/MCM/Settings/TrueHUDFocus.ini";

		constexpr auto kTrueHUDDefaults = "Data/MCM/Config/TrueHUD/settings.ini";
		constexpr auto kTrueHUDUser = "Data/MCM/Settings/TrueHUD.ini";

		constexpr auto kSection = "Main";
		constexpr float kUnitsPerFoot = 21.34f;  // ~70 units/metre

		float Tan(float a_degrees)
		{
			constexpr float toRad = static_cast<float>(std::numbers::pi) / 180.f;
			// Keep well clear of tan(90), which would blow up the divide.
			const float clamped = a_degrees < 1.f ? 1.f : (a_degrees > 85.f ? 85.f : a_degrees);
			return std::tanf(clamped * toRad);
		}
	}

	float Settings::ReadFloat(CSimpleIniA& a_ini, const char* a_section, const char* a_key, float a_default)
	{
		return static_cast<float>(a_ini.GetDoubleValue(a_section, a_key, a_default));
	}

	bool Settings::ReadBool(CSimpleIniA& a_ini, const char* a_section, const char* a_key, bool a_default)
	{
		return a_ini.GetBoolValue(a_section, a_key, a_default);
	}

	void Settings::ReadSettings()
	{
		const auto load = [](const char* a_path) {
			CSimpleIniA ini;
			ini.SetUnicode();
			if (!std::filesystem::exists(a_path)) {
				return;
			}
			if (ini.LoadFile(a_path) < 0) {
				logs::warn("could not parse {}", a_path);
				return;
			}
			bEnabled = ReadBool(ini, kSection, "bEnabled", bEnabled);
			bCombatOnly = ReadBool(ini, kSection, "bCombatOnly", bCombatOnly);
			bRequireLineOfSight = ReadBool(ini, kSection, "bRequireLineOfSight", bRequireLineOfSight);
			bTDMLockAlwaysShows = ReadBool(ini, kSection, "bTDMLockAlwaysShows", bTDMLockAlwaysShows);
			fConeHorizontal = ReadFloat(ini, kSection, "fConeHorizontal", fConeHorizontal);
			fConeVertical = ReadFloat(ini, kSection, "fConeVertical", fConeVertical);
			fConeHysteresis = ReadFloat(ini, kSection, "fConeHysteresis", fConeHysteresis);
			fMaxRangeFeet = ReadFloat(ini, kSection, "fMaxRangeFeet", fMaxRangeFeet);
			fLosGrace = ReadFloat(ini, kSection, "fLosGrace", fLosGrace);
			iMaxBars = static_cast<int>(ini.GetLongValue(kSection, "iMaxBars", iMaxBars));
		};

		load(kDefaultsPath);  // shipped defaults
		load(kUserPath);      // the user's choices win

		// Derive the hot-path values once, here, rather than per actor per tick.
		tanH = Tan(fConeHorizontal);
		tanV = Tan(fConeVertical);
		keepTanH = Tan(fConeHorizontal + fConeHysteresis);
		keepTanV = Tan(fConeVertical + fConeHysteresis);

		// Screen half-extents, as a fraction of the viewport from its centre.
		//
		// The user's slider stays in DEGREES -- their existing tuning keeps
		// meaning what it meant. Those degrees are converted against a fixed
		// REFERENCE FOV, not the live one: converting against the live FOV
		// would reproduce the old angular cone exactly and gain nothing. With
		// the reference pinned, the window matches the previous behaviour at
		// normal FOV and then holds its place ON SCREEN when a bow-draw zoom
		// narrows the real FOV.
		//
		// kRefTanHalfH/V are the tangents of the half-FOV at the reference
		// (90 horizontal on 16:9 -> ~59 vertical), so a 20-degree half-angle
		// lands at tan(20)/tan(45) = 0.36 of the half-width.
		auto toScreen = [](float a_deg, float a_refTan) {
			const float f = Tan(a_deg) / a_refTan;
			return f < 0.01f ? 0.01f : (f > 1.f ? 1.f : f);  // clamp to screen
		};
		screenH = toScreen(fConeHorizontal, kRefTanHalfH);
		screenV = toScreen(fConeVertical, kRefTanHalfV);
		keepScreenH = toScreen(fConeHorizontal + fConeHysteresis, kRefTanHalfH);
		keepScreenV = toScreen(fConeVertical + fConeHysteresis, kRefTanHalfV);

		const float range = fMaxRangeFeet * kUnitsPerFoot;
		maxDistanceSq = range * range;

		logs::info("settings: enabled={} cone={}x{}deg (+{} keep) -> screen {:.2f}x{:.2f} "
				   "range={}ft los={} grace={}s maxBars={}",
			bEnabled, fConeHorizontal, fConeVertical, fConeHysteresis,
			screenH, screenV, fMaxRangeFeet, bRequireLineOfSight, fLosGrace, iMaxBars);
	}



	void Settings::EnsureTrueHUDPrerequisite()
	{
		constexpr auto kTrueHUDSection = "ActorInfoBars";
		constexpr auto kKey_uInfoBarDisplayHostiles = "uInfoBarDisplayHostiles"; //1
		constexpr auto kKey_uInfoBarDisplayTeammates = "uInfoBarDisplayTeammates";//2
		constexpr auto kKey_uInfoBarDisplayOthers = "uInfoBarDisplayOthers";//3

		// uInfoBarDisplayHostiles value = defaults, overlaid by the user file.
		for (auto path : { kTrueHUDDefaults, kTrueHUDUser }) {
			if (!std::filesystem::exists(path)) {
				continue;
			}
			CSimpleIniA ini;
			ini.SetUnicode();
			if (ini.LoadFile(path) < 0) {
				continue;
			}
			const long value1 = ini.GetLongValue(kTrueHUDSection, kKey_uInfoBarDisplayHostiles, -1);
			if (value1 >= 0) {
				uInfoBarDisplayHostiles = value1;
			}

			const long value2 = ini.GetLongValue(kTrueHUDSection, kKey_uInfoBarDisplayTeammates, -1);
			if (value2 >= 0) {
				uInfoBarDisplayTeammates = value2;
			}

			const long value3 = ini.GetLongValue(kTrueHUDSection, kKey_uInfoBarDisplayOthers, -1);
			if (value3 >= 0) {
				uInfoBarDisplayOthers = value3;
			}
			logs::info("TrueHUD: hostiles={} teammates={} others={}",
	uInfoBarDisplayHostiles, uInfoBarDisplayTeammates, uInfoBarDisplayOthers);
		}

		// Anything permissive is fine -- "On hit" and "On combat start" behave
		// identically for us, because we subtract rather than add. Only Never
		// is fatal, because it makes TrueHUD cull every hostile bar.
		if (uInfoBarDisplayHostiles != 0) {
			logs::info("TrueHUD prerequisite OK (uInfoBarDisplayHostiles = {})", uInfoBarDisplayHostiles);
			return;
		}

		CSimpleIniA user;
		user.SetUnicode();
		if (std::filesystem::exists(kTrueHUDUser)) {
			user.LoadFile(kTrueHUDUser);
		} else {
			std::error_code ec;
			std::filesystem::create_directories("Data/MCM/Settings", ec);
		}
		user.SetLongValue(kTrueHUDSection, kKey_uInfoBarDisplayHostiles, 2);  // On combat start
		if (user.SaveFile(kTrueHUDUser) < 0) {
			logs::error("TrueHUD's 'Display for Hostiles' is Never, and writing {} failed. "
			            "Set it to 'On combat start' manually or no bars will show.", kTrueHUDUser);
			return;
		}
		logs::warn("TrueHUD's 'Display for Hostiles' was Never, which culls every bar we add. "
		           "Set it to 'On combat start' in {} -- this takes effect now, not on the next launch.",
			kTrueHUDUser);
	}
}
