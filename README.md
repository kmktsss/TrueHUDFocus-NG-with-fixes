# TrueHUD Focus

An SKSE plugin that narrows [TrueHUD](https://www.nexusmods.com/skyrimspecialedition/mods/62775)'s
floating enemy info bars to the enemies you are actually looking at.

TrueHUD draws a bar over every hostile that meets its display criteria — anywhere in the
loaded area, through walls. This restricts them to enemies inside a window around your
crosshair, within range, and in line of sight, optionally capped to the few best-centred.
Everything is configurable in an MCM.

Skyrim SE/AE only. See [VR](#vr) below.

## Requirements

- [TrueHUD](https://www.nexusmods.com/skyrimspecialedition/mods/62775) — which itself
  requires SKSE, Address Library, MCM Helper and SkyUI
- [MCM Helper](https://www.nexusmods.com/skyrimspecialedition/mods/53000) — for this mod's
  own settings menu
- [True Directional Movement](https://www.nexusmods.com/skyrimspecialedition/mods/51614)
  — **optional**, enables the "lock-on target always shows" behaviour

## How it works

**The mod is subtractive: TrueHUD creates the bars, this removes the ones you do not want.**

That direction is forced, not preferred. TrueHUD's `InfoBarBase` re-evaluates every bar every
frame and keeps a hostile's bar only while TrueHUD's own display criteria allows it, so a bar
added *against* that criteria is culled the same frame it is added. The single unconditional
exception is TrueHUD's target/soft target, and True Directional Movement owns target control.

Two consequences worth knowing:

- TrueHUD's **"Display for Hostiles" must not be `Never`**, or it culls every bar including
  ones added through its API. If it is set to `Never`, this plugin rewrites it to
  `On combat start` in `Data/MCM/Settings/TrueHUD.ini` at `kPostLoad` — before TrueHUD reads
  its settings, so the repair applies on that same launch rather than the next one. This is
  the one setting belonging to another mod that this plugin will change, it only ever happens
  when the value is `Never`, and it is logged when it does.
- Bar removals are always `WidgetRemovalMode::Immediate`. `Normal` starts a fade, and TrueHUD
  *revives* a fading bar for its target/soft target — which is exactly the enemy under your
  crosshair.

### The aim window

Candidates are projected through the scene's `NiCamera` with `WorldPtToScreenPt3` and accepted
by normalised distance from screen centre — a screen-space test, not an angular cone.

An angular cone only matches what the player sees at one FOV: narrow the FOV with a bow-draw
zoom or an FOV mod and the same cone covers a visibly larger slice of the screen, lighting up
enemies nowhere near the crosshair. The MCM sliders stay in degrees so existing tuning keeps
its meaning, but they are converted against a fixed *reference* FOV, so the window holds its
place on screen at any actual FOV. When no `NiCamera` can be resolved (it happens during some
camera transitions) the original angular test is used as a fallback rather than dropping
every bar.

### Cost

Work runs at 30 Hz off the player's update, and returns immediately in between. Line-of-sight
raycasts are cached per actor for 150 ms and capped at 3 per tick. The window test is two
divides per actor — no trig, no allocation in steady state. Out of combat, with the default
"only during combat", the plugin is entirely hands-off and TrueHUD behaves exactly as it does
without it.

## Settings

All in the MCM. Enable, combat-only, aim window width/height/stickiness, maximum range,
maximum simultaneous bars, require line of sight, line-of-sight grace period, and whether a
True Directional Movement lock-on target always keeps its bar.

Defaults ship in `MCM/Config/TrueHUDFocus/settings.ini`; your choices are written to
`MCM/Settings/TrueHUDFocus.ini` and are read second so they win. Closing the MCM re-reads
them, so changes apply immediately.

## VR

Not supported. The plugin's only hook is a hardcoded `PlayerCharacter` vtable index that is
correct for SE/AE and wrong for VR, where it would patch an unrelated function. On a VR
runtime the plugin logs a warning and installs nothing rather than risk a crash.

## Building

CommonLibSSE-NG is **not** vendored in this repository. Clone it into `lib/`:

```
git clone -b ng https://github.com/alandtse/CommonLibVR.git lib/commonlibsse-ng
```

Then configure and build with vcpkg providing the dependencies:

```
cmake -B build -S . -DVCPKG_TARGET_TRIPLET=x64-windows-static-md ^
      -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

The result is `build/Release/TrueHUDFocus.dll` → `SKSE/Plugins/`.

## Credits

- **Ersh** — TrueHUD and True Directional Movement, and their public API headers, which are
  bundled here under the "copy this file into your own project if you wish to use this API"
  grant in their own headers.
- **CharmedBaryon / alandtse and contributors** — CommonLibSSE-NG.

## License

MIT — see [LICENSE](LICENSE). The bundled `TrueHUDAPI.h` and `TrueDirectionalMovementAPI.h`
are Ersh's and carry their own terms.
