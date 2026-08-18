# DualSense Audio Router

Cross-platform C++ test project for routing two audio streams independently:

```text
music.wav    -> normal computer output
dispatch.wav -> DualSense built-in speaker
```

Supported platforms:

- Windows
- macOS

The executable uses the same common application/DSP code on both platforms. The build system selects exactly one native backend automatically: XAudio2/Win32 on Windows or Core Audio/IOKit on macOS.

## Confirmed hardware behavior

During testing, both Windows and macOS mapped the DualSense built-in speaker to:

```text
DualSense audio destination channel 1
```

The project routes dispatch only to that channel.

## Architecture

```text
src/common/
    portable WAV loading
    voice DSP
    application loop
    platform interface

src/platform/windows/
    XAudio2
    Windows Core Audio / MMDevice
    SetupAPI + HID

src/platform/macos/
    Core Audio / AUHAL
    IOKit / IOHID
```

The preprocessor is only used inside the build selection and startup diagnostics. Application behavior is accessed through the common `Platform.h` interface.

## Requirements

### Common

- C++20 compiler
- DualSense connected with a USB data cable
- `assets/music.wav`
- `assets/dispatch.wav`

The controller should be connected over USB for the audio interface.

### Windows

Recommended:

- Windows 10/11
- Visual Studio 2026
- Windows SDK
- CMake 4.2+ when using the included VS 2026 CMake preset
- or a current Premake 5 build (the current Premake docs expose the `vs2026` action) with the `vs2026` action

### macOS

Recommended:

- macOS 13+
- Xcode / Xcode Command Line Tools
- CMake 4.2+ for the included presets
- or a current Premake 5 build (the current Premake docs expose the `vs2026` action)

## Audio files

Copy your files to:

```text
assets/music.wav
assets/dispatch.wav
```

The current loader supports:

```text
16-bit PCM WAV
mono or stereo
```

The dispatch path automatically applies:

- stereo -> mono
- phase-cancellation detection
- 280 Hz high-pass
- 5200 Hz low-pass
- soft compression
- peak normalization to 92%

That processing is important for intelligible speech on the small DualSense speaker.

## Build with CMake

The repository includes `CMakePresets.json`.

### Windows / Visual Studio 2026

```powershell
cmake --preset windows-vs2026
cmake --build --preset windows-debug
```

Or run:

```text
scripts\build_windows_cmake.bat
```

The preset uses the CMake `Visual Studio 18 2026` generator.

Run the executable with the repository root as the working directory so `assets/` can be found.

### macOS / Xcode

```bash
cmake --preset macos-xcode
cmake --build --preset macos-debug
```

Or:

```bash
chmod +x scripts/build_macos_cmake.sh
./scripts/build_macos_cmake.sh
```

You can open:

```text
build/cmake/macos-xcode/DualSenseAudioRouter.xcodeproj
```

### macOS / Ninja

If Ninja is installed:

```bash
cmake --preset macos-ninja
cmake --build --preset macos-ninja
```

## Build with Premake5

`premake5.lua` uses system filters so only the host platform backend is added.

### Windows / Visual Studio 2026

```powershell
premake5 vs2026
```

Or:

```text
scripts\generate_windows_premake.bat
```

Open the generated solution from:

```text
build/premake/
```

### macOS / Xcode

```bash
premake5 xcode4
```

Or:

```bash
chmod +x scripts/generate_macos_premake.sh
./scripts/generate_macos_premake.sh
```

Open the generated Xcode project from:

```text
build/premake/
```

## Runtime controls

```text
D = play dispatch through the DualSense speaker
M = toggle music
R = resend the controller speaker configuration
Q = quit
```

## Windows backend

Windows uses:

```text
music
 -> XAudio2 engine
 -> Windows default eConsole output

dispatch
 -> DSP
 -> second XAudio2 engine
 -> Speakers (DualSense Wireless Controller)
 -> destination channel 1
```

The controller itself is found through Sony's USB VID/PID:

```text
VID = 0x054C
PID = 0x0CE6
```

The Windows HID backend selects the gamepad collection with:

```text
UsagePage = 0x01
Usage = 0x05
Input report length = 64
Output report length = 48
```

It then sends the DualSense USB output report used to configure the internal speaker.

## macOS backend

macOS uses:

```text
music (mono or stereo preserved across the first two output channels)
 -> Core Audio AUHAL
 -> default macOS output AudioDeviceID

dispatch
 -> DSP
 -> separate Core Audio AUHAL
 -> DualSense AudioDeviceID
 -> destination channel 1
```

IOKit / IOHID is used separately to configure the DualSense internal speaker.

## Troubleshooting

### DualSense audio output is missing

Make sure the controller is connected by a USB data cable.

Windows should expose an output similar to:

```text
Speakers (DualSense Wireless Controller)
```

On macOS, inspect System Settings -> Sound or run:

```bash
system_profiler SPAudioDataType
```

### Beep/channel experiments worked but dispatch is muffled

Use the current `VoiceDSP.cpp`. The DSP is part of the common layer and runs identically on Windows and macOS.

### Dispatch buzzes or feels like vibration

Do not route normal dispatch audio to the extra DualSense audio channels.

This repository routes speech only to destination channel `1`, which was confirmed as the physical controller speaker during testing.

### WAV file cannot be opened

Launch the program with the repository root as its working directory.

It expects:

```text
assets/music.wav
assets/dispatch.wav
```

CMake-generated Visual Studio/Xcode projects are configured to use the repository root as their debugger working directory. Premake uses `debugdir "."`.

## Repository layout

```text
DualSenseAudioRouter/
├── CMakeLists.txt
├── CMakePresets.json
├── premake5.lua
├── README.md
├── .gitignore
├── assets/
│   └── README.md
├── scripts/
│   ├── build_windows_cmake.bat
│   ├── build_macos_cmake.sh
│   ├── generate_windows_premake.bat
│   └── generate_macos_premake.sh
└── src/
    ├── common/
    │   ├── AudioClip.h
    │   ├── Platform.h
    │   ├── VoiceDSP.cpp
    │   ├── VoiceDSP.h
    │   ├── WaveFile.cpp
    │   ├── WaveFile.h
    │   └── main.cpp
    └── platform/
        ├── windows/
        │   └── PlatformWindows.cpp
        └── macos/
            └── PlatformMac.cpp
```

## Build-system notes

The CMake project uses the `WIN32` and `APPLE` target-platform variables to select the backend.

The Premake project uses `filter "system:windows"` and `filter "system:macosx"` for the same purpose.

No third-party runtime libraries are required.

## Status

Tested conceptually and incrementally from working Windows and macOS prototypes:

- Windows DualSense USB HID discovery: working
- Windows 4-channel DualSense audio endpoint: working
- Windows speaker destination channel 1: confirmed
- macOS DualSense audio endpoint: working
- macOS speaker destination channel 1: confirmed
- common dispatch voice DSP: working

The unified repository is the next refactor of those proven platform-specific tests.


### Apple Silicon

The Premake script does not force an Intel architecture on macOS. Xcode can therefore use the host/default architecture (including Apple Silicon). The Windows Premake configuration explicitly targets x86_64.
