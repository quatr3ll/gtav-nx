# gtav-nx: GTA V on the Nintendo Switch (homebrew)

Grand Theft Auto V (Xbox 360, Title Update 27) statically recompiled to ARM64 with
[ReXGlue](https://github.com/rexglue/rexglue-sdk) and drawn with the Renut renderer on deko3d, for the original
Nintendo Switch. No emulator. Built on [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base).

> [!WARNING]
> **The project is not finished.** Heavy moments still drop well below 30 fps: on a build from December 22, a long
> shootout with many people close by averaged 21 fps. Some rendering bugs may remain, and the game can crash.

**No game is included, ever.** Not in this repository, not in any release, and there is no ready-made NRO. You bring
your own Xbox 360 discs and Title Update 27, and build the NRO on your own computer with one command
([docs/building-gtav.md](docs/building-gtav.md)). Everything made from your discs stays with you.

> [!WARNING]
> **Forking, mirroring or sharing builds?** Read [Keeping it clean](#keeping-it-clean-rules-for-forks-and-downstream-releases)
> first. The recompiled game code, the game's shaders and anything else made from the discs are **Rockstar Games'
> copyrighted work** and must never be in a repository, release, NRO, NSP, mirror or download link.

## Status

| Area | State |
| --- | --- |
| Story, free roam, driving | Playable; not every mission has been checked |
| Picture | Works, rain and snow included; some rendering problems may remain |
| Sound, saving | Work |
| Menus | The game's own; the port's settings are rows in its pause menu |
| Buttons | Switch button icons in hints and menus, a Switch on the controls screen; Nintendo or Xbox layout |
| Gyro, rumble | Aiming with motion while the game aims (ZL); HD rumble |
| Online | Not available (the online tabs are hidden) |

## Settings

In the pause menu, under Settings. The port's own rows are kept in `gtav_settings.ini` next to the NRO. They work at
once, except the two marked "after restart".

| Where | Row | What it does |
| --- | --- | --- |
| Graphics | Resolution (after restart) | How sharp the 3D picture is. Lower is faster. Handheld: 768x432, 896x504 (default), 1024x576, 1152x648 or 1280x720. Docked: 896x504, 1152x648, 1280x720 (default), 1600x900 or 1920x1080. The row shows the choices for how you play now, and each way keeps its own. The menus and the HUD are always sharp: 720p handheld, 1080p docked. |
| Graphics | Density | How many people and cars are on the streets: 50% (default), 80% or 100% (as on the Xbox 360). Fewer is faster. At 50% there are also no passing trains, boats and garbage trucks. |
| Graphics | Upscaling | How the 3D picture is stretched to the screen: Off (the softest), FSR Lite, FSR Full or MAKO (default). MAKO is sharp and costs about the same as FSR Lite; FSR Full costs a little more. |
| Graphics | Anti-aliasing | Smooths jagged edges: Off (the sharpest and fastest), FXAA (the game's own, as on the Xbox 360, the softest) or SMAA (default). SMAA keeps the picture sharper than FXAA and costs a little more. |
| Graphics | Full draw distance | Draws far objects and shadows as far as the Xbox 360 does. Off by default: shorter is faster. Cutscenes always have the full distance. |
| Graphics | World details | Full shadows and reflections, as on the Xbox 360. Off by default: lighter is faster. |
| Graphics | Frame generation (LSFG) | Adds a made-up frame after every real one, so 30 frames a second look like 60: Off (default), Performance or Quality. At stock clocks use Performance: Quality draws the motion better, but it is much heavier and meant for an overclocked console. Both need files you make yourself, see below. |
| Graphics | Frame rate | 30 (default), as on the Xbox 360, or up to 60. 60 is meant for an overclocked console: at stock clocks there is seldom room for more than 30. We checked it only in the Mac build, not on a console yet. With frame generation on it stays at 30: the made-up frames fill the rest. |
| Controls | Rumble strength | From none to full (default). It takes the place of the game's Vibration switch. |
| Controls | Gyro aiming, Gyro sensitivity | Aim by moving the console while the game aims (ZL). On by default. |
| Controls | Button layout (after restart) | Nintendo (default): the buttons go by their letters, so the Switch's A is the game's A. Xbox (Switch menus): by their places in gameplay, as on an Xbox 360 controller, while A confirms and B goes back in the menus and phone. Xbox: by their places everywhere, including the menus and phone (B confirms, A goes back). |
| Display | Radar size, Subtitle size | Normal (default), Large or Extra Large. |
| Display | Language | The game's language. The first start takes the console's language; after that the game keeps your choice. |

**Frame generation** comes from the PC program Lossless Scaling, and no part of it is included. You need your own copy
and the shader files made from its `Lossless.dll`. If you already have them in `config/lsfg/Cache/Deko3D` on the SD card
for another Switch port, there is nothing to do. To make them, install [Node.js](https://nodejs.org), download
[lsfgprep-bundle.js](https://github.com/lemasterxar5/blacklight_reswitch/blob/main/installer/wasm/lsfgprep-bundle.js) from
Blacklight ReSwitch, and run this in the repository's folder:

```bash
node tools/lsfg_prepare.mjs lsfgprep-bundle.js "/path/to/Lossless.dll" lsfg
```

Copy the two folders it makes in `lsfg`, `Performance` and `Quality`, to `config/lsfg/Cache/Deko3D` on the SD card.
Without them the game runs as usual. Frame generation looks best where the game holds 30, and the buttons answer a little
later. It rests while the pause menu is open and on loading screens. The fps overlay of Status Monitor counts the made-up
frames too.

**L + R + Minus** opens the port's own menu: the cheat menu and the achievements list. The cheat menu has the game's
cheat codes and a few more, refused during missions just as the game refuses its codes:

- **Teleport:** the heroes' houses (both of Franklin's), well-known places and the map marker; you arrive at the front
  door, facing it.
- **Character:** play as one of 75 other people (law and army, gangs, city people and special ones). The hero waits
  aside as he is, with his clothes and weapons, and comes back by itself before a mission, a save, an arrest or a
  death, or with "Back to the hero".

## Performance

Handheld, 896x504, 50% density, MAKO and SMAA (all the defaults), frame generation off, stock clocks (no overclock),
archives packed with zstd, started from the HOME menu icon, measured with the port's benchmark script (fixed places and a
fixed drive). The 1% low is the frame rate of the slowest 1% of frames.

| Place | Median fps | 1% low |
| --- | --- | --- |
| Legion Square, standing | 30 | 26 |
| Open country | 30 | 25 |
| A street at night | 30 | 26 |
| Driving through Los Santos | 30 | 23 |

Started from its own HOME menu icon, the game gets the Switch's fourth CPU core. How to make the icon is in
[docs/building-gtav.md](docs/building-gtav.md#the-home-menu-icon-recommended).

## Known problems

- Heavy moments drop well below 30 fps.
- Some rendering bugs may remain, and the game can crash.
- Not every mission has been played through.

## Building and installing

You need your own Xbox 360 discs of GTA V, Title Update 27 and [Docker](https://docs.docker.com/get-started/get-docker/).
Put the two disc images and the update in one folder and run one command.

Windows (PowerShell):

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 "D:\my game files"
```

Linux and macOS:

```bash
./build.sh "/path/to/my game files"
```

It checks your files, builds the game in 1 to 3 hours and makes the folder `out/sd/switch`: copy it to the root of your SD
card. If it stops, the same command goes on from where it was.

This command is new, and we have not run the whole of it on a fresh copy of the repository yet. If a step fails, please
[open an issue](https://github.com/LoLrD/gtav-nx/issues/new) with the last lines on your screen.

The whole guide, with the HOME menu icon and what to do when something goes wrong:
[docs/building-gtav.md](docs/building-gtav.md).

## DLC: the Collector's Edition

Copy the package file from your own Xbox 360 (`Content/0000000000000000/545408A7/00000002`) to
`sd:/switch/gtav-nx/dlc/` and start the game. Its weapons, cars and the Blimp appear in Story Mode. Tried only in the Mac
build so far.

## Bringing a save from the PC or the old port

To go on with a Story Mode save from the PC version (Legacy or Enhanced) or from an older PC-based Switch port, use the
[save converter](https://quatr3ll.github.io/gtav-recomp-save-converter/?target=switch) by quatr3ll
([source](https://github.com/quatr3ll/gtav-recomp-save-converter)). It works in the browser on your own computer. Back up
your profile folder on the SD card first. It is a separate project: please report its problems on its own page.

## Credits

- [gtav-recomp](https://github.com/andrewnakas/gtav-recomp) by Andrew Nakas: the recompilation this port started from. The
  fixes above 30 frames a second come from its work too, by Andrew Nakas, Akash Mondal and pm-rxtech.
- [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base) and
  [katamari-nx](https://github.com/ChanseyIsTheBest/katamari-nx): the base this port is built on, with the fixes and
  optimisations of the other Switch ports of Xbox 360 games. Its own documentation is in [docs/](docs/).
- [reNut](https://github.com/masterspike52/reNut): the Direct3D-level renderer.
- [ReXGlue](https://github.com/rexglue/rexglue-sdk): the recompiler and SDK.
- [MAKO Scaler](https://github.com/eugeniosegala/MAKO) by Eugenio Segala: the MAKO upscaling.
- [Blacklight ReSwitch](https://github.com/lemasterxar5/blacklight_reswitch) by lemasterxar5 and lsfg-deko3d by
  PalindromicBreadLoaf: frame generation on the Switch.
- [plume](https://github.com/renderbag/plume), [XenosRecomp](https://github.com/hedge-dev/XenosRecomp),
  [devkitPro](https://devkitpro.org) and deko3d.

## Keeping it clean: rules for forks and downstream releases

This project only works because it **never distributes Rockstar Games' or Microsoft's work**. Every player builds
their own copy from their own discs. If you fork this repository, mirror it or share builds with friends, the same
rules apply to you.

### Never distribute any of these

| What | Why it is Rockstar's or Microsoft's |
| --- | --- |
| Disc images (ISO), extracted disc folders, `default.xex` / `default.xexp`, `.rpf` archives, install packages | the game itself |
| Title updates (`tu00000009_00000000`, `update.rpf`), or links to sites that host them | the game's executable and data |
| Extracted assets: models, textures, audio, maps, scripts, text | the game's data |
| **The generated C++** (`app/generated/`, the files the code generator writes) | a mechanical translation of the game's code is still the game's code |
| **The NRO or an NSP**, or any other binary with the game linked in | compiled game code |
| **Game shaders in any form**: the originals, HLSL, SPIR-V, GLSL, DKSH, shader packages and caches | translated game code |
| Your game folder on the SD card, saves, memory dumps, GPU captures and logs that contain game memory | game data |

### Rules for working on the code

- **Never use the leaked Rockstar source code**, not even for names, comments or structure. Work only from your own
  analysis of your own copy of the game.
- Don't commit anything game-derived, even for a moment. Git history is permanent, and a deleted file stays
  downloadable from old commits.
- Function addresses, sizes and hook names are your own analysis and are fine. Code copied from the game is not,
  including code pasted from a disassembly or from the generated C++.

### Why this matters

- **The GPL can't help you here.** The GNU GPL covers *our* code. It gives no rights to Rockstar's or Microsoft's
  work, because nobody here owns it. Sharing a build with the game inside is copyright infringement by whoever shares
  it, whatever license file sits next to it.
- **Recompiling isn't a clean room.** The recompiler's output is the game's code in another form. You may make it from
  a copy you own; you may not hand it to someone else.
- **One bad mirror can end the project for everyone.** A takedown aimed at a build with game content can take this
  repository with it.

If you find game content in this repository or in a fork that links here, please open an issue (without attaching the
content) so it can be removed.

## License and legal

This project is free software under the **GNU GPL, version 3 or later** (`LICENSE`). Bundled third-party components
keep their own licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

No Rockstar Games or Microsoft code, data, shaders or title-update files are in this repository, and the project never
used leaked source code. What you make from your own discs is for you alone: don't share your game folder or your
NRO.

Grand Theft Auto V is a trademark of Take-Two Interactive Software. This project is not affiliated with or endorsed by
Rockstar Games, Take-Two Interactive, Microsoft or Nintendo.
