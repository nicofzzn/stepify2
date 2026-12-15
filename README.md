# Stepify Loudness Equalization (Windows 11)

A Windows 11 **system-wide** loudness equalization app with **no added audio delay**.

It works like Windows' built-in "Loudness Equalization" (compresses loud parts, lifts quiet parts) but with editable parameters:

- Threshold (dB)
- Ratio
- Knee (dB)
- Attack (ms)
- Release (ms)
- Makeup gain (dB)

## How it works (and why there is no added delay)

The audio processing is a **no-lookahead** soft-knee RMS compressor implemented as a Windows **APO (Audio Processing Object)**. The APO runs inside the Windows audio engine on the existing audio buffers.

- **No lookahead buffer** => no algorithmic latency.
- **No capture/render loop, no virtual cable** => no extra buffering latency.
- Reported latency is `0` (`IAudioProcessingObject::GetLatency` returns 0).

A small tray app (`StepifyTray.exe`) lets you toggle it and tune parameters. Parameters are shared with the APO via a named shared-memory mapping (lock-free, polled by the APO). The APO is fail-safe: if parameters can't be read, it runs with defaults; if disabled, it passes audio through.

## Project layout

```
src/
  common/
    Params.h         # shared parameter struct + validation
    ParamStore.h     # shared-memory (named mapping) parameter store
    Compressor.h     # no-lookahead RMS compressor (DSP core)
  apo/
    StepifyApo.*     # APO implementation (IAudioProcessingObjectRT / APOProcess)
    ClassFactory.cpp # COM class factory
    registration.cpp # COM + AudioEngine APO registry registration
    dllmain.cpp      # DLL exports (DllGetClassObject/RegisterServer/...)
    StepifyApo.def
  tray/
    main.cpp         # tray app + settings dialog
    resource.h
    StepifyTray.rc
assets/
  app.ico
scripts/
  install.ps1        # register APO + set as endpoint effect (admin)
  uninstall.ps1      # remove endpoint effect + unregister APO (admin)
```

## Build (Windows 11)

Prerequisites:

- Visual Studio 2022 (Desktop development with C++) or Build Tools
- Windows 10/11 SDK (for APO/base audio headers and libraries)
- CMake 3.20+

Build:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Outputs land in `build/bin/Release/` (and are copied to `build/dist/`):

- `StepifyApo.dll` – the APO
- `StepifyTray.exe` – tray/settings app

> Note: this repo was authored on Linux; compile and test on Windows 11.

## Install / enable (Windows 11, admin)

1. Build the project (Release, x64).
2. Open an **elevated** PowerShell in the repo root.
3. Register the APO and enable it for the current default render endpoint:

```powershell
.\scripts\install.ps1 -DllPath .\build\bin\Release\StepifyApo.dll
```

4. Start the tray app:

```powershell
.\build\bin\Release\StepifyTray.exe
```

The script registers the COM APO and configures the default render endpoint's FX properties to use it. You may need to toggle the audio device (or restart the Windows Audio service) for the endpoint to reload APOs.

## Uninstall

```powershell
.\scripts\uninstall.ps1 -DllPath .\build\bin\Release\StepifyApo.dll
```

Then close the tray app.

## Notes / limitations

- **Windows 11, x64, system-wide output** (render endpoint). Stereo and multichannel float32 mix formats are supported by the DSP; the APO advertises float32.
- This is a custom SFX APO. Enabling third-party APOs on endpoints is sensitive to driver/endpoint configuration; the provided script targets the common `PKEY_FX_*` endpoint property approach. On some systems you may need to disable audio "enhancements" conflicts or use the endpoint that exposes the FX property store.
- The DSP is intentionally no-lookahead (zero latency). That means it cannot do true lookahead peak limiting; it uses an RMS envelope + soft knee to mimic loudness equalization smoothly.
- For real-world deployment, the DLL should be code-signed and packaged properly (MSIX/.inf as appropriate). This repo provides the code and a dev install script.

## Tuning tips

- "More loudness equalization": lower **Threshold** (e.g. -35 dB), raise **Ratio** (3–6), add **Makeup**.
- Less pumping: longer **Release** (200–400 ms), softer **Knee**.
- More punch: shorter **Attack** (5–15 ms) but not too short (distortion).
