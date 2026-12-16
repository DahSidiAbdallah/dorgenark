<p align="center"><img src="docs/logo.png" width="180" alt="Dorgenark"></p>

<p align="center"><a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

# Dorgenark

Dorgenark is an unofficial PC port of **Rogue Galaxy**, the PlayStation 2 RPG
by Level-5. It's a static recompilation, so the game runs natively on Windows
without an emulator.

It is based on
[Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp)
by victor-takai.

**This project does not include any game files.** You need your own copy of
the USA version (SCUS-97490) to play.

> **This is a beta.** Performance still needs work and you may run into bugs.

## Features

### New in Dorgenark

**Exploration**
- Fast travel between transporters, straight from the map
- Redesigned maps and minimap, with new icons
- People and orbs you've found stay marked on the maps
- Quarry locations on the map
- Sprinting, smoother turning and a better jump
- Autosave at transporters, and save anywhere

**Combat**
- Faster attacks and recovery
- New combo moves: a dash-in attack and a heavy finisher
- Shoot in the middle of a sword combo
- Better lock-on, which moves to the next enemy after a kill
- Skip the long ability scenes
- Controller vibration

**Side content**
- Factory Autobuild: pick a plan and the whole factory is set up for you
- Alchemax Almanac: see what your weapons can be fused into before you do it
- Bounty locations in the Hunting Record
- Easier Insector catching and raising
- Use items from storage directly in the Revelation Flow

**Quality of life**
- Fast-forward
- Xbox, PlayStation and keyboard button prompts
- Bestiary with enemy drops
- RetroAchievements
- Many more options for battles, controls and display
- New Help pages that explain all of this in the game

### From the original project

- 60 FPS, widescreen and up to 8x internal resolution
- [Texture pack](docs/TEXTURE_PACKS.md) support, including PCSX2 packs
- Japanese voices (requires the Japanese disc)
- Japanese Director's Cut battle changes (requires the Japanese disc)
- French, German, Spanish and Italian text (requires the European disc)
- Instant text and bigger item limits
- Adjustable encounter rate, EXP, money and item drops

Most of these can be changed or turned off in the settings. See the
[full list of options](docs/OPTIONS.md).

## Known issues

- Some areas run slowly, especially at 5x resolution and above. Lowering the
  resolution helps.
- The game hasn't been tested from start to finish yet. Save often and use
  more than one slot.
- Roaming Battles and the French, German, Spanish and Italian texts are
  experimental.

If you find a bug, please
[open an issue](https://github.com/DahSidiAbdallah/dorgenark/issues). Say where
it happened and what you were doing, and attach `build\last-run.log` (or
`install.log` if the install failed).

## Install (Windows)

You need:

- Windows 10 or 11 (64-bit)
- About 16 GB of free space
- An internet connection
- Your own `.iso` of Rogue Galaxy (USA)

Then:

1. Download `Dorgenark-<version>.zip` from the
   [releases page](https://github.com/DahSidiAbdallah/dorgenark/releases).
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

To update, run `Update.bat`. To copy the game to another PC, run
`Make-Portable.bat`.

Or install it with [RecompLauncher](https://recomplauncher.com): it asks for
your `.iso`, builds the game the same way, and keeps it up to date.

The [install guide](docs/INSTALL.md) covers everything else, including
Japanese voices and moving your saves from PCSX2.

## Controls

| Controller | Keyboard |
|---|---|
| Left stick | W A S D |
| Right stick | I J K L |
| D-pad | Arrow keys |
| ✕ / ○ / ▢ / △ | X or Space / C or Backspace / Z / V |
| L1 / R1 / L2 / R2 | Q / E / Left Shift / Right Shift |
| L3 / R3 | R / F |
| Start / Select | Enter / Tab |
| Start + Select: settings | F1 or Esc |

F11 switches to full screen and F12 takes a screenshot. All controls can be
changed in the settings.

## Contributing

Contributions are welcome, whether it's code, bug reports or testing on
different PCs. See [CONTRIBUTING.md](CONTRIBUTING.md) to get started.

## Documentation

- [Install guide](docs/INSTALL.md)
- [Options](docs/OPTIONS.md)
- [Changelog](CHANGELOG.md)
- [How it works](docs/HOW-IT-WORKS.md)
- [Building from source](docs/BUILDING.md)

## Legal

This is a fan project. It is not affiliated with or endorsed by Sony or
Level-5, and it contains no game files. Rogue Galaxy is a trademark of Sony
Interactive Entertainment.

## Credits

- [Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp)
  by victor-takai, the project this one is based on.
- The Deck Galaxy fork, for several fixes and features.
- [PS2Recomp](https://github.com/ran-j/PS2Recomp) by ran-j, and the
  [fork](https://github.com/Sinan-Karakaya/PS2Recomp) by Sinan Karakaya.
- [DQ8-Recompiled](https://github.com/Sinan-Karakaya/DQ8-Recompiled) by Sinan
  Karakaya, the reference for MWo3 overlays on PS2Recomp, and the source of
  the SDL3 GPU GS backend and the in-game menu in `thirdparty/dq8-gfx`.
- [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut (MIT), which
  the menu is drawn with, and its Roboto Medium font (Apache 2.0).
- [RGDecomp](https://github.com/Dorgengoa/RGDecomp) (CC0), the function maps
  and names for this build (`config/SCUS_974.90/functions_*.csv` derive from
  it).
- [Redump](http://redump.org/disc/6567/) and [PCSX2](https://github.com/PCSX2/pcsx2)
  (GameDB, patches) for disc and hardware notes.

## License

GPL-3.0, the same as PS2Recomp, which the built executable links. See
[`LICENSE`](LICENSE).
