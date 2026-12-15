# WWE SmackDown! Here Comes the Pain - PS2 Recomp

An unofficial native PC (Windows x64) and Android (ARM64) port of the PlayStation 2 version of **WWE SmackDown! Here Comes the Pain**, with widescreen support, higher internal resolution scaling, customizable controls, and other enhancements.

This port was created using the [PS2 ELF Recomp](https://github.com/PotatoRecomp/PS2-ELFRecomp) SDK.

> [!WARNING]
> **Work in Progress (WIP)**: This project is still under active development. Gameplay, menus, FMVs, audio, and saves are functional, but graphical glitches, missing GS/SPU2 edge cases, and platform-specific bugs may still occur.

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired NTSC-U copy of the game (`.iso` or `SLUS_207.87`) to install or build.

## Installation

### Windows
- Put your NTSC-U game `.iso` (or `SLUS_207.87`) in the `assets` folder beside `HCTP.exe`.
- Run `HCTP.exe`. The first start compiles `HCTP.dll` locally for your PC; this only happens once.
- Recomp settings can be adjusted at any time through the Settings overlay, which is opened with <kbd>F10</kbd> by default, or in `settings.toml` beside the exe.

### Android
- Install the built APK (`app-release.apk`).
- Copy your NTSC-U game `.iso` (or `SLUS_207.87`) into `/sdcard/Android/data/com.ps2recomp.hctp/files/assets/`.
- Launch the app. Open the in-game menu via the top-center menu button to configure graphics, audio, and touch controls.

## Features

### Display
- **Display Mode** - Switch between Fullscreen, Borderless, and Windowed on Windows.
- **Widescreen Support** - Automatic Hor+ widescreen for 16:9 and ultrawide displays with 2D UI aspect-ratio correction and 4:3 preservation for FMVs.
- **Resolution Scale** - Renders the game up to 4x internal PS2 resolution.
- **V-Sync & Frame Rate Cap** - Toggle V-Sync, configure the FPS cap, and display an on-screen FPS counter.

### Graphics
- **Multiple Backends** - Native Direct3D 12, Direct3D 11, and Vulkan hardware GS renderers (Vulkan on Android), with software renderer fallback.
- **Texture Filtering & Anisotropic Filtering** - Configurable texture filtering and anisotropic filtering levels.

### Audio and Video
- **Native Audio Mixing** - 48 kHz stereo mixer via XAudio2 (Windows) and SDL3 (Android) with software SPU2 ADPCM sound effects and CRI ADX music and commentary.
- **MPEG FMV Playback** - Full Sofdec MPEG-1/2 movie playback via runtime-loaded LGPL FFmpeg (Windows) and Ittiam `libmpeg2` (Android).

### Textures and Modding
- **Texture Replacement** - Replaces game textures with PNG images placed in `textures/replacement/` beside `HCTP.exe`.
- **Texture Dumping** - Dumps game textures to `textures/dumps/` for creating texture packs.
- **Loose-File Mods** - Place replacement game files in `mods/` beside `HCTP.exe` to override files inside the disc image.

### Input
- **Controller & Multitap** - SDL3 support for Xbox, PlayStation, and Switch controllers with rumble and up to 8 local players.
- **Keyboard** - Rebindable keyboard controls configured through the Settings overlay (<kbd>F10</kbd>).
- **Android Touch Controls** - Customizable on-screen touch controls with adjustable opacity and floating stick support.

### General
- **Persistent Saves** - Memory card saves automatically to `memcards/mc0/`.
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
2. Put your NTSC-U game `.iso` or `SLUS_207.87` in the `assets/` folder.
3. Install Visual Studio 2022+ with **Desktop development with C++**, **C++ Clang tools for Windows**, and **C++ CMake tools for Windows** (plus Ninja).
4. Run `build.bat`. To package a clean release archive without game code, run `release.bat`.

### Android
1. Ensure the recompiled C++ sources are generated (`generated/game/`) and the Android SDK/NDK is configured.
2. From `android/`, run:
   ```bat
   gradlew.bat assembleRelease
   ```
3. The APK is output to `android/app/build/outputs/apk/release/app-release.apk`.
