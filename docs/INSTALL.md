# Installing and updating

Everything about getting the game on your PC and keeping it up to date. The
short version is on the [README](../README.md#install-windows).

- [Install (Windows)](#install-windows)
- [Undub (optional)](#undub-optional)
- [European texts (optional)](#european-texts-optional)
- [Update](#update)
- [A portable copy](#a-portable-copy)
- [Saves from PCSX2](#saves-from-pcsx2)
- [Uninstall](#uninstall)

## Install (Windows)

You need:

- Windows 10 or 11 (64-bit), about 16 GB free and an internet connection
- Your own image of Rogue Galaxy USA (SCUS-97490). It must be an
  uncompressed `.iso`, as Redump's (6,967,721,984 bytes); turn a `.chd` or
  `.cso` back into an `.iso` first. Which images work: [DISC.md](DISC.md).

Then:

1. Download `Dorgenark-<version>.zip` from the
   [releases](https://github.com/DahSidiAbdallah/dorgenark/releases)
   page (not "Source code").
2. Extract it where you like, such as `C:\` or `D:\Games`. You get a
   `Dorgenark` folder, your game folder. Spaces and accents in its path are
   fine; OneDrive and network folders are not.
3. Open `Install or Update.exe`, choose your disc image (or drop it onto the
   window) and press Install. Windows may say it does not know this program:
   it is not signed. "More info", then "Run anyway" opens it. Or drop the
   `.iso` onto `Install.bat`, which does the same in a text window.
4. Wait about 20 minutes on a fast PC, up to an hour on a slower one. It
   downloads the build tools (about 300 MB) into the folder, extracts the
   disc and builds the game. Nothing is installed in Windows.
5. Press Play, or start `Dorgenark.exe`.

If it stops, the window says why and Try Again continues where it stopped;
`install.log` has the details. If an antivirus removes the compiler, restore it
and try again.

## Undub (optional)

The Japanese voices and movies. You need your own image of the Japanese
Director's Cut (SCPS-17013).

1. After installing, open `Install or Update.exe`, go to Extras and add the
   Japanese Voices from that image (or drop it onto `Install-Undub.bat`). It
   copies about 3 GB of voices and movies
   into the folder.
2. Turn the undub on in
   [F1 > Settings > Language](OPTIONS.md#language).
3. Start the game again.

The text stays in its language: English, or one of the
[European texts](#european-texts-optional) with the Japanese voices.

## European texts (optional)

The text in French, German, Spanish or Italian. You need your own image of
the European disc (SCES-54552).

1. After installing, open `Install or Update.exe`, go to Extras and add the
   European Texts from that image (or drop it onto `Install-European.bat`). It
   builds the four languages' texts,
   about 320 MB, into the folder in a minute.
2. Pick the language in
   [F1 > Settings > Language > Text](OPTIONS.md#language).
3. Start the game again.

The voices stay as they are (English, or Japanese with the undub).

It is experimental: played in Spanish and tested in all four languages up to
the first scenes, but the rest of the story has not been seen in them yet. If
something looks wrong (text, a menu, the picture), open an
issue with a
screenshot and the game's log. Picking English again brings the game back as
it was.

The same step reads what the Director's Cut changed in battles, which the
US release did not get: smaller groups of enemies, more money, some enemies
weaker and others stronger, and that release's enemy attacks and AI. Three
options in F1 > Settings > Game turn it on, each part on its own:
[Director's Cut balance, enemy behavior and party AI](OPTIONS.md#game-options).
The voices can stay English.

## Update

The game tells you at start when a new version is out. In the game, F1 >
System > About has the button that installs it: save, close the game, and the
update does the rest in the same folder. Nothing updates without you asking.

`Install or Update.exe` does the same outside the game and shows what is new.
It downloads the newest release, replaces only the files that changed and
rebuilds what depends on them.
That takes a few minutes, or about as long as the first install when the
new version changes how the game's code is translated. The build tools
stay unless the new version needs newer ones.

What is kept: your disc, saves (`disc\mc0`), settings
(`%APPDATA%\Dorgenark`), textures, the undub's files
(`disc\JA`) and the European texts (`disc\EU`). `update.log` and
`install.log` say what happened. An update that was stopped goes on the next time.

Coming from 0.8.1 or older, update once with `Update.bat`: the window arrives
with the new version.

A zip downloaded by hand from the
[releases](https://github.com/DahSidiAbdallah/dorgenark/releases)
page can be dropped onto `Update.bat` instead.

### Into a new folder

This works too, but the tools are downloaded, the disc extracted and
everything built again, as the first time. Copy `disc\mc0` (and `disc\mc1`)
from the old folder to keep your saves, `disc\JA` to keep the undub and
`disc\EU` to keep the European texts.

## A portable copy

"Copy for Another PC" in `Install or Update.exe` (Extras), or `Make-Portable.bat`,
copies the built game, with your disc's files, into a new
folder (`Dorgenark-Portable`, beside the game folder) that plays on another PC
without installing. It needs about 7 GB. It holds the game's own files, so it
is for you alone: do not share it.

## Saves from PCSX2

The memory card, `disc\mc0`, has the same layout as a PCSX2 folder memory
card, so saves copy over as they are.

1. In PCSX2's memory card settings, convert your card to a folder card
   (keep the original).
2. Back up `disc\mc0`: a save with the same folder name replaces the one in
   that slot.
3. Copy the card's `BASCUS-97490LV5RG_xx` folders, one per Rogue Galaxy
   save, into `disc\mc0`.

Only saves from the USA release work (their folders start with
`BASCUS-97490`).

## Uninstall

Delete the game folder (your saves are in `disc\mc0`) and
`%APPDATA%\Dorgenark`, which holds the settings and
screenshots.
