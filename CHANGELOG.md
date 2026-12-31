# Changelog

## 0.8.2 (beta)

One window now installs and updates the game. This version also goes after the
stutter and the flickering textures some of you reported, and works better on
Linux.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.8.2.zip** below (not "Source code").
2. Extract it where you like, but not in OneDrive or on a network drive.
3. Open `Install or Update.exe`, choose your `.iso` and press Install. Windows
   may say it does not know this program, as it is not signed: "More info",
   then "Run anyway" opens it.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Press Play, or run `Dorgenark.exe`.

### Update

From 0.5.2 or later, double-click `Update.bat` in your game folder one last
time: it downloads this release, and the new window comes with it. From 0.5.0 or
0.5.1, download **Dorgenark-0.8.2.zip** below and drop it onto `Update.bat`.
Your saves and settings stay. With [RecompLauncher](https://recomplauncher.com),
the launcher updates it.

### New

- **Install or Update.exe**: one window installs the game, updates it, adds the
  Japanese voices or the European texts, and copies the game to another PC. It
  shows how far it is and says why if it stops. The `.bat` files still work.
- The game can install a new version for you: when it says one is out, System >
  About has the button. It downloads and updates in the same folder, and your
  saves and settings stay as they are.

### Fixed

- An update that stopped halfway said there was nothing to update the next time.
  Now it goes on from where it stopped.
- Three possible causes of a small, regular stutter (#53): while signed in to
  RetroAchievements the game looked at every badge picture on the disk about
  once a second, the Bug Watchdog opened the game's log again every two
  seconds, and movies asked the graphics driver for new memory many times a
  second. None of them happens any more. If you still see it, the log now notes
  each long frame, so please send it.
- Textures could flicker while the graphics memory was being tidied up. The
  game no longer moves them about while they are in use. If you still see
  flickering, please send the log.
- The frame rate counter could say 60 when you were seeing fewer. It counted the
  frames the game made; now it counts the ones that reach your screen.
- A programmer's message covered the top of the Achievements page.
- On Linux the new map icons and the added Help pages could be missing, because
  the installer could not get Pillow, the tool that draws them.

### Changed

- The game folder can have spaces, accents and a long path, with `Install.bat`,
  `Update.bat` and RecompLauncher (#51). OneDrive and network folders still
  can't hold it.
- A download that breaks off during the install is tried again.
- On Linux, RecompLauncher now sets the game up with Dorgenark's own Linux
  installer instead of the Windows one, which could never finish there (#52).
- The log names your graphics card and its driver, says what held up each long
  frame, and the Bug Watchdog notes a spot of the picture that keeps
  flickering.

### Known issues

- The stutter and the flickering were never seen on our own PC the way they were
  reported, so please say if they are gone for you, above all on an AMD card.
- Installing on Linux was tried on Ubuntu only, not on a Steam Deck, and not
  through RecompLauncher itself.
- If a very high Internal Resolution doesn't stay at 60, try one step lower.
- The other known issues of 0.8.1 are still there.

## 0.8.1 (beta)

Native Renderer is now on by default, so the game asks much less of the
processor. The experimental effects start off, for you to turn on.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.8.1.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update

From 0.5.2 or later, double-click `Update.bat` in your game folder: it
downloads this release. From 0.5.0 or 0.5.1, download
**Dorgenark-0.8.1.zip** below and drop it onto `Update.bat`. Your saves and
settings stay. With [RecompLauncher](https://recomplauncher.com), the
launcher updates it.

### Changed

- **Native Renderer** is on by default. A graphics card that can't run it goes
  back to the old renderer by itself, and you can still turn it off in
  Settings > Graphics. If you turned it off yourself, it stays off.
- The experimental effects, such as Sun Shadows, Plants and Living World, start
  off. Turn them on one by one in Settings > Graphics, or all at once with
  Quality on High. If you already played with Native Renderer on, they stay as
  you had them.
- Quality on Medium no longer turns those effects on.

### Known issues

- Native Renderer hasn't been tried on an AMD card. If the picture looks wrong,
  turn it off in Settings > Graphics, restart, and please report it.
- The effects have been tried in many places, but not in every one. If something
  looks wrong, turn that row off.
- The other known issues of 0.8.0 are still there.

## 0.8.0 (beta)

A fuller world: grass and ivy, depth in stone and wood, rounder people, and
something small of its own in every region and dungeon. All of it is
experimental, and can be turned off.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.8.0.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update

From 0.5.2 or later, double-click `Update.bat` in your game folder: it
downloads this release. From 0.5.0 or 0.5.1, download
**Dorgenark-0.8.0.zip** below and drop it onto `Update.bat`. Your saves and
settings stay. With [RecompLauncher](https://recomplauncher.com), the
launcher updates it.

### New (experimental)

These need Native Renderer, which is off until you turn it on (Settings >
Graphics, then restart). Each has a row of its own there, from Off to Ultra.

- **Surface Detail**: walls, floors and ground get depth, from fine grain to
  stones that stand out. Pillars, stairs and buildings have a light and a dark
  side.
- **Round Shapes**: people, monsters, gear, pipes, barrels, pillars and other
  round things lose their hard corners.
- **Plants**: grass, broad leaves, and ivy and vines on old walls. They move in
  the wind and bend around people.
- **Water**: finer waves, a shore line and the sun on the water.
- **Metal Shine**: metal walls, floors and machines mirror a little of what is
  around them.
- **Fire and Lamps**: fires and lamps light who stands near. Fires also throw
  shadows and spit sparks.
- **Sky and Air**: drifting clouds with their shadows, birds, butterflies,
  falling leaves and sand in the wind.
- **Living World**: every region and dungeon has something small of its own,
  such as steam from drains, fireflies, embers, petals, pigeons or wandering
  lights. Dungeons have mist on the floor and a mood of their own.
- **Motion Blur**: Off, Low, Medium or High. People stay sharp.

### New

- Picking up and throwing an enemy: hints show "Pick Up", "Throw" and "Put
  Down" with their buttons.

### Changed

- Graphics settings that are not proven everywhere yet are marked experimental,
  here and in the game: Native Renderer and all it adds, Sharp Letters, and
  Occlusion on High. Each can be turned off.
- **Play Style** Classic turns every added effect off, the new ones too.
- The mildest Effects Strength is now called Mild.
- With Native Renderer and Texture Filter on, textures far away shimmer less.
- With Native Renderer on, the processor has less to do for the same picture.

### Fixed

- With "Sword into Gun" on, the throw button pressed right after lifting an
  enemy no longer fires the gun and drops it.
- A rare freeze: after many trips between places the sound could get stuck, and
  the game with it.
- The first start after an install or update no longer stops for a moment while
  the picture's parts are made ready.
- The Pause screen shows the button of your own controller.
- The ship on Juraika's maps is as clean as on the other planets' maps.
- The Teleport map no longer shows an orange orb for someone who is not there.
- Shadows of leaves no longer lie as dark, hard patches on faces and clothes.
- Going from Mariglenn's castle to the plaza no longer leaves the hall's shadows
  on the plaza.
- At 60 FPS, the cursor over a target and the frame that closes on a locked
  enemy no longer move twice as fast.

### Known issues

- The new effects have been tried in many places, but not in every one, and not
  on an AMD card. If something looks wrong, turn that row off, and please
  report it.
- With everything on High at 5x resolution, a laptop with an RTX 3050 runs at 48
  to 60 FPS, depending on the place. Turning Surface Detail off helps most.
- The stop after loading was fixed on NVIDIA and Intel graphics in 0.7.1. It
  hasn't been tried on an AMD card. If the game still freezes there, please send
  the file from System > Report a Problem.
- Factory at 60 FPS: a full production run hasn't been tested. Turn it off if
  something goes wrong there.
- With Native Renderer off, Occlusion can leave dark smears on some special
  moves.
- Kisala's mouth sometimes stays still for a few seconds during a cutscene
  line.

## 0.7.1 (beta)

A fix for the long stop after loading a save, steadier light and water, and
new things for Insectron, Toady and Play Style.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.7.1.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update

From 0.5.2 or later, double-click `Update.bat` in your game folder: it
downloads this release. From 0.5.0 or 0.5.1, download
**Dorgenark-0.7.1.zip** below and drop it onto `Update.bat`. Your saves and
settings stay. With [RecompLauncher](https://recomplauncher.com), the
launcher updates it.

### New

- **Play Style** has four more ready-made setups: Classic HD, Story, Cinematic
  and Challenge. Modern still brings your own settings back.
- **Effects Strength** (Settings > Graphics): Natural, Rich or Bold, for
  reflections, sun shadows and light. Rich is the default, and Natural is as
  in 0.7.0.
- Polished metal mirrors a little of what is around it.
- System > **Report a Problem** puts the crash log in one file, ready to send.
- Item Storage tells you which Factory plan needs an item, without opening the
  Factory first.
- Insectron can pair your Insectors, and shows what each pair would make, the
  ones you never had first.
- Choose your five for the Insectron tournament from the main menu: they stand
  ready when you enter.
- Toady's weapons can be sorted in eight ways, each both ways round, and each
  list remembers its own. You can also show only first weapons, second weapons
  or those you don't have.

### Changed

- Water keeps mirroring the buildings around it when you look down at it.
- The torn cloths above Salgin's plaza cast their shadow on the ground.
- Attacking out of a sprint is smoother.
- The Teleport map shows the people inside the Starship Factory's halls.
- The game uses less of the processor, while it waits and for its sound.

### Fixed

- The game no longer stands still for several seconds after loading a save on a
  first start. The corner map may come up a moment later instead.
- Sun shadows stay put when you turn the camera, and rooms no longer get
  shadows meant for outside.
- Rooms are no longer dark for a moment when you walk in.
- From a doorway you see the sun and shadows outside, and they are already
  there when you walk out.
- Shadows no longer vanish while a transporter takes you somewhere.
- A building's shadow no longer turns the water under it black.
- Water no longer shows a faint outline beside people who stand in front of it.
- Someone fading in no longer leaves a dark shape on what is behind them.
- Exchange Points shows your own controller's button in "Press X button".
- F7 no longer says it saved a frame when it did not.

### Known issues

- The stop after loading was fixed on NVIDIA and Intel graphics. It hasn't
  been tried on an AMD card. If the game still freezes there, please send the
  file from System > Report a Problem.
- Native Renderer is still off by default. If something looks wrong with it,
  turn it off and restart.
- Factory at 60 FPS: a full production run hasn't been tested. Turn it off if
  something goes wrong there.
- With Native Renderer off, Occlusion can leave dark smears on some special
  moves.
- Kisala's mouth sometimes stays still for a few seconds during a cutscene
  line.
- Some areas can still drop below 60 FPS at 5x resolution and above.

## 0.7.0 (beta)

A graphics update. There is a new renderer that is faster in busy places, the
sun casts real shadows, water mirrors what is around it, and the Factory runs
at 60 FPS.

You need Windows 10 or 11 (64-bit), about 16 GB of free space and your own
`.iso` of Rogue Galaxy (USA, SCUS-97490). No game files are included.

### Install

1. Download **Dorgenark-0.7.0.zip** below (not "Source code").
2. Extract it to a short path, such as `C:\`.
3. Run `Install.bat` and choose your `.iso`.
4. Wait for it to finish. It can take from 20 minutes to an hour.
5. Run `Dorgenark.exe` to play.

### Update

From 0.5.2 or later, double-click `Update.bat` in your game folder: it
downloads this release. From 0.5.0 or 0.5.1, download
**Dorgenark-0.7.0.zip** below and drop it onto `Update.bat`. Your saves and
settings stay. With [RecompLauncher](https://recomplauncher.com), the
launcher updates it.

### New

**Native Renderer** (Settings > Graphics, off by default, needs a restart)

- Draws the game directly with your graphics card instead of imitating the
  PS2's graphics chip. It is faster in busy places such as Salgin. It comes
  from Rogue Galaxy Recompiled by victor-takai. Dorgenark's maps, icons and
  graphics options now work with it.
- Sun Shadows and Light Shafts need it, so turn it on to see them.

**Light and shadows** (Settings > Graphics)

- Sun Shadows: people, monsters, buildings and trees cast real shadows
  outdoors, in place of the game's soft ones.
- Light Shafts: sunlight shows in the air past walls and trees.
- Reflections: water mirrors what stands around it.
- Soft Light: bright ground and walls light up what is beside them.
- Brightness: makes the whole picture lighter or darker.
- Quality sets these too, except Brightness. Low and Classic turn them off.

**Sharp Letters** (Settings > Graphics, off by default)

- The game's text drawn sharp above 1x, also from Rogue Galaxy Recompiled
  and extended to the Insectron and Toady pages.

**Factory at 60 FPS**

- The camera, the arrow and the machine you carry move smoothly. It has its
  own switch, and Classic turns it off.

### Changed

- Draw Distance above 100% also shows people from farther away, and loads a
  place's next buildings earlier, so they no longer pop in.
- Occlusion no longer darkens bright effects, and Modern uses its High level.
- Modern no longer turns Sharpening on. You can still choose it yourself.
- The Insectron and Toady icons light up like the other menus' icons.

### Fixed

- The Teleport page's map left out people in other mazes, and some
  quarries' "?".
- From Rogue Galaxy Recompiled: sharper button pictures, screen fades and
  glows closer to the console, and less work for the processor.

### Known issues

- Native Renderer is new. It was played in towns, fields and battles on one
  PC. Dungeons and story scenes have had little testing with it. If
  something looks wrong, turn it off and restart.
- Sun Shadows: a tree or building has no shadow until it has been on screen
  once. Leaves and grass that sway can lose their shadow at the edge of the
  screen. The flickering is fixed in Salgin, but hasn't been checked again in
  forests.
- Reflections are faint, and only show what is already in the picture.
- Factory at 60 FPS: a full production run hasn't been tested. Turn it off if
  something goes wrong there.
- With Native Renderer off, Occlusion can leave dark smears on some special
  moves.
- Kisala's mouth sometimes stays still for a few seconds during a cutscene
  line.
- Some areas can still drop below 60 FPS at 5x resolution and above.

## 0.6.0 (beta)

The biggest update so far. Insectron and Toady
are in the main menu, you can give your allies orders, there are graphics
options for slower and faster PCs, the maps have been reworked, and a
Classic switch gives you the PS2 game back.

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

**Modern or Classic**

- Settings > Remaster > Play Style. Modern has everything Dorgenark adds.
  Classic plays and looks like the PS2 game, with the original corner map
  at its own size and place. Every change also has its own switch, and
  going back to Modern brings back your own settings.

**Insectron and Toady**

- Both have their own row in the main menu once you have them in the
  story. Until then the rows show as "? ? ?".
- Insectron: set a trap where you stand and collect it later from
  anywhere. A message tells you when a trap has caught something. Sort,
  filter, feed, match and release your Insectors, and see all 138 in a
  collection with their own pictures.
- Toady: see which weapons you can fuse now and which are almost ready,
  compare the result with the weapon in hand, and track the ones you want.
  A tracked weapon says New once it is ready.
- The Alchemax Almanac shows what Toady will really eat, with a Ready now
  list and plain next steps.
- Help pages for Insectron (6 pages) and Toady (4 pages).

**Battles**

- Orders for your allies: hold Guard and press a direction for all-out,
  step back, fight separately or same target, and Heal Up.
- Allies learn what gets through an enemy's shield: a charged attack, a
  jump attack or their second weapon, and keep what works.
- Two more combo moves. Locked on, shoot, then push toward the enemy and
  press Attack to dash in, and pull away for the heavy finisher.
- A blow struck while sprinting carries the run into the enemy.
- Nearer Lock-On keeps a target you chose yourself.
- Nothing of ours pops up over a battle. New moves are explained in the
  Help pages instead.

**Graphics** (Settings > Graphics)

- Quality presets (Low, Medium, High, Ultra), or set each one yourself:
  resolution, ambient occlusion (soft shade in corners, under ledges and
  around people), smooth edges, texture filtering (up to 16x anisotropic),
  effects quality and sharpening.

**Maps and exploring**

- The redesigned full map uses the whole height of the screen and lists
  the quarries in a line at the top. It runs at full speed now, even on
  the biggest maps.
- The corner map stands still and the arrow moves, at the original size.
  Water is blue, ways into buildings are doors, and stairs show as steps.
- The people, orbs and chests of every district you have visited show
  from any other district, the Teleport page and the main menu's map.
- People who can give you an orb show on the maps. They leave once you
  have their reward: the Info Edge memo (blue orbs) or the factory
  blueprint hint (orange orbs). Load an earlier save and they come back.
- Every red "?" circle the game shows is on the maps, not only quarries'.
  A quarry's "?" leaves once its beast is beaten.
- Map marks are kept with their own save.
- When you try to leave with Travel before the story allows it, your
  companions say why: visit the helm first, stay on this planet, or the
  course is already set. There are lines for every story moment, each in
  the character's own voice, and none of them tells what comes later. The
  camera turns to whoever speaks.
- Finding every transporter on a planet shows its reward in the game's own
  message box.
- The camera can go down to the floor when you look up, and no longer
  swings back behind you while you sprint.

**Menus**

- Mark and move many items at once in Items and in Item Storage. In Item
  Storage, LT and RT change side, and View sorts.
- Button hints beside the menus, with your controller's or keyboard's
  buttons. Menus: Off hides them, and the buttons still work.
- Button pictures on Exchange Points and the loading screens match your
  controller or keyboard.
- Revelation Flow: an item kept only in the Item Storage can be placed
  even with a full bag, and the picker says "from storage" next to it.
- Control Guide switches for exploring and for battles hide the list of
  buttons in the top right corner.
- Bug Watchdog (Settings > System, on by default): while you play, it notes
  anything that looks wrong in `watchdog-report.txt`. F5 adds a glitch mark
  with a screenshot. It only reads the game.
- `orb-status.txt`, beside your memory card, lists every orb person you
  have seen and whether you have their reward.

### Changed

- "Choose a transporter" on the full map is gone. Use the transporters
  themselves.
- Fast Travel's row is gone from Settings and the Help pages with it.

### Fixed

- Shops could be empty with Draw Distance above 100%.
- Opening a save could show another save's map marks.
- The Autosave row could be overwritten by hand in the Save list.
- Autosave at transporters didn't work until a restart after the first
  manual save. If the PC saves can't start fully, autosave now turns off
  instead of writing into File 1.
- A shopkeeper or another person could show twice on the maps.
- A beaten quarry's "?" stayed on the maps when beaten from another part of
  the map, and a district could lose its "?" circles or all its marks.
- The Teleport page's nearest transporter could come from another area.
- The full map dropped the frame rate, and some maps' walls (Vedan
  Spaceport, Juraika and others) showed as loose cyan lines.
- A transporter's menu could scroll by itself.
- Opening Toady's page stopped the music for a moment, and something
  flashed before his screen.
- A blue panel flashed on the left as the Items page opened.
- Items Never Run Out made extra stacks when throwing an item away, moving
  a stack or when the story took an item.
- Moving an item onto a stack that was already full failed.
- Experience and money scaling were sometimes skipped after a battle.
- A follower's sprint speed carried into battle.
- Lock-on: a target the new marker couldn't follow lost its marker.
- RetroAchievements checked too often, and while the game was paused.
- Wrong, blurry or old button pictures on several screens, and a shoulder
  button bound to a face button's action showed the wrong symbol.
- Start + Select didn't open the settings menu on an Xbox controller.
- An older texture pack could hide the new map icons.
- From [Rogue Galaxy Recompiled](https://github.com/victor-takai/rogue-galaxy-recomp)
  by victor-takai: the main menu's round view shows its real colours,
  screen fades and glows draw as on the console, a load no longer leaves
  walls or floors out, the 60 fps mode keeps its speed on a busy frame, and
  the game needs less of the processor.

### For developers

- Strict compiler warnings for Dorgenark's own code, and 184 feature tests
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
- Some areas can still drop below 60 fps at 5x resolution and above.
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
