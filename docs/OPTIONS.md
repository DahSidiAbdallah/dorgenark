# Options

<p align="center"><img src="images/menu-game.jpg" width="70%" alt="The launcher"></p>

**F1**, **Esc**, the Guide button or **Start + Select** together opens the
launcher, and closes it again. The game is not paused. Up and down choose a
row, left and right change it, L1 and R1 (Q and E) turn the pages, ○ (Esc)
goes back; the mouse works too. The buttons shown are those of the controller
in use, or of Controls > Prompts.

Its pages: **Game** (the game's own ten settings, kept in the save),
**Remaster** (what this version changes, and Play Style),
**Graphics**, **Display**, **View**, **Sound**, **Controls**, **Feel**, **Gameplay**,
**Extras** and **System** (with the achievements, the bestiary, the shortcuts,
About and Quit). The game's own Settings screen has the same pages, from the
same list (`src/settings_list.cpp`), and the two share their values.

The tables below say what each option does; some were named or grouped
differently in the project this one is built on.

| Key | |
|---|---|
| F2 | Pause |
| F3 | Frame-rate counter |
| F4 | Fast-forward |
| F5 | Glitch mark: writes the moment in the watchdog report (build\watchdog-report.txt) and saves a screenshot |
| F6 | Free camera |
| F11 or Alt+Enter | Fullscreen |
| F12 | Screenshot |
| Shift+F12 | Screenshot with the menu |

## Remaster

| Option | |
|---|---|
| Play Style | Modern (the default), Classic, or one of four setups that change a few of your own settings: **Classic HD** plays as the PS2 game does with your picture settings, **Story** has fewer battles and bigger rewards, **Cinematic** clears the screen and turns the picture effects up, **Challenge** has more battles, smaller rewards and dearer shops. Classic sets the maps, camera, controls, movement, battles, menus and button prompts as the PS2 game has them, and the Extras back to 100%. Modern puts your own settings back as they were. It also sets the graphics to Low and turns off Sharp Letters, Sharper Picture, Color Boost and texture packs. 60 FPS, widescreen, the Native Renderer, the sound and the languages stay as you set them, and so do the bigger stacks of items, the faster saving and the new pages in Help and the Hunting Record. More Combos changes from the next area. Any switch can still be changed after. |
| New Maps | The redesigned maps, their icons, the chests and the people on them. Off brings back the original maps. |
| Button List: Explore, Button List: Battle | The list of what the buttons do, in the top right corner. |
| Button Hints: Menus | The buttons shown in the Items, Item Storage and Allies menus. Hidden, they still work. |
| Modern Buttons | While exploring, Start opens the menu, Triangle (Y) the map and Select pauses. Off: Triangle opens the menu, Select the map and Start pauses. |
| Modern Camera | The camera stays where you turn it and can look up from the ground. Off: it swings round behind the leader. |
| Sprint and Walk | R2 sprints and L2 walks. Off: the stick's tilt walks or runs. |
| Field Markers | The arrow and distance to where the story goes, and the mark where a jump will land. |
| Quick Menus | Menus at twice the speed, equipment lists opened directly, and many items marked and moved at once. |
| Insectron and Toady | Two more rows in the main menu: traps, Insectors, pairing them, the tournament team and the collection, and weapon fusions. Off brings back the original eight rows. |
| Smarter Allies | Orders while Guard is held, and allies that look for what gets through a shield. |
| Easier Guns | Faster reloads, and shots that don't use the Action Gauge. |
| Autosave | Stepping on a transporter saves. |

## Graphics

\* Experimental: works in the places it was tried in, on NVIDIA and Intel graphics, and may still show faults
elsewhere. Switch a row off if something looks wrong, and please report it. The same rows are marked in the
game's settings. High Occlusion is experimental too.

| Option | |
|---|---|
| Quality | Low, Medium (how a new install starts), High or Ultra: sets the next 18 rows. Classic sets Low. Custom shows when they match none of them. Draw Distance and the rows after it stay as you set them. |
| Resolution | 1x to 8x the PS2's. Low and Medium use 2x, High 4x, Ultra 6x. At 1x small text is hard to read. |
| Occlusion | Ambient occlusion: soft shade in corners and where things meet the ground. Off, On or High. Classic turns it off. |
| Smooth Edges | Softens jagged outlines in the 3D picture; text and menus stay sharp. |
| Texture Filter | Off to 16x: keeps floors and walls sharp when seen at a slant. |
| Effects | How finely glows and spell effects are drawn: Low, Medium or High. |
| Sharpening | Crisper textures and edges in the 3D picture: Off, Low or High. Medium and High use Low, Ultra High. Classic turns it off. |
| Reflections* | Water mirrors what stands around it, and polished metal and glass a little of it, as far as it is in the picture. Off by default; High and Ultra turn it on. |
| Sun Shadows* | People, buildings and trees cast one sharp shadow from the sun, in place of the game's soft ones. Only outdoors, and with the Native Renderer. Off by default; High and Ultra turn it on. |
| Soft Light* | Bright ground and walls light up what is beside them, in their own color. Off by default; High and Ultra turn it on. |
| Light Shafts* | Sunlight shows in the air past walls and trees. Only outdoors, and with the Native Renderer. Off by default; High and Ultra turn it on. |
| Surface Detail* | Gives flat walls, floors and ground some depth. Low: fine grain. Medium: and bumps from their own pictures, and ripples in sand. High: and whole stones and grooves stand out. Ultra: and each stone throws a small shadow. With each step things are also lit more by the way they face, so pillars, stairs and buildings have a light and a dark side, and leaves have depth. |
| Round Shapes* | Rounds the hard corners of people, monsters, gear and round things in the world, such as pipes, barrels, pillars and hanging balls. Off, or Low to Ultra: finer, and farther away. Flat walls and floors stay as they are. |
| Plants* | Grass where the ground's own picture is green, in its color; broad-leaved plants, moss plants between old stones, and leaves and vines on green cliffs and old walls. They move in the wind and bend around people. Low to Ultra: more of them, and farther away. |
| Water* | Low: finer waves up close. Medium: and a light line along the shore. High: and the sun glints on them. Ultra: and a net of light on shallow ground. |
| Metal Shine* | Metal walls, floors, pipes and machines mirror a little of what is around them, more with each step. Ultra looks two ways for it, and the sun gives metal a sheen outdoors. |
| Fire and Lamps* | Low: fires, torches and lamps light up people who stand near them, and fires the walls that face them. Medium: and people throw a shadow into a fire's glow. High: and sparks fly. Ultra: more of them. |
| Sky and Air* | Only outdoors. Low: clouds drift over a day sky. Medium: and their shadows over the ground. High: and birds, butterflies over grass, falling leaves, sand in the wind and dust in the sun. Ultra: more of them. |
| Living World* | Every region and dungeon has something of its own: gulls and fish at Salgin, lizards and dust devils in the desert, wandering lights in the labyrinth, fireflies under the trees, embers in a king's castle, petals and pigeons in Zerard, dripping water in a prison, steam from the drains of Vedan, and more. Dungeons get mist on the floor, and each place a light mood of its own. Low: small things in the air and the mood. Medium: and mist, animals and steam. High: and more mist, and lights that wander. Ultra: more of all. Animals keep out of story scenes. These eight, from Surface Detail on, need the Native Renderer. They start off, as do Reflections, Sun Shadows, Soft Light, Light Shafts and Motion Blur. The High preset sets them to High and Ultra to Ultra; Low, Medium and Classic turn them off. |
| Motion Blur* | Smears the picture a little the way the camera turns and moves: Off, Low, Medium or High. People and menus stay sharp. Off by default, and not part of Quality. Cinematic uses Medium, Classic turns it off. Needs the Native Renderer. |
| Effects Strength* | How strong Reflections, Sun Shadows, Soft Light and Light Shafts are: Mild (as in 0.7.0), Rich (the default, about one and a half times) or Bold (about twice). Each is held back before it turns things white or black. Water keeps its Mild strength for now. |
| Draw Distance | How far away things are drawn, from the next map loaded. Above 100%, a place's next buildings are loaded earlier too, as far as the game's memory allows. |
| Distance Blur | The game's own blur of what is far away. |
| Color Boost | Brighter, richer colors. |
| Brightness | The whole picture lighter or darker, menus too (50 to 150%). |

## Game options

In these groups:

**Camera and view**

| Option | |
|---|---|
| 60 frames per second | On by default; off, the game's own 30. From the next start. |
| Widescreen | Off by default. A wider view, from 4:3 to 32:9; with Display > Aspect ratio on Auto (the default) it fills the window. |
| Minimap size | 0.5x to 1.0x the game's, toward its corner. |
| Compass size | 0.5x to 1.0x the game's, toward its corner. |
| Field of view | 40 to 90 degrees (the game's is 52). |
| Camera distance | 0.7x to 1.6x the game's. |
| Faster camera rotation | The camera turns twice as fast. |
| Draw distance | 1.0x to 4.0x the game's, from the next map loaded. |
| Prompts | Automatic, Xbox, PlayStation or Keyboard: the buttons shown in the game's text, the pause, battle and the button guide. Automatic follows the keyboard or controller used last. |
| Sharp Letters* | Experimental. Above 1x, the game's letters are traced into smooth outlines, with a round black border or a solid shadow, instead of enlarged pixels; the Xbox buttons and the ® are drawn sharp too. Off by default. |
| Free camera (F6) | The party stands still and the controller moves the camera. Start or F6 to leave. |

**Convenience**

| Option | |
|---|---|
| Skip the opening | Straight to the title screen. |
| Show the loading recap at once | The story so far appears whole, and you can go on as soon as it has loaded. |
| Instant text | Dialogue a page at a time instead of letter by letter. |
| Chests on the map | Unopened chests show on the map in the parts explored. |
| Save anywhere (R1 + Triangle) | In the field, Triangle with R1 held opens the transporter's menu (save, teleport, exchange points, item storage) wherever the main menu could open. A save made there loads at the area's transporter. |
| Full bag to storage | An item found when the bag has no room for it goes to the transporter's item storage, instead of the overflow you have to sort out (or losing it when that is full too). Shops and the Factory still need room in the bag. |
| Item limit 99 | Every item that stacks can be carried up to 99 in the bag; the game holds some (healing items, boosts) to 20, 30 or 50. |
| Seventh bag page | The bag holds 280 items instead of 240; the transporter's storage keeps its 320. A save made with it loads without it too, the seventh page's items kept out of sight until it is back on. From the next start. |
| Fast transporters | Transporter warps play up to twice as fast. |
| Check for Updates | At each start, asks GitHub for this project's releases and says when a newer one is out (System > About installs it, or links to it in a copy that is updated another way). On by default. |
| Bug Watchdog | While you play, checks the bag and the storage (two items in one square, a count out of range), your Zehn, items Revelation Flow borrows from the storage, a person shown twice on the corner map, stutters in calm play, frame-rate dips (with what was on screen: a story scene, an ability, a battle, the field, a menu) and the game's log, and writes anything odd to `build\watchdog-report.txt` with where you were (the run before: `watchdog-report.prev.txt`). F5 adds a glitch mark with a screenshot. It only reads the game. On by default. |

**Battles and rewards**

The numbers are against the game's own, 1.0x.

| Option | |
|---|---|
| Encounter rate | 0.0x (no random battles) to 3.0x. |
| Experience from battles | 0.0x to 5.0x. |
| Money from battles | 0.0x to 5.0x. |
| Item drops | 0.0x to 10.0x. |
| Weapon growth | 1.0x to 10.0x: each battle fills a weapon's gauge (15 to full), then its attributes, by 1 point, or more. |
| Shop prices | 0.1x to 2.0x. |
| Action gauge speed | 0.25x to 4.0x. |
| Director's Cut balance | Off by default. Battles with the numbers of the Japanese Director's Cut (SCPS-17013), which the US release did not get: 85 of the 374 groups of enemies are smaller (the Cactulus group in Rosa comes 2 to 3 instead of 4 to 5), 75 enemies leave about 1.5 times the money, the regular enemies of Rosencaster and the Starship Factory and three story fights (Giant, Attack Walker, Gale) are weaker, the 10 Area Masters stronger, bigger enemies harder to knock down, bosses never knocked down, and three boss attacks lose their poison or paralysis. Experience, the party and the weapons stay as they are, and the damage formula is the same in both. With the text in French, German, Spanish or Italian, the enemies' numbers stay the US ones for now (that text has tables of its own); the boss rule stays. Needs that disc's files in `disc/JA/balance`: `Install-Undub.bat` with your Japanese disc image writes them (by hand, `python setup.py director-cut-balance --iso "<your Japanese disc>"`); one image makes the files of all three Director's Cut options. Takes effect at the next start. |
| Director's Cut enemy behavior | Off by default. The enemies' attacks (their reach, timing and kind of hit) and AI of the same release: enemies turn to face you before they attack, some start their attacks from farther away. As in that release, the party's jump attacks also home in on two jellyfish and on flying enemies knocked out of the air. Needs the same files. In that release it comes with the balance above; each works without the other. Takes effect at the next start. |
| Director's Cut party AI | Off by default. The allies' AI of the same release: an ally low on health sometimes falls back to the leader and guards. Needs the same files. Takes effect at the next start. |

**Gameplay**

| Option | |
|---|---|
| Items never run out | Using an item, in battle, the menus, the Revelation Flow or the Factory, leaves as many as before. Getting items still adds to them; selling keeps them too. |
| Factory Autobuild | On by default; Square on the Factory's main menu turns it on and off too. With a production plan picked and its materials in the bag, Run succeeds: no parts, routes, power or timing. The materials are used and the rewards given as usual; no plan is unlocked. Picking a plan also builds its factory on the floor, machines, conveyors, power and materials, in place of what stood there; a table stays empty while its material is missing. |
| Factory at 60 FPS | On by default, and needs 60 FPS on. The Factory's camera, cursor, parts and menus move at 60 frames a second; its machines and timers keep their speed. Off, or in Classic, it has the game's own 30. |
| Easy Insector care | On by default. Insectors eat whenever you feed them, with no wait between meals, and feeding or combining never uses up their life; their hungry marker always shows. The game also tells you when a trap has caught something, and why a spot won't take a trap. |
| Battle hints | Off by default. When on and your attack lands for no damage, the battle's message window says what to try: a Charge Attack or a Jump Attack. |
| Mouse control | On by default. In the field and in battle the mouse turns the camera, left click attacks and talks, right click fires the gun and the middle button jumps. In the main menu, Items, Allies, Settings, the title screen and the Load list the pointer moves the cursor; everywhere outside the field left click confirms, right click goes back and the wheel turns pages. |
| Mouse speed | 25% to 300%, 100% by default. How fast the mouse turns the camera. |
| Seamless saving | On by default. Saving and loading skip the memory card checks and the choice of memory card slot, run much faster, and their messages no longer mention the console. Saving to an empty file no longer asks first. While it is on, the lists show the Autosave row above your files. |
| Allies keep distance | Off by default. In battle, your allies stop further from the enemies they head for. An ally with a sword may swing short of its target. |
| Full action gauge | The party's action gauge stays full in battle. |
| Enemies always drop | Every item an enemy can leave drops (three kinds a battle at most, as the game does). |
| Items per drop | x1 to x10: how many of an item each drop gives; the results screen shows the number given. |
| L2 walk | Hold or Toggle. In the field any tilt of the stick runs, and Jaster walks only with L2 (Left Shift): while it is held, or from one press to the next. |

**Rendering**

| Option | |
|---|---|
| Native Renderer | On by default. Draws the game directly with the PC's graphics card instead of through the emulation of the PS2's graphics chip, which is much less work for the processor and faster at high resolutions. A graphics card that cannot run it uses the emulation instead. The redesigned maps, occlusion, smooth edges, sharpening, brightness, texture filtering and texture packs work with it too; the effects' own resolution option does not apply, as everything is drawn at full resolution. Takes effect at the next start. |

**Developers**

| Option | |
|---|---|
| Developer tools | What the developers left in the game. In the main menu: R3 shows every item (R1 + R3 as a list, Cross gives one). On the help pages and the info list, R1 + Select unlocks every entry; in the bestiary, Select fills it. R2 + Triangle on the Revelation Flow gives the items a cell needs. Triangle + R1 + R2, paused in a scene, skips it (this can break the story's order). |

<p align="center">
  <img src="images/salgin-above.jpg" width="49%" alt="Salgin from above">
  <img src="images/dev-items.jpg" width="49%" alt="Developer tools: the list of every item">
</p>

## Language

F1 > Settings > Language.

| Option | |
|---|---|
| Text | English (the game's), Français, Deutsch, Español or Italiano: the menus, scenes and battles in that language of the European release, from your own European disc (SCES-54552). Needs that disc's texts in `disc/EU`: add them in `Install or Update.exe` > Extras, or drop your European disc image onto `Install-European.bat`; by hand, `python setup.py extract-european --iso "<your European disc>"`. A few lines the European disc has no words for stay English. Takes effect at the next start. |
| Undub (Japanese voices) | The voices in scenes and the movies come from your own Japanese Director's Cut (SCPS-17013) instead of the English ones; the text stays as it is. Needs that disc's files in `disc/JA`: add them in `Install or Update.exe` > Extras, or drop your Japanese disc image onto `Install-Undub.bat`; by hand, `python setup.py extract-japanese --iso "<your Japanese disc>"`. A few lines (63) have no Japanese voice and play silent. Takes effect at the next start. |

## In the game's own menu

Most of the same options, and Display > Borders, are on the game's Settings
screen (System > Settings in the main menu, Options on the title screen): L1
and R1 turn the page.
Check for new versions, the three Director's Cut options, Native renderer,
the text's language, the undub and the texture packs are in F1 alone.
<p align="center">
  <img src="images/settings-switches.jpg" width="49%" alt="The game's Settings screen: the switches">
  <img src="images/settings-numbers.jpg" width="49%" alt="The game's Settings screen: the numbers">
</p>

## Good to know

- The window opens as you left it. Settings are saved in
  `%APPDATA%\Dorgenark\settings.ini`, screenshots in
  `%APPDATA%\Dorgenark\screenshots` (F1 > Game > Open
  screenshots folder).
- On a 144 Hz monitor 60 fps judders a little; 120 Hz or variable refresh
  looks smoother.
- Each option also has an environment variable, for testing:
  [DEVELOPMENT.md](DEVELOPMENT.md).
