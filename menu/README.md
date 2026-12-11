# enVI mod menu: source

Part of [realKarasu/enVI](https://github.com/realKarasu/enVI). This is the source of the enVI mod menu installed into the game/emulator folders by `enVI Launcher`:

| File in the mods folder | Built from |
|---|---|
| `mods\enVI.asi` + `mods\enVI\` + `mods\ViceHook.dll` (**default enVI Menu**: player, BuckMe bank & cash, 327 vehicles, wardrobe, teleports, world, weapons, chaos) | `envi-menu/` (rebranded fork of [ACDevkit/Kerosene `v0.10.2-alpha`](https://github.com/ACDevkit/Kerosene/releases/tag/v0.10.2-alpha) on the ViceHook SDK, with `enVI Midnight` default theme, `F4` hotkey, and native Sony DualSense + Touchpad open) |
| `mods\viper_trainer.dll` (legacy Rust F4 menu) | `viper/mods/examples/trainer` on the VIper framework (`viper/crates`) |
| `shvi\shvi_core.dll`, `shvi\plugins\trainer.asi` (legacy ScriptHook VI trainer) | `scripthook-vi` (ScriptHook VI with enVI's trainer changes) |

## Controls (`enVI.asi`)

- **Open / Close:** `F4` (keyboard), **DualSense Touchpad Click** (middle pad), or **`R1 + D-pad Left`** (`RB + D-pad Left` on Xbox). Configurable in `Menu Settings > Hotkeys > Pad Open Shortcut`.
- **Navigation:** D-pad Up/Down/Left/Right (with auto-repeat), **Cross / A** to select, **Circle / B** to go back, **L1/R1** or **PageUp/PageDown** to jump. Game controls are blocked while the menu is open.
- **Native DualSense:** Works directly over USB/Bluetooth via `winmm.dll` without needing DS4Windows.

## Building

- **enVI Menu (`enVI.asi`)** (C++17, MSVC x64 toolchain): open an x64 Native Tools Command Prompt in `menu/envi-menu` and run `build.bat` (outputs `build\enVI.asi`).
- **Legacy VIper DLL** (Rust, MSVC toolchain): `cd viper/mods/examples/trainer` then
  `cargo build --release --target x86_64-pc-windows-msvc`.
  - The link flags `/NOENTRY /NODEFAULTLIB /DYNAMICBASE` come from the workspace config.
  - If you set `CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS`, keep those three link args in it.
- **Legacy Scaleform menu** (`viper/crates/viper/menu`): `build-menu.bat`, with Haxe 4 on `PATH` or in `%HAXE%`.
  - The built `menu.gfx` / `menu.swf` are checked in, so the DLL builds without Haxe.
- **Legacy ScriptHook VI** (C++, CMake + MSVC): configure `scripthook-vi` into `build`, then build the `trainer` and core targets.

No game files are here. Game-derived data and build outputs stay out of the repository.

## Licenses

- enVI Menu (`envi-menu/`): MIT (`envi-menu/LICENSE`), based on [ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene) and ViceHook. Also includes these Kerosene pull requests: [#94](https://github.com/ACDevkit/Kerosene/pull/94) (Auto Drive) and [#93](https://github.com/ACDevkit/Kerosene/pull/93) (Body Presets) by akarakalp, [#90](https://github.com/ACDevkit/Kerosene/pull/90) (Bodyguards) by atatotata, [#85](https://github.com/ACDevkit/Kerosene/pull/85) (Clear Wanted Level) by Syarx, [#80](https://github.com/ACDevkit/Kerosene/pull/80) (French) by urattems.
- VIper: LGPL-2.1-or-later (`viper/LICENSE`).
- ScriptHook VI: see its upstream repository.
