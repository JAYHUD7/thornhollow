<p align="center"><img src="logo.png" width="260" alt="Thornhollow"></p>

# Thornhollow: Star Fox Adventures for PC

> [!IMPORTANT]
> # 🦊 Not a replacement for Foxhollow
>
> ### Thornhollow isn't trying to replace [Foxhollow](https://foxhollow.dev).
>
> The Foxhollow team did the hard work of bringing this game to PC, and Thornhollow only exists because of it. I loved what they made and just really wanted to add things to it for myself, so I'm sharing it in case someone else enjoys it too. If you haven't tried Foxhollow, please do.

> [!TIP]
> # 💚 The people behind it
>
> ### Thornhollow is built on these people's work. Please check it out.
>
> - **[Foxhollow](https://github.com/JackPriceBurns/foxhollow)**: the native port this is built on
> - **[SFA-Decomp](https://github.com/zcanann/SFA-Decomp)**: the decompilation of the game
> - **Marcelus**: the HD textures
> - **CYB3RTR0N**: the HD HUD and UI
> - **derNeonLeon**: the [Better Aiming](https://github.com/derNeonLeon/foxhollow-better-aiming) mod

> [!NOTE]
> # 🤖 Made with AI
>
> ### AI wrote the code. I chose what to add and tested it by playing.
>
> The code Thornhollow adds on top of Foxhollow was written with AI (Claude). I chose what to add, decided how it should look and feel, and played the whole game from start to finish at 240 FPS, sending back every bug I found until it was fixed.
>
> That's how one person could add this much to a game they love. The decompilation, Foxhollow and the included mods and textures are other people's work, credited above.

An unofficial native Windows port of *Star Fox Adventures* (GameCube), running without an emulator. It is built on [Foxhollow](https://github.com/JackPriceBurns/foxhollow) and shares its features with [Pocket-Hollow](https://github.com/JAYHUD7/pocket-hollow), the Android version.

**You need your own copy of the game.** No game files are included.

**Open source:** the full source code is in this repository. See [Source code](#source-code) for where things are and how to build it.

## What it does

- **High frame rates:** 60, 90, 120, 144, 165, 200 or 240 FPS. Movement, physics and cutscenes are tied to time, not frames, so the game keeps its normal speed.
- **NVIDIA DLSS** on RTX cards, and **AMD FSR** on any modern card. DLAA was taken out in 1.1.1 because it could freeze the graphics card and close the game.
- **Ultrawide:** 21:9, 32:9 or matched to your monitor, with a HUD you can move to the screen edges.
- **HDR** for HDR screens.
- **Resolution scaling**, anisotropic filtering, 16:9 / 20:9 / 4:3 and a wider field of view.
- **Mouse and keyboard that play like a modern PC game** (new in 1.2.0): mouse camera and aiming, the whole item menu on the mouse, and every key and mouse button can be changed. Each key only does one thing.
- **Controller support**, with buttons you can change.
- **360° free camera**, photo mode and 20 screen filters.
- **HD textures**, floor and water reflections, and the Better Aiming mod built in. You can add your own texture pack too.
- **64 trophies** with a Trophies page in the launcher (new in 1.3.0).
- **Optional cheats**, quick saves and save backups that also work with Pocket-Hollow.

## Thornhollow and Foxhollow

Here's what is different, both ways:

| | Foxhollow | Thornhollow |
|---|---|---|
| **Goal** | True to the original, bugs included | The same game with extras added |
| **Frame rate** | Made for 60 FPS | 60 to 240 FPS at normal game speed |
| **Systems** | Windows, Mac and Linux | Windows only |
| **Game disc** | Any copy | USA version only |
| **Download size** | Smaller | About 550 MB, mostly the HD textures |
| **HD textures and HUD** | Separate mods | Included, can be turned off |
| **Better Aiming** | Separate mod | Included |
| **Floor and water reflections** | Separate mod | Included |
| **Mods from other people** | Yes, installed from its launcher | Only the included ones, plus your own texture pack |
| **Play as Krystal** | Not built in | Built in |
| **360° free camera** | Not built in | Built in |
| **Photo mode and 20 filters** | Not built in | Built in |
| **Cheats and 64 trophies** | Not built in | Built in |
| **Picture shape** | Standard and widescreen | 4:3, 16:9, 20:9, 21:9 and 32:9, with a wider field of view |
| **Performance display** | Not built in | FPS, graphics card, processor and temperatures |
| **Saving extras** | Autosave, and cloud saves with an account | Quick saves, and backups that also work with Pocket-Hollow on Android |
| **Changing settings** | Mostly before you start | In the launcher or while you play |

Both have resolution scaling, a choice of graphics API, and controller and keyboard mapping.

Compared with Foxhollow 1.0.30 in December 2026. "Not built in" means it doesn't come with it; mods may add it. If something here is wrong or out of date, please [open an issue](https://github.com/JAYHUD7/thornhollow/issues).

## Install

1. Download the zip from [Releases](https://github.com/JAYHUD7/thornhollow/releases) and unzip the whole folder. Don't put it in Program Files.
2. Run `Thornhollow.exe`. Windows may warn about an unknown publisher because the program isn't signed.
3. Press **SELECT DISC** and pick your own disc image of the **USA** GameCube release (iso, rvz, gcm, ciso, gcz or wia).
4. Press **PLAY**. The first start takes longer while it prepares shaders.

When a new version is out, an update button shows up under **PLAY** in the launcher (from version 1.0.1 on). Your saves, settings and disc stay as they are. The launcher's **What's New** page shows what changed in each version (from 1.2.0 on).

In the game, press **L3 + R3** or **Enter** for the menu. **Esc** pauses, **F5** quick saves and **F9** quick loads (new in 1.3.1). The full list of controls is in `README.txt`.

## Tested

The game has been played from start to finish at 240 FPS on one high-end PC (Ryzen 7 9800X3D, RTX 4090). DLSS, FSR, ultrawide and HDR (new in 1.1.0) and the mouse and keyboard controls (new in 1.2.0) have had much less testing. Other hardware hasn't been tested yet, so please [report problems](https://github.com/JAYHUD7/thornhollow/issues) with your graphics card, your frame rate setting and where in the game you were.

## Source code

Everything `Thornhollow.exe` is built from is here, except the NVIDIA and AMD SDKs, which have their own licenses. The code can be a little ahead of the latest release.

| Folder | What's in it |
|---|---|
| [`port/src/pc`](port/src/pc) | Written for Thornhollow: the launcher, menus, mouse and keyboard, trophies and updater |
| [`port`](port) | The rest of the port layer, from Foxhollow, with Thornhollow's changes |
| [`game`](game) | The game code, from SFA-Decomp and Foxhollow, with the changes that make it run right above 60 FPS |
| [`game/include/main/frame_timing.h`](game/include/main/frame_timing.h) | How the high frame rate code works |
| [`extern/aurora`](extern/aurora) | [Aurora](https://github.com/encounter/aurora), the graphics layer, with DLSS, FSR, HDR and ultrawide added |
| [`extern/musyx`](extern/musyx), [`extern/borealis`](extern/borealis) | Sound and app support libraries |
| [`port/mods/better_aiming`](port/mods/better_aiming) | The Better Aiming mod by derNeonLeon |
| [`tools`](tools) | Scripts that draw the logo and launcher art |

### Building on Windows

You need Visual Studio with the C++ tools, LLVM (`clang-cl` and `llvm-nm`), CMake 3.25 or newer, and Ninja. The other libraries download during setup.

1. Get the [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS) 310.9.16 and [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) 2.4.0, and put them here:
   - `sdk/nvidia-dlss-310.9.16` (with `include` and `lib` inside)
   - `sdk/amd-fidelityfx-2.4.0` (with `Kits/FidelityFX` inside)
2. Open the **x64 Native Tools Command Prompt for VS** in this folder and run:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DFOXHOLLOW_DEBUG_SHORTCUTS=OFF -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build build --target foxhollow
```

3. Copy `Thornhollow.exe` and the DLLs next to it from `build` into a folder with a [release](https://github.com/JAYHUD7/thornhollow/releases) in it. The release has the launcher art, the mods, and the DLSS and FSR files.

### License

Foxhollow and the code added for Thornhollow are [CC0](LICENSE). The libraries in `extern` keep their own licenses, which are in their folders.

## Legal

Uses NVIDIA DLSS, © NVIDIA Corporation. NVIDIA RTX™ is a trademark of NVIDIA Corporation. Uses AMD FidelityFX Super Resolution, © Advanced Micro Devices, Inc.

This is a free fan project. It isn't made, approved or supported by Nintendo or Rare, and *Star Fox Adventures* belongs to its owners.
