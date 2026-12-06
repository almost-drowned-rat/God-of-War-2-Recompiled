<p align="center">
  <img src="assets/icon_256.png" alt="God of War II Recompiled" width="160">
</p>

<h1 align="center">God of War II Recompiled</h1>

<p align="center">
  <b>God of War II (PS2) as native PC code - translated and compiled from your own disc on your own PC.</b>
</p>

<p align="center">
  <a href="https://github.com/almost-drowned-rat/God-of-War-2-Recompiled/releases"><img alt="Latest release" src="https://img.shields.io/github/v/release/almost-drowned-rat/God-of-War-2-Recompiled?include_prereleases&label=release"></a>
  <img alt="Open beta" src="https://img.shields.io/badge/status-open%20beta-orange">
  <img alt="Windows" src="https://img.shields.io/badge/platform-Windows-informational">
  <img alt="Vulkan 1.3" src="https://img.shields.io/badge/renderer-Vulkan%201.3-red">
  <a href="LICENSE"><img alt="GPL-3.0" src="https://img.shields.io/badge/licence-GPL--3.0-green"></a>
</p>

<p align="center">
  <a href="#highlights">Highlights</a> ·
  <a href="#play-in-three-steps">Play in three steps</a> ·
  <a href="#how-it-works">How it works</a> ·
  <a href="#what-you-need">What you need</a> ·
  <a href="#features">Features</a> ·
  <a href="#known-issues">Known issues</a> ·
  <a href="#building-from-source">Building</a>
</p>

A static recompilation of *God of War II* (PlayStation 2, Europe/PAL, SCES-54206) into native PC code, with a Vulkan
renderer and a set of modern extras: higher resolutions, widescreen, antialiasing, a 120 Hz mode, and a settings menu
inside the game.

> **Open beta.** This is the first public release (v0.4.0). The game is playable, but expect bugs - reports are very
> welcome (see *Known issues*).

> This project contains **no game data, no game code and no keys**. You need your own copy of the game (Europe/PAL
> disc). The download holds a translator and a compiler: on the first start it translates **your** disc's program to
> C++ and compiles it on your PC.

> **AI disclosure:**  AI assistance yes (Claude Code by Anthropic).

## Highlights

| | | |
|---|---|---|
| ⚙️ | **Native PC code, no emulator** | - the PS2's program translated to C++ ahead of time<br>- its vector units and the sound processor translated too<br>- no CPU emulation at run time<br>- the picture drawn with Vulkan<br>- window, input and sound through SDL3 |
| 💿 | **Built from your own disc** | - your Europe/PAL disc image, ISO or CHD<br>- translated and compiled on your own PC<br>- one first start of about 12-15 minutes<br>- your disc unpacked into the `game` folder<br>- disc images only read, never changed<br>- keep the `game` folder and you need no disc image again |
| 🕹️ | **60 Hz and 120 Hz** | - the PAL game at 60 Hz everywhere (movies at their own speed)<br>- FRAME RATE 120: the game's logic at 120 per second |
| 🖥️ | **Resolution and widescreen** | - render resolution up to 4.5x (2880x2160)<br>- 16:9, 16:10 and 21:9 - widened, never stretched<br>- window, fullscreen or borderless |
| ✨ | **Post processing** | - antialiasing (FXAA, SMAA, SSAA 2x / 4x)<br>- anisotropic filter<br>- bloom and its strength<br>- upscaling filter |
| 🩸 | **Enhancements** | - BETTER SHADOWS<br>- NATURAL SHADOWS<br>- BLOOD STAYS: blood on the floor no longer fades<br>- each on or off |
| 🧰 | **RECOMP OPTIONS** | - a settings menu inside the game's own OPTIONS menu<br>- drawn in the game's own style<br>- on the title screen and in the pause menu |
| 🌍 | **Languages** | - English, French, German, Italian, Spanish and Russian (texts and voices)<br>- chosen in OPTIONS, no language screen at the start |
| 🎮 | **Controls** | - a controller works as a DualShock 2, with rumble<br>- keyboard, with BUTTON MAPPING<br>- Alt+Enter: window or fullscreen<br>- F1: the performance overlay |
| 📊 | **Performance** | - V-sync, FPS, frame time and game speed, each on or off<br>- game speed: 100 % = as fast as on the console |
| 🛟 | **Crash reports** | - after a crash: a zip with the log, your settings and the system's details<br>- `data/logs` holds what the last run did<br>- attach it to an issue |

## Play in three steps

1. **Download** `gow2_launcher.exe` from the [latest release](https://github.com/almost-drowned-rat/God-of-War-2-Recompiled/releases/tag/v0.4.0) into a folder you can write to.
2. **Start it and pick your disc image** - *God of War II* (Europe/PAL, SCES-54206) as ISO or CHD.
3. **Press Go and wait once (about 12-15 minutes)** while your game is translated and compiled - then play. Every later
   start goes straight in.

## How it works

```mermaid
flowchart LR
    A["Your disc image<br/>(Europe/PAL, ISO or CHD)"] --> B["Translate to C++<br/>program, vector units,<br/>sound processor"]
    B --> C["Compile<br/>for your PC"]
    C --> D["Unpack the disc<br/>into game/"]
    D --> E["Native God of War II<br/>Vulkan + SDL3"]
```

The game's program, the PS2's vector unit programs and the sound processor's modules are translated ahead of time;
the translation of the program is checked against an interpreter of the PS2's processor. All of it runs on your own
PC from your own disc image, so the download carries no game code.

This port is built on [ps2recomp-option-p](https://github.com/almost-drowned-rat/ps2recomp-option-p), my PS2
recompilation toolkit - the same one as [Zone of the Enders Recompiled](https://github.com/almost-drowned-rat/ZoneOfTheEnders-Recompiled).

---

## What you need

| | Windows |
|---|---|
| System | Windows 10 / 11, 64-bit |
| Processor | AVX2 |
| Graphics | Vulkan 1.3 |
| Game | your *God of War II* (Europe/PAL, SCES-54206) disc image, ISO or CHD |
| Space | about 8 GB, and about 17 GB free during the first start (a temporary copy of the disc) |
| First start | about 12-15 minutes, once |

## Getting started

Direct downloads of the latest release:
[`gow2_launcher.exe`](https://github.com/almost-drowned-rat/God-of-War-2-Recompiled/releases/download/v0.4.0/gow2_launcher.exe) ·
[`GoW2-windows-x86_64.zip`](https://github.com/almost-drowned-rat/God-of-War-2-Recompiled/releases/download/v0.4.0/GoW2-windows-x86_64.zip)

1. Download `gow2_launcher.exe` from the [Releases](../../releases) page and put it in a folder you can write to
   (not *Program Files*) - the game keeps its saves and settings in that folder. (`GoW2-windows-x86_64.zip` is the
   same launcher with `recomplauncher.json`, for RecompLauncher.)
2. Start it - it is the only program on top of the folder, now and later. A small window asks for your disc image
   and the folder the game is set up in.
3. Press **Go**. The first start translates and compiles the game (into the `data` folder) and **unpacks your disc
   into its `game` folder**. From then on the game reads everything from there: your disc image is needed only this
   once (it is only read, never changed or deleted). You can close the window while this runs: it asks first, then
   stops cleanly, and the next start begins again from the start.

**Keep the `game` folder** and you need no disc image again: on a new PC, choose that folder in the setup window's
first line instead of an image.

## Features

Click a topic to open it.

<details>
<summary><b>Native port, no emulator</b></summary>

- The PS2's program is translated to C++ ahead of time and compiled for the PC - no CPU emulation at run time.
- The PS2's vector units and the game's sound processor run as translated code too; the GS is drawn with
  **Vulkan**, window, input and sound through **SDL3**.

</details>

<details>
<summary><b>OPTIONS and RECOMP OPTIONS - on the title screen and in the pause menu</b></summary>

The game's OPTIONS show Hints/Tutorials, Sound Options, Controls (with Controller Display, Flight Controls, Vibration
and **Button Mapping**), **Language** and **RECOMP OPTIONS**. RECOMP OPTIONS opens pages drawn in the game's own style:

| Page | Lines |
|---|---|
| POST PROCESSING | antialiasing (FXAA, SMAA, SSAA 2x / 4x), anisotropic filter, bloom + strength, upscaling (bilinear / FSR 1) |
| DISPLAY | display mode (window / fullscreen / borderless), render resolution (standard sizes up to 4.5x), aspect ratio (4:3, 16:9, 16:10, 21:9 - the picture widened, never stretched) |
| PERFORMANCE | V-sync, FPS, frame time, game speed (each on or off; shown in a corner); **FRAME RATE** 60 / 120; **VU FLOAT** FAST / EXACT |
| RENDERING | texture filtering (accurate / fast / auto), **ALPHA TEST** (accurate / fast), shader compile mode, shader notice |
| ENHANCEMENTS | BETTER SHADOWS, NATURAL SHADOWS, BLOOD STAYS |

Up / down chooses a line, left / right changes it, **Square** sets a line back to its default, **Triangle** goes back.

- **FRAME RATE 120** runs the game's logic at 120 per second - smoother motion on a 120 Hz display; it needs a
  strong CPU.
- **VU FLOAT** chooses how the PS2's vector unit rounds: FAST (relaxed, faster; a few pixels may differ) or EXACT (as on the console).
- **Texture filtering FAST** uses the graphics card's own filtering: lighter on weak graphics cards (for example
  handhelds), not bit-exact.

</details>

<details>
<summary><b>Languages</b></summary>

- Texts and voices in **English, French, German, Italian, Spanish or Russian** - from the Europe/PAL disc.
- LANGUAGE in OPTIONS chooses; the game takes it at the next start. Unset, the game follows your system's language.

</details>

<details>
<summary><b>Controls</b></summary>

- A controller works as a DualShock 2, **with rumble**.
- Keyboard (by key position, the same on every layout): W A S D left stick, arrow keys D-pad, Enter / Backspace
  Start / Select, I / J / K / L Triangle / Square / Cross / Circle, U / O L1 / R1, Z / P L2 / R2. BUTTON MAPPING
  (under OPTIONS > Controls) changes every button.
- Alt+Enter switches between window and fullscreen, F1 shows or hides the performance overlay (FPS, frame time,
  game speed - 100 % = as fast as on the console).

</details>

## Files in the game's folder

| File | What it is |
|---|---|
| `gow2_launcher.exe` | start here |
| `game\` | your disc, unpacked - keep it as your backup |
| `data\` | the built game and everything the launcher made; `data\logs\` holds what the last run did - please attach it to a bug report |
| `pc_settings.ini` | your settings |
| `memcard\` | your memory card: the game's saves |
| `crash reports\` | after a crash: a zip with the log, your settings and the system's details - attach it to an issue |

## Known issues

- This is an **open beta**. If something looks or sounds wrong, please open an issue with the log - I will try to
  fix each one as fast as I can.
- Only the **Europe/PAL** disc (SCES-54206) is supported.
- **FRAME RATE 120** may not hold 120 in heavy fights on every CPU; 60 is the safe choice.
- **Windows** only for now.

## Building from source

This repository holds the port's own code (`games/gow2/port`: the game's hooks, the OPTIONS and RECOMP OPTIONS
pages), its configuration and analysis scripts (`tools/analysis`); the toolkit is
[ps2recomp-option-p](https://github.com/almost-drowned-rat/ps2recomp-option-p) (the `engine` submodule). The release
is built with the toolkit's `tools/player_release.py`; the translation itself runs from your disc image.

## Credits and licences

- The toolkit, ps2recomp-option-p, is my fork of [ps2-port-engine](https://github.com/danielgomesvieira2000/ps2-port-engine).
- Fonts and libraries: Liberation Sans (SIL Open Font License 1.1), SDL3 (zlib), stb_truetype and stb_image (MIT /
  public domain), pl_mpeg (MIT), miniz (MIT), xxHash (BSD-2-Clause), bcdec (MIT), minimp3 (CC0), AMD FidelityFX FSR 1
  (MIT), SMAA (MIT), libchdr (BSD-3-Clause). Their licence texts are in the toolkit's `LICENSES` folder.
- Test results of the real console: [ps2autotests](https://github.com/unknownbrackets/ps2autotests) (ISC).
- [PCSX2](https://pcsx2.net) served as a reference for comparisons during development; no code was taken.

This project is licensed under the GNU General Public License v3.0 (see `LICENSE`).

*God of War* is a trademark of Sony Interactive Entertainment. This project is not affiliated with, endorsed by or
sponsored by Sony Interactive Entertainment or Santa Monica Studio.
