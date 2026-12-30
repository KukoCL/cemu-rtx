# Cemu RTX

A Windows x64 fork of [Cemu](https://github.com/cemu-project/Cemu), the Wii U emulator, with NVIDIA RTX features and adjustable Vulkan HDR output.

**RTX support currently targets only The Legend of Zelda: Breath of the Wild.** The confirmed configuration is the European Wii U release with update **v208**, Vulkan and a 5120 × 1440 output. Other revisions and the US and Japanese releases can enable RTX, but their rendering and motion vectors are unverified. The HDR controls are independent of the Breath of the Wild integration.

[Download releases](https://github.com/KukoCL/cemu-rtx/releases) · [Build instructions](BUILD.md) · [Report an issue](https://github.com/KukoCL/cemu-rtx/issues) · [Pull requests and releases](.github/RELEASING.md)

## Setup

1. Extract the entire Windows ZIP to a writable folder separate from any existing Cemu installation. Keep the included `portable` directory to isolate settings and saves. Launch `Cemu.exe`.
2. If the NVIDIA runtime is missing or does not match the pinned version, Cemu downloads the [NVIDIA Streamline 2.14.16 SDK](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) (276 MB) and verifies its SHA-256. It installs only nine production DLLs in `streamline`. Cancel to start without RTX. Setup retries on the next launch.
3. Add your own Wii U game and update. In **Options → General settings → Graphics**, select Vulkan and your RTX GPU. Download the community graphic packs and configure the Breath of the Wild Graphics pack for 32:9, 5120 × 1440 and NVIDIA FXAA. Other resolutions are unverified.
4. Open **RTX → DLSS options** before starting the game. Save your settings and launch from the game list or **RTX → Play Breath of the Wild**. If you have several editions, the shortcut prefers Europe, then the US, then Japan.

## Graphics controls

| Control | Behavior |
| --- | --- |
| DLAA and DLSS Super Resolution | Choose DLAA or Quality, Balanced, Performance or Ultra Performance. Use the automatic model or request J, K, L or M. NVIDIA App overrides may take precedence. |
| Frame Generation | Fixed or dynamic multipliers depend on the GPU and driver. RTX 40 offers 2× by default. RTX 50 exposes higher multipliers subject to runtime support. A dynamic target is a goal, not a frame cap. |
| NVIDIA Reflex | Choose Off, On or Boost. Frame Generation requires Reflex. |
| HDR (Vulkan) | Enable HDR on the next game launch in Graphics. Adjust paper white, peak brightness, contrast and vibrance. Use an HDR-capable display and enable HDR in Windows. |

The experimental [MFG Unlocker](https://github.com/dashdogy/MFG-Unlocker/releases/tag/v1.7.2) for RTX 40 is optional and separate from NVIDIA Streamline. The Windows release includes version 1.7.2 in `streamline/MFGUnlocker.dll`. To use the unlocker, enable it in DLSS options and select Dynamic or 3×–6×. Restart Cemu to unload it. See the [third-party notices](bin/streamline/MFGUnlocker.license.txt).

## Updates and diagnostics

If your installed updater expects the older `Cemu_<version>` folder, install the first `CemuRTX_<version>` release manually. Close Cemu and extract the contents of the new folder over your existing installation.

Automatic checks at startup and **Help → Check for updates** use [KukoCL/cemu-rtx releases](https://github.com/KukoCL/cemu-rtx/releases). Cemu asks before installing. The Windows updater checks the asset name, repository URL, version and GitHub-provided SHA-256. Community graphic packs retain their separate upstream feed.

The RTX panel saves `rtx-options.txt` in the Cemu user data directory. Create an empty `rtx-diagnostics.on` there for additional logging, or set `CEMU_RTX_DIAGNOSTICS=1`. Remove the file to return to normal logging. Review logs for personal paths before sharing.

## Lab tools

[Rendering research](tools/lab/INVESTIGACION.md) and [frame generation measurements](tools/lab/FRAME_GENERATION.md) document the original experiments in Spanish. The diagnostic scripts operate on local captures. No captures are shipped. Developers with an existing portable Lab setup can pass the game path to `tools/launch.ps1 -GamePath PATH`. The optional `tools/Actualizar-Jugar.ps1 -Destination PATH -WhatIf` previews changes to an existing Jugar installation.

## Project and licenses

This independent fork retains [Cemu history](https://github.com/cemu-project/Cemu/commit/f1e764eabd1c14e367659ba1fae3b03383105ed2) and is maintained separately from the upstream project. Please report fork-specific issues here. No games, updates, keys or save files are included.

Cemu is licensed under the [Mozilla Public License 2.0](LICENSE.txt). Individual files and dependencies retain their own licenses, including [motion matching](dist/BotwMatch.txt) adapted from Savage Wind Recomp. This software contains source code provided by NVIDIA Corporation. [Streamline](bin/streamline/license.txt), [DLSS](bin/streamline/nvngx_dlss.license.txt) and [Reflex](bin/streamline/reflex.license.txt) have separate terms.
