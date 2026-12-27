#pragma once

#include <SimpleIni.h>

namespace Focus
{
	// Runtime settings, driven by the MCM. Defaults here match the values the
	// mod shipped with, so a missing or partial ini still behaves sanely.
	//
	// The MCM Helper convention (same as TrueHUD's): defaults live in
	// MCM/Config/<mod>/settings.ini and the user's choices in
	// MCM/Settings/<mod>.ini, read second so it wins.
	struct Settings
	{
		static inline bool bEnabled = true;
		static inline bool bCombatOnly = true;
		static inline bool bRequireLineOfSight = true;
		static inline bool bTDMLockAlwaysShows = true;

		// Cone half-angles in DEGREES as far as the user is concerned; the hot
		// path uses the tangents, recomputed whenever settings are read.
		static inline float fConeHorizontal = 2.f;
		static inline float fConeVertical = 5.f;
		// How much wider the cone is for an actor that already has a bar.
		// Non-zero matters at these tight angles: a 2-degree window is ~3.5%
		// of the half-width, and ordinary crosshair jitter would otherwise
		// strobe bars on and off between ticks.
		static inline float fConeHysteresis = 1.f;
		// Feet, converted to game units on read (~70 units per metre).
		static inline float fMaxRangeFeet = 75.f;
		static inline float fLosGrace = 0.1f;
		// 0 = unlimited. Otherwise only the N best-centred visible enemies
		// keep a bar.
		static inline int iMaxBars = 2;

		// --- derived, never edited directly ---
		// Angular tangents: now only the FALLBACK path, used when the scene
		// has no NiCamera to project through.
		static inline float tanH = 0.364f;
		static inline float tanV = 0.700f;
		static inline float keepTanH = 0.577f;
		static inline float keepTanV = 1.000f;
		// Screen half-extents as a FRACTION of the viewport, measured from the
		// crosshair at the centre. This is what the hot path actually uses.
		//
		// Converted from the user's degrees against a REFERENCE FOV rather
		// than the live one, deliberately: converting against the live FOV
		// would just reproduce the old angular cone. Pinning the reference
		// means the window matches today's feel at normal FOV and then stays
		// PUT ON SCREEN when a bow-draw zoom narrows the real FOV.
		// Defaults below correspond to the shipped 2 x 5 degree cone with 1
		// degree of stickiness: 3.5% of the half-width, 15.5% of the
		// half-height, widening to 5.2% / 18.6% for an actor already barred.
		static inline float screenH = 0.0349f;
		static inline float screenV = 0.1546f;
		static inline float keepScreenH = 0.0524f;
		static inline float keepScreenV = 0.1857f;
		static inline float maxDistanceSq = 1070.f * 1070.f;

		// Fixed internals. Deliberately NOT exposed: these are the numbers that
		// bound the cost, and a user who sets them badly would experience it as
		// a performance bug in someone else's mod.
		// Reference half-FOV tangents used to turn the user's degrees into
		// screen fractions: 90 horizontal on 16:9, so ~59 vertical.
		// tan(45) = 1.0, tan(29.5) = 0.566.
		static constexpr float kRefTanHalfH = 1.000f;
		static constexpr float kRefTanHalfV = 0.566f;

		static constexpr float kBodyFraction = 0.62f;
		static constexpr float kLosRefresh = 0.15f;
		static constexpr int kMaxLosPerTick = 3;
		static constexpr float kTickInterval = 0.033f;
		// The main loop walks only the HIGH process list. TDM can soft-target
		// an actor in the middle/low lists (distant, unaggroed) and TrueHUD
		// will give it a bar no high-list scan ever sees. Those lists are
		// bigger and almost never hold a bar, so sweep them more slowly.
		static constexpr float kFarSweepInterval = 0.25f;

		static void ReadSettings();

		// TrueHUD culls any hostile bar when its own "Display for Hostiles" is
		// Never, including bars added through its API -- so this mod cannot
		// work with that value. Called BEFORE TrueHUD reads its settings, so
		// the repair takes effect on this launch rather than the next one.
		static void EnsureTrueHUDPrerequisite();
		static inline long uInfoBarDisplayHostiles = -1;
		static inline long uInfoBarDisplayTeammates = -1;
		static inline long uInfoBarDisplayOthers = -1;
	private:
		static float ReadFloat(CSimpleIniA& a_ini, const char* a_section, const char* a_key, float a_default);
		static bool ReadBool(CSimpleIniA& a_ini, const char* a_section, const char* a_key, bool a_default);
	};
}
