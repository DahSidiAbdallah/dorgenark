<p align="center"><img src="docs/logo.png" width="180" alt="Dorgenark"></p>

# Dorgenark

Built on [Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp), by victor-takai.

**Rogue Galaxy** (Level-5 / SCE, PlayStation 2) as a native Windows game, with
smoother play, 3D maps and a lot of small comforts the original never had.

It is a static recompilation of the USA release (SCUS-97490)
([how it works](docs/HOW-IT-WORKS.md)). You build it from your own disc image;
**nothing of the game is included here**.

<p align="center">
  <img src="docs/images/salgin-plaza.jpg" width="49%" alt="Salgin in widescreen">
  <img src="docs/images/battle.jpg" width="49%" alt="A battle in Salgin">
  <img src="docs/images/menu-game.jpg" width="49%" alt="The launcher">
  <img src="docs/images/map.jpg" width="49%" alt="The 3D map">
</p>

> **0.5.0 is a beta.** The game plays, but it is not finished: performance is
> still being worked on, and some features are experimental. See
> [what to expect](#what-to-expect).

## What it adds

**Picture and sound**
- 60 fps, real widescreen, up to 8x resolution
- [Texture packs](docs/TEXTURE_PACKS.md), PCSX2's included
- Japanese voices and movies, from your own Japanese disc

**Maps and travel**
- Maps drawn in 3D, with new icons and clear stairs and doors
- Fast travel between transporters, from the map
- Quarry targets marked on the maps, and every hunting bounty's locations in
  the Hunting Record

**Moving and fighting**
- Sprinting, smooth turning, instant starts and stops
- New combo moves: a dash-in and a heavy finisher
- A red lock-on ring, and the lock moves on after a kill
- Controller vibration

**Comfort**
- A launcher in the game's own menu look, over the running game
- Save anywhere, fast-forward, instant text, skippable long scenes
- Factory Autobuild, and easier insect catching and care
- Pages in the game's own Help menu explaining what is new
- RetroAchievements

Almost all of it can be turned off, and the numbers (experience, money,
encounters and so on) can be set to taste: [every option](docs/OPTIONS.md).

## What to expect

This is a beta (0.5.0). Please know before you install:

- **Performance is not where it should be yet.** High resolutions (5x and up)
  need a strong graphics card, and some places still slow down. Lower the
  resolution first if it stutters.
- **It has not been tested from start to finish.** Most testing covers the
  early game. Save often, in more than one slot, and back up `disc\mc0` now
  and then.
- **Experimental**: Roaming Battles (off by default), the European texts, and
  the Japanese Director's Cut battle options.
- **Only the USA disc** (SCUS-97490) works.
- **Windows only.** Other systems have not been tested.

The full list of known problems is in the [CHANGELOG](CHANGELOG.md#known-issues).

## Found a problem?

Open an [issue](https://github.com/DahSidiAbdallah/dorgenark/issues) and say:

1. where you were and what you were doing,
2. what happened, with a screenshot if it shows (F12 takes one),
3. your graphics card and the resolution you play at.

Attach `build\last-run.log` (`build\last-run.prev.log` if you have started the
game again since), or `install.log` if the install failed. Please never attach
the disc image or files from the `disc` folder.

## Install (Windows)

You need Windows 10 or 11 (64-bit), about 16 GB free, an internet
connection and your own uncompressed `.iso` of Rogue Galaxy USA
(SCUS-97490).

1. Download `Dorgenark-<version>.zip` from the [releases](https://github.com/DahSidiAbdallah/dorgenark/releases)
   page (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Double-click `Install.bat` and choose your disc image.
4. Wait about 20 minutes on a fast PC, up to an hour on a slower one.
5. Play with `Dorgenark.exe`.

To update later, double-click `Update.bat`. To carry the game to another PC,
double-click `Make-Portable.bat` once it is installed. The copy holds your
disc's files, so keep it for yourself.

The full guide, with the undub, the European texts, updating, saves from
PCSX2 and uninstalling, is in [docs/INSTALL.md](docs/INSTALL.md).

## Controls

Keyboard or gamepad (PlayStation layout).

| Pad | Keyboard |
|---|---|
| Left stick | W A S D |
| D-pad | Arrow keys |
| ✕ / ○ / ▢ / △ | X or Space / C or Backspace / Z / V |
| L1 / R1 / L2 / R2 | Q / E / Left Shift / Right Shift |
| L3 / R3 | R / F |
| Start / Select | Enter / Tab |
| Right stick | I J K L |

F11 or Alt+Enter toggles fullscreen. F12 takes a screenshot.

### The launcher

**F1**, **Esc**, or **Start + Select** together on a controller shows and hides
it, drawn over the game in the game's own menu look; the game keeps running
behind it. Its pages hold the same settings as the game's own Settings screen
(System > Settings, or Options on the title): a change in one shows in the
other. Every option: [docs/OPTIONS.md](docs/OPTIONS.md).

## More

Every page, by who it is for: [docs/README.md](docs/README.md). The main
ones:

- [docs/INSTALL.md](docs/INSTALL.md): installing, the undub, the European
  texts, updating
- [CHANGELOG.md](CHANGELOG.md): each release, and its known issues
- [docs/OPTIONS.md](docs/OPTIONS.md): every option
- [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md): the project in plain words
- [docs/STATUS.md](docs/STATUS.md): where things stand, and the work log
- [docs/BUILDING.md](docs/BUILDING.md): building by hand
- [docs/HOOKS.md](docs/HOOKS.md): changing the game's behaviour

## Legal

This is a fan project, not affiliated with Sony or Level-5. Rogue Galaxy is a
trademark of Sony Interactive Entertainment. You must own the game. No game data, BIOS or disc-derived files are part of
this repository: `disc/` and disc images are gitignored and must never be
committed.

## Credits

- [Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp)
  by victor-takai: the port this one is built on. Its whole history is kept
  here.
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
