<p align="center"><img src="docs/logo.png" width="420" alt="Dorgenark"></p>

<p align="center"><a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
&nbsp;
<a href="https://quiverlauncher.com/apps/rogue-galaxy-dorgenark"><img alt="Available on Quiver" src="https://quiverlauncher.com/badges/available-on-quiver.png" height="48"></a></p>

<h1 align="center">Dorgenark</h1>

<p align="center"><b>Rogue Galaxy, remastered to play like a modern game. Runs natively on Windows, without an emulator.</b></p>

<p align="center">
<a href="https://dorgenark.dahmedvall95.workers.dev"><b>Website</b></a> |
<a href="https://github.com/DahSidiAbdallah/dorgenark/releases"><b>Download</b></a> |
<a href="https://github.com/DahSidiAbdallah/dorgenark/discussions"><b>Discussions</b></a> |
<a href="#features">Features</a> |
<a href="#install-windows">Install and play</a> |
<a href="#controls">Controls</a> |
<a href="docs/OPTIONS.md">Options</a> |
<a href="#known-issues">Help</a> |
<a href="#contributing">Contributing</a> |
<a href="#credits">License + Credits</a>
</p>

Dorgenark is an unofficial remaster of **Rogue Galaxy**, the PlayStation 2 RPG
by Level-5. The story, the characters and the dialogue are the ones you
remember. What changes is how it plays: smoother movement, a camera you control,
quicker battles, clearer maps and much less time lost in menus. New effects can
make its worlds feel fuller too.

It's a static recompilation: the game's own code is turned into a Windows
program, **on your PC, from your own copy of the game**.

**Prefer the original?** Set **Play Style** to Classic. The maps, camera,
controls and battles go back to the PS2 game's, and every added effect is off.
You can also turn each change on or off by itself.

Dorgenark is based on
[Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp)
by victor-takai.

> [!IMPORTANT]
> This project **does not include any game files**, and it does not explain how
> to get them. You need your own copy of the USA version (SCUS-97490).

> [!NOTE]
> This is a beta. Performance still needs work and you may run into bugs.
> Settings marked experimental are new and can be turned off.

## Features

### What the remaster changes

**Exploring**
- Sprint, turn smoothly and jump without the floaty feel
- A camera that stays where you point it, even while sprinting, and can look up
  from the ground
- Redesigned maps and minimap, with doors, stairs, chests, shops and people
- An arrow and a distance to where the story goes next
- People and orbs you've found stay marked on the maps
- Autosave at transporters, and save anywhere if you turn it on

**Battles**
- Attacks start and recover faster, and you can move out of them sooner
- New combo moves: a dash-in attack and a heavy finisher
- Shoot in the middle of a sword combo, with guns that reload quickly
- Lock-on moves to the next enemy after a kill
- Give your allies orders without opening a menu, and they look for a way
  through enemy shields
- Skip the long ability scenes, if you want to
- Controller vibration

**Less busywork**
- Mark many items at once and send them to storage
- Go straight to your strongest equipment
- Factory Autobuild: pick a plan and the whole factory is set up for you
- Alchemax Almanac: see what your weapons can be fused into before you do it
- Bounty locations in the Hunting Record, and quarries on the map
- Easier Insector catching and raising
- Use items from storage directly in the Revelation Flow

**Graphics**
- Real sun shadows from people, monsters, buildings and trees, and light shafts
  (experimental, off until you turn them on)
- Reflections in water and on metal, and soft light (experimental)
- Soft shade in corners, smooth edges and sharpening
- A fuller world (experimental): grass and ivy that move,
  depth in stone and wood, rounder people and things, finer water, drifting
  clouds, and lamps and fires that light whoever stands near
- Something small of its own in every region and dungeon, such as steam,
  fireflies, embers or petals (experimental)
- Motion blur, from low to high or off (experimental)
- Quality presets for slower and faster PCs

**Comfort**
- Xbox, PlayStation and keyboard button prompts
- Button lists and hints on screen, which you can hide
- Mouse control
- Fast-forward
- Bestiary with enemy drops
- RetroAchievements
- New Help pages that explain all of this in the game

### From the original project

- 60 FPS, widescreen and up to 8x internal resolution
- [Texture pack](docs/TEXTURE_PACKS.md) support, including PCSX2 packs
- Japanese voices (requires the Japanese disc)
- Japanese Director's Cut battle changes (requires the Japanese disc)
- French, German, Spanish and Italian text (requires the European disc)
- Instant text and bigger item limits
- Adjustable encounter rate, EXP, money and item drops

### Make it yours

Open the settings with Start + Select, F1 or Esc. On the **Remaster** page:

- **Play Style** switches between Modern and Classic in one go. Going back to
  Modern restores your own settings.
- The maps, the camera, sprinting, the markers, the button hints and more have
  their own switches.

The other pages cover the picture, sound, controls, battles and difficulty. See
the [full list of options](docs/OPTIONS.md).

## Known issues

- Some areas run slowly, especially at 5x resolution and above. Lowering the
  resolution helps.
- The game hasn't been tested from start to finish yet. Save often and use
  more than one slot.
- The light effects and the fuller world are experimental and start off. Turn
  them on one by one in Settings > Graphics, or all at once with Quality on High.
- Native Renderer is on by default and hasn't been tried on an AMD card yet. If
  the picture looks wrong, turn it off in Settings > Graphics and restart.
- Roaming Battles and the French, German, Spanish and Italian texts are
  experimental.

If you find a bug, please
[open an issue](https://github.com/DahSidiAbdallah/dorgenark/issues). Say where
it happened and what you were doing, and attach `build\last-run.log` (or
`install.log` if the install failed).

For questions, ideas or to share how it runs on your PC, head to
[Discussions](https://github.com/DahSidiAbdallah/dorgenark/discussions).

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
3. Open `Install or Update.exe`, choose your `.iso` and press Install.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Press Play, or run `Dorgenark.exe`.

The game tells you when a new version is out and can install it for you, in the
same folder. `Install or Update.exe` does it too, and it can also copy the game
to another PC.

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
