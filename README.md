# WWE SmackDown! Here Comes the Pain - PS2 Recomp

An unofficial native PC (Windows x64) and Android (ARM64) port of the PlayStation 2 version of **WWE SmackDown! Here Comes the Pain**, with widescreen support, higher internal resolution scaling, customizable controls, and other enhancements.

This port was created using the [PS2 ELF Recomp](https://github.com/PotatoRecomp/PS2-ELFRecomp) SDK.

> [!IMPORTANT]
> This project is under active development. Gameplay, menus, FMVs, audio, and saves are functional, though minor graphical glitches, GS/SPU2 edge cases, and platform-specific bugs may still occur.

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired NTSC-U copy of the game (`.iso`, `.chd`, or `SLUS_207.87`) to install or build.

## Installation

### Windows
- Put your NTSC-U game `.iso`, `.chd`, or `SLUS_207.87` in the `assets` folder beside `HCTP.exe`.
- Run `HCTP.exe`. The first start compiles `HCTP.dll` locally for your PC; this only happens once.
- Recomp settings can be adjusted at any time through the Settings overlay, which is opened with <kbd>F10</kbd> by default, or in `settings.toml` beside the exe.

### Android
- Install the APK (`HCTP-Android.apk`) and grant **All Files Access** on first launch.
- Place your NTSC-U game `.iso` or `.chd` directly inside `/storage/emulated/0/HCTP/` (e.g. `/storage/emulated/0/HCTP/WWE SmackDown! Here Comes the Pain.chd`).
- Launch the app (`org.potatorecomp.hctp`). Open the settings menu via the top-center menu button (or use the in-game **OPTIONS -> RECOMP SETTINGS** menu) to configure graphics, controls, audio, game options, cheats, mods, shaders, and system/language settings.

## Features

### Display
- **Display Mode** - Switch between Fullscreen, Borderless, and Windowed on Windows.
- **Widescreen Support** - Automatic Hor+ widescreen for 16:9 and ultrawide displays with 2D UI edge anchoring, and 4:3 preservation for FMVs and `NOW LOADING` screens.
- **Resolution Scale** - Renders the game from `1x` to `6x` internal PS2 resolution (`0.5x` steps).
- **V-Sync, Frame Skip & Frame Rate Cap** - Toggle V-Sync (default `Off` on Android), `Off`/`Auto` frame skip, and configurable FPS cap.
- **Debug Overlay** - `Off`, `Minimal` (FPS/VPS/Speed bar), or `Full` (frametime graph, VRAM, primitives, EE/GS/VU/GPU breakdown, and device info).

### Graphics
- **Multiple Backends** - Native Direct3D 12, Direct3D 11, and Vulkan hardware GS renderers (Vulkan on Android) with seamless live renderer switching and software renderer fallback.
- **Anti-Aliasing** - `Off`, `FXAA`, `SMAA`, `MSAA 2x`, `MSAA 4x`, `MSAA 2x + FXAA`, and `MSAA 4x + SMAA`.
- **Scaling Filter (AMD FidelityFX)** - `Nearest`, `Bilinear`, `CAS` (Contrast Adaptive Sharpening), and `FSR 1` (EASU + RCAS).
- **Modular Shader Packs (`shaders/`)** - Install and toggle external `.zip` shader packs from the **Shaders** tab (supports multi-pass `.spv` Vulkan and `.hlsl` D3D11/D3D12 fragment shaders with HDR `rgba16f` intermediate targets and PS2 3D depth buffer access, plus optional `[postfx]` and LUT presets). See [docs/SHADERS.md](docs/SHADERS.md).
- **Custom Vulkan Drivers (Android)** - Install and switch custom AdrenoTools Vulkan driver `.zip` packages on Qualcomm Adreno devices.

### Game Options
- **Camera FOV** - Adjustable match camera field of view (`75%`–`140%`).
- **Crowd (`ON / OFF`)** - Live toggle for 3D audience and crowd signboards across entrances and gameplay.
- **Camera Flash (`ON / OFF`)** - Toggle arena camera flash bursts during entrances and matches.
- **Cheats** - Live toggles for Infinite Finishers, God Mode, Weak Opponents, Auto Reversal, No Count-Out, Unlock Everything, and Max Season Money & EXP.
- **In-Game Recomp Settings** - Integrated directly inside HCTP's native `OPTIONS` menu on both Windows and Android.

### Audio and Video
- **Native Audio Mixing** - 48 kHz stereo mixer via XAudio2 (Windows) and SDL3 (Android) with software SPU2 ADPCM sound effects and CRI ADX music and commentary.
- **MPEG FMV Playback** - Full Sofdec MPEG-1/2 movie playback via runtime-loaded LGPL FFmpeg (Windows) and Ittiam `libmpeg2` (Android).

### Textures and Modding
- **Unified `.zip` Mod Packs** - Install, toggle, prioritize, and manage `.zip` packs in `textures/packs/` from the **Mods** tab (supports HD `.png` textures, native PS2 `.pach`/`.pac` wrestler swaps, rigged/attached `.glb`/`.gltf`/`.vrm` 3D models with in-game Target Wrestler selection, and `mods/` disc overrides). See [docs/MODS.md](docs/MODS.md).
- **Loose Texture Replacement & Dumping** - Replaces textures from `textures/replacement/`, supports configurable `Max Texture Size`, and captures on-screen textures with automatic HCTP labels via **SNAPSHOT** to `textures/dumps/`.
- **Loose-File Mods** - Place replacement game files in `mods/` beside `HCTP.exe` (or `/storage/emulated/0/HCTP/mods/` on Android) to override files inside the `.iso` / `.chd`.

### Input
- **Controller & Multitap** - SDL3 support for Xbox, PlayStation, and Switch controllers with rumble and up to 8 local players.
- **Keyboard** - Rebindable keyboard controls configured through the Settings overlay (<kbd>F10</kbd>).
- **Android Touch Controls** - Customizable on-screen touch controls with adjustable opacity and floating stick support.

### General
- **Persistent Saves** - Memory card saves automatically to `memcards/mc0/`.
- **Language (Android)** - English and Indonesian UI localization (`Auto`, `English`, `Indonesia`) selectable from the **System** tab.
- **Update Notice (Android)** - Optional non-blocking check against `update.json` when online.
- **Pause On Focus Loss** - Pauses the game and audio when the window loses focus.
- **Boot Splash** - Place a `splash.png` (or `.bmp`) beside `HCTP.exe` to display a custom splash screen at launch.
- **Diagnostics** - Press <kbd>F3</kbd> on Windows to write a diagnostic snapshot to `logs/hctp.log`.

## System Requirements

### Windows (Minimum)
- **OS**: Windows 10 64-bit
- **CPU**: 64-bit x86-64 processor with SSE2 support
- **GPU**: Direct3D 12, Direct3D 11, or Vulkan 1.1 capable GPU
- **Memory**: 4 GB RAM
- **Storage**: 5 GB for the game disc image, compiled code, and saves

### Android (Minimum)
- **OS**: Android 10+ (ARM64 `arm64-v8a`)
- **GPU**: Vulkan 1.1 capable GPU
- **Storage**: 5 GB free space for the game disc image and saves

## Building

### Windows
1. Place the `PS2-ELFRecomp` SDK beside this repository (`../PS2-ELFRecomp`) or inside it as `sdk/`.
2. Put your NTSC-U game `.iso`, `.chd`, or `SLUS_207.87` in the `assets/` folder.
3. Install Visual Studio 2022+ with **Desktop development with C++**, **C++ Clang tools for Windows**, and **C++ CMake tools for Windows** (plus Ninja).
4. Run `build.bat`. To package a clean release archive without game code, run `release.bat`.

### Android
1. Ensure the recompiled C++ sources are generated (`generated/game/`) and the Android SDK/NDK is configured.
2. From `android/`, run:
   ```bat
   gradlew.bat assembleRelease
   ```
3. The APK is output to `android/app/build/outputs/apk/release/app-release.apk`.
