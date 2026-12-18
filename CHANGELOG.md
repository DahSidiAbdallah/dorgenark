# Changelog

## 0.6.0 (beta)

Orb people on the maps, Travel that says why it waits, switches for the
control guide, a bug watchdog and many fixes.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.6.0.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update from 0.5.x

From 0.5.2, double-click `Update.bat` in your game folder: it downloads this
release. From 0.5.0 or 0.5.1, download **Dorgenark-0.6.0.zip** below and
drop it onto `Update.bat`. It rebuilds only what changed. Your saves and
settings stay. With [RecompLauncher](https://recomplauncher.com), the
launcher updates it.

### New

- People who can give you an orb show on the minimap, the full map and the
  Teleport map. They leave every map once you have their reward: the Info
  Edge memo (blue orbs) or the factory blueprint hint (orange orbs). Load
  an earlier save and they come back.
- The maps keep the people, orbs, chests and "?" circles of every district
  you have visited, and show them from any other district, the Teleport
  page and the main menu's map.
- Every red "?" circle the game shows is on the maps, quests' too, not only
  quarries'. A quarry's "?" leaves once its beast is beaten.
- When Travel (R1 at a transporter) has to wait for the story, your
  companions say why: visit the helm first, stay on this planet, or the
  course is already set. There are lines for all 40 story moments, in each
  character's voice, and none of them tells what comes later.
- Control Guide: Explore and Control Guide: Battle (View page) hide the
  list of buttons in the top right corner. The minimap, the compass and the
  rest stay. Both are on by default.
- Bug watchdog (System, on by default): while you play, it writes anything
  that looks wrong (items, Zehn, a person marked twice on the minimap,
  stutters, frame-rate dips) to `build\watchdog-report.txt`, with where you
  were. F5 adds a glitch mark and a screenshot. It only reads the game.
- `orb-status.txt`, beside your memory card: one line for each orb person
  you have seen, with their orbs, whether you have the reward and which map
  shows them.

### Improved

- Finding every transporter on a planet shows its reward (the Zehn, and the
  people and orbs on that planet's maps) in the game's own message box.
- Revelation Flow: an item kept only in the Item Storage can be placed even
  with a full bag, and the picker says "from storage" next to it.
- Exchange Points' "Press X button" shows your controller's button instead
  of the PlayStation cross.
- A shoulder button bound to a face button's action (or the other way
  round) is shown as a key with its name, not the wrong symbol.
- With fast travel off, the full map still has the quarries' line.

### Fixed

- A shopkeeper or another person shown twice on the minimap.
- A beaten quarry's "?" staying on the maps when you beat it from another
  part of the map, and a district losing its "?" circles or all its marks.
- The Teleport page's nearest transporter taken from another area's list.
- Items Never Run Out: throwing an item away, moving a stack or the story
  taking an item no longer makes extra stacks.
- Moving an item onto a stack that is already full no longer fails.
- Experience and money scaling sometimes skipped after a battle.
- A follower's sprint speed carried into battle.
- Lock-on: a target the new marker can't follow keeps the game's marker.
- Autosave at transporters now works right after the first manual save,
  without a restart. If the PC saves can't start fully, autosave turns off
  instead of writing into File 1.
- Start + Select now opens the settings menu on an Xbox controller.
- RetroAchievements are checked once a frame, and not while paused.
- A newer texture pack's map marker dropped by an older pack.

### For developers

- Strict compiler warnings for Dorgenark's own code, and 148 feature tests
  that run without the game (`run-tests.bat`), on every pull request on
  Linux and Windows.
- `setup.py story-texts`, `orb-people` and `orb-rewards` write what the
  game's files say about the story recaps, the orb people and their
  rewards, from your extracted disc (read only).
- New log lines and switches for finding bugs (`[lips]`, `[orbs]`,
  `[story]`, `RG_ARCHIVE_LOG`, `RG_PROMPT_SAMPLES`), listed in
  [DEVELOPMENT.md](docs/DEVELOPMENT.md).

### Known issues

- Dorban, one of the two orange orb people, couldn't be checked in the game
  yet: at the story point tested, the game doesn't place him in Salgin.
- Kisala's mouth sometimes stays still for a few seconds during a cutscene
  line. Still being looked into.
- Some areas run slowly, especially at 5x resolution and above.
- The game hasn't been tested from start to finish yet.
- Roaming Battles is experimental and off by default.

## 0.5.2 (beta)

Fixes a false virus alarm. The game itself is the same as 0.5.1.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.5.2.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update from 0.5.0 or 0.5.1

1. Download **Dorgenark-0.5.2.zip** below.
2. Drop it onto `Update.bat` in your game folder.

It rebuilds only what changed. Your saves and settings stay. Double-clicking
`Update.bat` works again from this version on. With
[RecompLauncher](https://recomplauncher.com), the launcher updates it.

### Fixed

- Some antivirus programs flagged `Update.bat` because it ran a copy of
  itself from the temp folder. It no longer makes that copy.
- `Update.bat` always said there was nothing to update.

## 0.5.1 (beta)

RecompLauncher support. The game itself is the same as 0.5.0.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.5.1.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update from 0.5.0

Run `Update.bat` in your game folder. It downloads this release and
rebuilds only what changed. Your saves and settings stay.

### New

- Install and play it with [RecompLauncher](https://recomplauncher.com): it
  asks for your `.iso`, builds the game the same way, and keeps it up to
  date. Full Screen, Widescreen, Resolution, 60 FPS and VSync can be set
  from the launcher.
- Started from RecompLauncher, the game doesn't look for updates itself and
  `Update.bat` leaves the copy alone: the launcher updates it.

## 0.5.0 (beta)

First release of Dorgenark, based on
[Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp)
by victor-takai.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.5.0.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### New

- Fast travel between transporters
- Redesigned maps and minimap, with new icons
- Quarry locations on the map, and bounty locations in the Hunting Record
- Sprinting and smoother movement
- Faster attacks and two new combo moves
- Improved lock-on
- Shoot in the middle of a sword combo
- Factory Autobuild
- Alchemax Almanac, which shows what your weapons can be fused into
- Easier Insector catching and raising
- Save anywhere, autosave at transporters and fast-forward
- Bestiary and RetroAchievements
- Controller vibration
- Japanese Director's Cut battle changes, as options (requires the Japanese
  Director's Cut disc)
- French, German, Spanish and Italian text (experimental, requires the
  European disc)
- New settings menu (F1, Esc or Start + Select)
- New pages in the Help menu for the added features
- `Make-Portable.bat` to copy the game to another PC

### Known issues

- Some areas run slowly, especially at 5x resolution and above.
- The game hasn't been tested from start to finish yet.
- Roaming Battles is experimental and off by default.

## 0.2.0 (pre-release)

`Update.bat`, the Japanese voices (undub), texture packs, the F1 menu with
only a controller, and new game options. No game data is included.

**Requires:** Windows 10/11 (64-bit), about 16 GB free, and your own image
of Rogue Galaxy (USA, SCUS-97490).

### Install

1. Download **RogueGalaxy-0.2.0.zip** (not "Source code").
2. Extract it to a short folder, such as `C:\RogueGalaxy`.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

### Update from 0.1.0

0.1.0 has no `Update.bat`, so this once by hand: extract the zip where your
game folder is, so that its `RogueGalaxy` folder merges into yours (let
Windows replace the files), then run `Install.bat` again. It does not ask
for the disc image, and your saves (`disc\mc0`) and settings stay. From
0.2.0 on, `Update.bat` does it
([INSTALL.md](docs/INSTALL.md#update)).

### New

- `Update.bat`: brings an installed folder to the newest release and rebuilds
  only what changed, a few minutes in most cases. A rebuild also no longer
  redoes the compiled 3D programs when nothing changed (every rebuild used
  to spend ten minutes on them).
- Undub: the Japanese voices and movies from your own Japanese Director's Cut disc
  (F1 > Settings > Language, from the next start). Run `Install-Undub.bat` first
  and pick the disc image. The text stays English.
- With an Xbox controller, the game's text shows its buttons (A, B, X, Y,
  LB, RB, LT, RT) instead of the PlayStation's (Game > Controller's
  buttons, on by default).
- The game says when a newer version is out, and the menu's About window
  links to it (Game > Check for new versions, on by default).
- Above 1x, the letters of the dialogue, menus and story are traced into
  smooth outlines and drawn at the internal resolution, with a round black
  border or a solid shadow, instead of enlarged as blocks; the Xbox
  buttons in the text and the ® are drawn sharp too (Game > Sharp
  letters, on by default).
- A 3D program the game uses later in Salgin is compiled: it ran on the
  slow path every frame, and the walk there was choppy.
- The field's minimap and compass can be made smaller (Game > Minimap
  size, Compass size, 50% to 100%).
- Weapons can grow faster in battle (Game > Weapon growth, up to 1000%).
- The loading screen's "Press X" shows the Xbox controller's A too.
- Save anywhere: in the field, R1 + Triangle opens the transporter's menu
  (Game > Save anywhere, off by default). Such a save loads at the area's
  transporter.
- Texture packs: above 1x, the 2D art (icons, window pieces, menu
  pictures) can be drawn from larger versions in packs under
  `textures\packs` (folders or zips of PNG or DDS files), each with a switch
  in the menu (F1 > Settings > Textures). The game ships none; the format is
  in [docs/TEXTURE_PACKS.md](docs/TEXTURE_PACKS.md), and
  `debug\RogueGalaxy-collect.bat` collects what a pack can replace from your
  own play.
  A pack made for PCSX2 (`TEX0HASH-CLUTHASH-BITS.dds`) works too, at 1x as
  well, and replaces scenery and character textures; the menus, portraits
  and icons stay as the game draws them. Its pictures stay compressed on the
  GPU, a quarter of the memory.
- The free camera no longer lets a button pressed to move it reach a scene
  waiting for one, and gives the controller back at once when turned off.
- Full bag to storage: an item found when the bag is full goes to the
  transporter's item storage instead of the overflow, or of being lost
  (Game > Full bag to storage).
- Item limit 99: every item that stacks can be carried up to 99 in the bag
  (Game > Item limit 99).
- A seventh bag page: 280 items instead of 240 (Game > Seventh bag page,
  from the next start). Saves made with it still load without it.
- The free camera no longer leaves the game stuck at the battle's "escape?"
  question (a hit can push the leader out of the battle's area while the
  camera flies): the question turns it off, and it can be answered.
- Faster at high internal resolutions: blended draws take one pass instead
  of two where the graphics card allows it, and blurs and draws from
  upscaled pictures cost the graphics card less.
- A Native renderer switch (Game > Native renderer, off by default): the
  work on drawing the game with the PC's renderer goes behind it. It
  changes nothing yet.
- The F1 menu works with only a controller: A (✕) goes into a page and B
  (○) comes back, one level at a time and at last to the game; Y (△)
  reaches the menu bar, L1 and R1 turn the pages, the right stick scrolls.
  A strip along the bottom names the buttons for where the cursor is.
  "Quit game", at the end of the page list, asks first. On Controls, X (▢)
  clears a binding, and holding B cancels one being set.
- F1 sometimes paused the game without showing the menu.
- When the sound driver stops (the black screen of
  [#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17)),
  the log says where and why, and no longer fills with the same line.

### Known issues

- Only the USA version is supported.
- It has not been played from start to finish; most of the testing covers
  the early game.
- The heaviest scenes can dip to 50 fps. After the boss at the end of
  Juraika, the frame rate halves at high internal resolutions (about 30 fps
  at 4x).
- A black screen after that boss was reported once
  ([#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17)) and
  has not been seen again. If it happens to you, the log
  (`build\last-run.log`) helps.
- In widescreen, menus and text are stretched.
- The Steam Deck, through Proton, is prepared but untested.
- An antivirus may block the compiler during the install: restore it and
  run `Install.bat` again.

## 0.1.0 (pre-release)

First release: the source plus an installer that builds the game on your PC
from your own disc image. No game data is included.

**Requires:** Windows 10/11 (64-bit), about 16 GB free, and your own image
of Rogue Galaxy (USA, SCUS-97490).

### Install

1. Download **RogueGalaxy-0.1.0.zip** (not "Source code").
2. Extract it to a short folder, such as `C:\RogueGalaxy`.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

### Highlights

- 60 fps, or the original 30
- Widescreen, up to 32:9
- Up to 8x internal resolution
- In-game menu (F1): graphics, sound, controls
- Game options: camera, field of view, draw distance, instant text,
  encounter rate, experience, money, item drops, shop prices and more

### Known issues

- Only the USA version is supported.
- The heaviest scenes can dip to 50 fps.
- In widescreen, menus and text are stretched.
- An antivirus may block the compiler during the install: restore it and
  run `Install.bat` again.
