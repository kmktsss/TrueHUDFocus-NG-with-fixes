#pragma once

#include "Settings.h"

#include "TrueHUDAPI.h"
#include "TrueDirectionalMovementAPI.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

// TrueHUD Focus
//
// TrueHUD draws a floating info bar over every hostile that meets its display
// criteria, anywhere, through walls. This narrows it to the enemies you are
// actually looking at: inside a cone around the crosshair, within range, only
// while you can see them, and optionally capped to the N best.
//
// OWNERSHIP: TrueHUD creates the bars, we take away the ones we do not want.
// It has to be that way round -- InfoBarBase re-evaluates every bar every
// frame and keeps a hostile's bar only while TrueHUD's own display criteria
// allows it, so a bar added against that criteria is culled the same frame.
// The one unconditional exception is TrueHUD's target/soft target, and TDM
// owns target control. Hence: leave "Display for Hostiles" permissive
// (repaired automatically at kPostLoad if set to Never), and subtract.
//
// Hard-won rules encoded below, each found the expensive way:
//  - WidgetRemovalMode::Normal starts a fade (kPendingRemoval), and TrueHUD
//    REVIVES a pending removal for its target/soft target -- i.e. exactly the
//    bar under your crosshair. Any removal that must stick ends in Immediate.
//  - "On combat start" bars EVERY combatant at once, so removal decisions ask
//    TrueHUD (HasInfoBar), never our own bookkeeping.
//  - TDM soft-targets whatever is under the crosshair while your weapon is
//    drawn, including actors in the middle/low process lists that the main
//    high-list loop never visits. Those lists get a slow foreign-bar sweep.
//  - Out of combat (with bCombatOnly) we are HANDS OFF entirely; TrueHUD's
//    stock behaviour applies. Every out-of-combat edge case disappears.
//
// COST: LOS raycasts are cached per actor (150 ms) and capped per tick.
// The cone is two divides per actor, no trig, no allocation in steady state.
// Widget churn is bounded by hysteresis and the fade/grace timers.

namespace Focus
{
	class Manager
	{
	public:
		static Manager* GetSingleton()
		{
			static Manager singleton;
			return &singleton;
		}

		void LoadAPIs()
		{
			_trueHUD = static_cast<TRUEHUD_API::IVTrueHUD3*>(
				TRUEHUD_API::RequestPluginAPI(TRUEHUD_API::InterfaceVersion::V3));
			if (_trueHUD) {
				logs::info("TrueHUD API V3 acquired");
			} else {
				logs::error("TrueHUD API unavailable - the plugin will do nothing");
			}

			_tdm = static_cast<TDM_API::IVTDM1*>(
				TDM_API::RequestPluginAPI(TDM_API::InterfaceVersion::V1));
			logs::info("TDM API {}", _tdm ? "acquired (lock-on respected)" : "absent (crosshair only)");
		}

		void Update(float a_delta)
		{
			if (!_trueHUD) {
				return;
			}

			_accumulated += a_delta;
			if (_accumulated < Settings::kTickInterval) {
				return;
			}
			const float elapsed = _accumulated;
			_accumulated = 0.f;

			auto player = RE::PlayerCharacter::GetSingleton();
			if (!Settings::bEnabled || !player || !player->Is3DLoaded()) {
				Reset();
				return;
			}

			// Out of combat we are HANDS OFF: drop our bookkeeping and let
			// TrueHUD behave exactly as it does without this mod.
			if (Settings::bCombatOnly && !player->IsInCombat()) {
				if (!_tracks.empty()) {
					_tracks.clear();
				}
				return;
			}

			auto camera = RE::PlayerCamera::GetSingleton();
			auto processLists = RE::ProcessLists::GetSingleton();
			if (!camera || !camera->cameraRoot || !processLists) {
				return;
			}

			const auto& rot = camera->cameraRoot->world.rotate;
			const RE::NiPoint3 eye = camera->cameraRoot->world.translate;
			// Skyrim's axes: column 0 right, column 1 forward, column 2 up.
			const RE::NiPoint3 right{ rot.entry[0][0], rot.entry[1][0], rot.entry[2][0] };
			const RE::NiPoint3 forward{ rot.entry[0][1], rot.entry[1][1], rot.entry[2][1] };
			const RE::NiPoint3 up{ rot.entry[0][2], rot.entry[1][2], rot.entry[2][2] };

			// Resolved once per tick, not per actor.
			RE::NiCamera* niCamera = FindNiCamera(camera);

			RE::ActorHandle locked{};
			if (Settings::bTDMLockAlwaysShows && _tdm && _tdm->GetTargetLockState()) {
				locked = _tdm->GetCurrentTarget();
			}

			_losBudget = Settings::kMaxLosPerTick;
			for (auto& entry : _tracks) {
				entry.second.seen = false;
			}
			_candidates.clear();

			// ---- pass 1: classify every relevant high-process actor --------
			for (auto& handle : processLists->highActorHandles) {
				if (!handle) {
					continue;
				}
				auto actor = handle.get().get();
				if (!actor || actor == player) {
					continue;
				}
				const bool eligible = IsEligible(player, handle);
				// Ask TrueHUD, not our books: it and TDM create bars we never
				// asked for, and an actor can stop being "eligible" while
				// still wearing one.
				if (!eligible && (IsFriendly(actor) || !_trueHUD->HasInfoBar(handle, true))) {
					continue;
				}

				auto& track = _tracks[handle.native_handle()];
				track.handle = handle;
				track.seen = true;

				float score = 2.f;  // sentinel: outside the cone
				if (eligible) {
					if (handle == locked) {
						score = -1.f;  // lock-on outranks everything
					} else {
						score = ConeScore(actor, niCamera, eye, right, forward, up, track.hasBar);
					}
				}

				if (score > 1.f) {
					WantBar(track, false, elapsed);
					continue;
				}

				RefreshLineOfSight(player, handle, track, elapsed);

				if (track.visible) {
					track.losLost = 0.f;
					_candidates.push_back({ &track, score });
				} else {
					track.losLost += elapsed;
					if (track.losLost >= Settings::fLosGrace) {
						WantBar(track, false, elapsed);
					}
					// inside grace: leave the bar as it is
				}
			}

			// ---- pass 2: rank and cap ------------------------------------
			const size_t cap = Settings::iMaxBars > 0
			                       ? static_cast<size_t>(Settings::iMaxBars)
			                       : _candidates.size();
			if (_candidates.size() > cap) {
				std::partial_sort(_candidates.begin(), _candidates.begin() + cap, _candidates.end(),
					[](const Candidate& a, const Candidate& b) { return a.score < b.score; });
			}
			for (size_t i = 0; i < _candidates.size(); ++i) {
				WantBar(*_candidates[i].track, i < cap, elapsed);
			}

			// ---- pass 3: the far lists -----------------------------------
			// TDM can soft-target an actor in the middle/low process lists
			// (distant, unaggroed); TrueHUD bars it, and the loop above never
			// sees it. Rare, so swept at a slower cadence.
			_farSweepTimer += elapsed;
			if (_farSweepTimer >= Settings::kFarSweepInterval) {
				_farSweepTimer = 0.f;
				const auto sweep = [&](RE::BSTArray<RE::ActorHandle>& a_list) {
					for (auto& handle : a_list) {
						auto actor = handle.get().get();
						if (!actor || actor == player || IsFriendly(actor)) {
							continue;
						}
						if (_trueHUD->HasInfoBar(handle, true)) {
							_trueHUD->RemoveActorInfoBar(handle, TRUEHUD_API::WidgetRemovalMode::Immediate);
						}
					}
				};
				sweep(processLists->middleHighActorHandles);
				sweep(processLists->middleLowActorHandles);
				sweep(processLists->lowActorHandles);
			}

			// ---- pass 4: forget the departed ------------------------------
			for (auto it = _tracks.begin(); it != _tracks.end();) {
				if (!it->second.seen) {
					if (it->second.hasBar && it->second.handle) {
						_trueHUD->RemoveActorInfoBar(it->second.handle, TRUEHUD_API::WidgetRemovalMode::Immediate);
					}
					it = _tracks.erase(it);
				} else {
					++it;
				}
			}
		}

		void Reset()
		{
			if (_trueHUD) {
				for (auto& entry : _tracks) {
					if (entry.second.hasBar && entry.second.handle) {
						_trueHUD->RemoveActorInfoBar(entry.second.handle, TRUEHUD_API::WidgetRemovalMode::Immediate);
					}
				}
			}
			_tracks.clear();
			_accumulated = 0.f;
			_farSweepTimer = 0.f;
		}

	private:
		struct Track
		{
			RE::ActorHandle handle{};
			float losLost{ 0.f };    // seconds since sight was lost
			float losAge{ 999.f };   // seconds since the raycast
			bool visible{ false };   // cached raycast result
			bool hasBar{ false };    // we believe a bar is (or should be) up
			bool seen{ false };      // present in the list this tick
		};

		struct Candidate
		{
			Track* track;
			float score;
		};

		Manager() = default;

		static bool IsFriendly(RE::Actor* a_actor)
		{
			// Teammates and summons are governed by TrueHUD's own settings;
			// stripping their bars would silently override the user's choice.
			return a_actor->IsPlayerTeammate() || a_actor->IsCommandedActor();
		}

		static bool IsEligible(RE::PlayerCharacter* a_player, RE::ActorHandle a_handle)
		{
			auto actor = a_handle.get().get();
			if (!actor || actor == a_player || actor->IsDead() || !actor->Is3DLoaded()) {
				return false;
			}
			// Check if the TrueHud shows the bar at all for Teammates
			if(Settings::uInfoBarDisplayTeammates == 0 && IsFriendly(actor)){
				return false;
			}
			// Check if the TrueHud shows the bar at all for Others
			if(Settings::uInfoBarDisplayOthers == 0 && (!IsFriendly(actor) && !actor->IsHostileToActor(a_player)) ){
				return false;
			}

			// IsHostileToActor is an AGGRO test, not "is this an enemy" --
			// paired with combat state rather than trusted alone.
			return actor->IsHostileToActor(a_player) || actor->IsInCombat();
		}

		// The scene's NiCamera, or nullptr. Resolved ONCE per tick by the
		// caller -- walking the camera root's children per actor is waste.
		static RE::NiCamera* FindNiCamera(RE::PlayerCamera* a_camera)
		{
			if (!a_camera || !a_camera->cameraRoot) {
				return nullptr;
			}
			for (const auto& child : a_camera->cameraRoot->GetChildren()) {
				if (!child) {
					continue;
				}
				if (auto cam = netimmerse_cast<RE::NiCamera*>(child.get())) {
					return cam;
				}
			}
			return nullptr;
		}

		// <= 1.0 inside the ellipse (0 = dead centre), > 1.0 outside.
		//
		// SCREEN space, not view space. The old test was a fixed ANGULAR cone
		// (x / (z * tan)), which only matches what the player sees at ONE FOV.
		// Narrow the FOV -- bow-draw zoom, an FOV mod, a different aspect
		// ratio -- and that same angular cone covers a visibly larger slice of
		// the screen, so bars light up on enemies nowhere near the crosshair.
		// Projecting through the real camera makes the aim window mean exactly
		// what it looks like, at any FOV or aspect.
		//
		// a_cam may be null (the camera root has no NiCamera during some
		// transitions), so the original angular test is kept as a fallback --
		// degrade, never drop every bar.
		static float ConeScore(RE::Actor* a_actor, RE::NiCamera* a_cam, const RE::NiPoint3& a_eye,
			const RE::NiPoint3& a_right, const RE::NiPoint3& a_forward, const RE::NiPoint3& a_up,
			bool a_keeping)
		{
			RE::NiPoint3 aimPoint = a_actor->GetPosition();
			float height = a_actor->GetHeight();
			if (height <= 0.f) {
				height = 120.f;
			}
			aimPoint.z += height * Settings::kBodyFraction;

			const RE::NiPoint3 toActor = aimPoint - a_eye;
			const float distSq = toActor.SqrLength();
			if (distSq > Settings::maxDistanceSq || distSq < 1.f) {
				return 2.f;
			}

			const float z = a_forward.Dot(toActor);
			if (z <= 0.f) {
				return 2.f;  // behind the camera
			}

			if (a_cam) {
				float sx = 0.f, sy = 0.f, sz = 0.f;
				if (a_cam->WorldPtToScreenPt3(aimPoint, sx, sy, sz, 1e-5f)) {
					// sx/sy are normalised viewport coords; the crosshair is
					// the centre. Half-extents are a FRACTION OF THE SCREEN.
					const float hx = a_keeping ? Settings::keepScreenH : Settings::screenH;
					const float hy = a_keeping ? Settings::keepScreenV : Settings::screenV;
					const float nx = (sx - 0.5f) / hx;
					const float ny = (sy - 0.5f) / hy;
					return nx * nx + ny * ny;
				}
				return 2.f;  // did not project
			}

			// ---- fallback: the original angular cone ---------------------
			const float x = a_right.Dot(toActor);
			const float y = a_up.Dot(toActor);

			const float tanH = a_keeping ? Settings::keepTanH : Settings::tanH;
			const float tanV = a_keeping ? Settings::keepTanV : Settings::tanV;

			const float nx = x / (z * tanH);
			const float ny = y / (z * tanV);
			return nx * nx + ny * ny;
		}

		void RefreshLineOfSight(RE::PlayerCharacter* a_player, RE::ActorHandle a_handle, Track& a_track, float a_elapsed)
		{
			a_track.losAge += a_elapsed;
			if (a_track.losAge < Settings::kLosRefresh || _losBudget <= 0) {
				return;
			}
			auto actor = a_handle.get().get();
			if (!actor) {
				return;
			}
			bool unused = false;
			a_track.visible = (!Settings::bRequireLineOfSight || a_player->HasLineOfSight(actor, unused)) && actor->IsInCombat();
			a_track.losAge = 0.f;
			--_losBudget;
		}

		void WantBar(Track& a_track, bool a_wanted, float a_elapsed)
		{
			if (a_wanted) {
				if (!_trueHUD->HasInfoBar(a_track.handle, true)) {
					_trueHUD->AddActorInfoBar(a_track.handle);
				}
				a_track.hasBar = true;
				return;
			}

			// Removal is ALWAYS Immediate: Normal-mode fades get revived by
			// TrueHUD for its (soft) target, and a bar that should not be
			// visible should simply not be visible.
			if (a_track.hasBar || _trueHUD->HasInfoBar(a_track.handle, true)) {
				_trueHUD->RemoveActorInfoBar(a_track.handle, TRUEHUD_API::WidgetRemovalMode::Immediate);
				a_track.hasBar = false;
				a_track.losLost = 0.f;
			}
		}

		TRUEHUD_API::IVTrueHUD3* _trueHUD{ nullptr };
		TDM_API::IVTDM1* _tdm{ nullptr };

		std::unordered_map<std::uint32_t, Track> _tracks;
		std::vector<Candidate> _candidates;
		float _accumulated{ 0.f };
		float _farSweepTimer{ 0.f };
		int _losBudget{ 0 };
	};
}
