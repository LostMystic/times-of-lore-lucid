# Times of Lore Lucid — SDL / HTML5 port of Times of Lore

Mod by Mark Barazzuol.

A from-scratch engine for Origin's *Times of Lore* (1988), running on Linux
with SDL2 and in the browser through Emscripten. It reads the graphics, maps
and text out of your own copy of the DOS game and uses them directly.

```
./build.sh                     # convert assets from the zip/dir, build native
./run.sh                       # play
./web/build.sh                 # build the WebAssembly version
cd build-web/web && python3 -m http.server 8766
```

## Releases: nothing of the original inside

**Times of Lore Lucid** is free software (GPL-3.0 or later, `LICENSE`). Its releases hold none
of the original game. The first time it starts it asks for the player's own copy of the DOS
version (the folder with `LORE.EXE`, or its zip) and builds `lore.pak` from it in the save
folder (`src/importer.inc`, the C++ form of `tools/extract_assets.py`).
- Desktop: the system's folder dialog (`src/pickfolder.cpp`). The player can also drop the
  folder or zip on the window, pass `--game <path>`, or put it beside the program as `game`.
  Where it was is remembered (`gamefiles.txt`). If the importer's version changes, lore.pak is
  made again from there.
- Browser: `web/shell.html` asks with a folder or file picker. The files are read in the browser,
  only `lore.pak` is kept (IndexedDB), and "Forget my game files" removes it.
- The paper map: a scan beside the game files (a picture with "map" in its name, the scan's
  shape) is taken in too, or dropped on the window later. Without one the map screen draws the world.

Downloads are one file each: SDL2 is built in (`-DTOL_BUNDLED_SDL=ON`), and `port.pak` and the
soundfont are carried inside (`-DTOL_EMBED=ON`, `tools/embed.py`). GitHub builds them for
Windows, macOS (universal) and Linux when a `v*` tag is pushed (`.github/workflows/release.yml`).

```
./tools/make_release.sh        # the Linux download, made here
./web/build.sh release && ./web/deploy.sh    # the browser build, to the server (web/SERVER-NOTES.md)
./build/bin/times-of-lore --import-check <game folder or zip>   # importer == extract_assets.py
TOL_OWNFILES=1 ./run.sh        # a dev build the release's way: ignores assets.pak
```

`port.pak` (`tools/pack_port.py`, from `data/` alone) holds only the port's own files: the cave
tiles, the icon, the townsfolk's lines and the map edits (`data/release-mapedits.txt`, the newest
of your `mapedits*.txt`).

`build.sh` accepts the game folder or the folder containing
`Times-of-Lore_DOS_EN.zip`; without one it uses the path written in `.gamepath`.

## What works

- Title, intro and the original character-creation art
- Character classes: Barbarian, Knight, Valkyrie
- Overworld of 8 x 8 sectors built from `WORLDMAP`, `CHARTYPE` and `256BLOCK`
  and drawn with the original `TILE16.TOL` tiles
- Town interiors built from `BUILDING`
- Walking, monster encounters, sword combat, experience and levels, gold/food,
  NPC conversations from `CONVERSE.DAT`, save and load
- Pack/inventory screen, world map and HUD
- The browser build stores saves in IndexedDB; the desktop build in your own folder
  (`~/.local/share/Lucid/TimesOfLore/` on Linux, `%APPDATA%\Lucid\TimesOfLore\` on Windows), never
  the folder it runs from (saves found there are copied over once). Test runs (`--shot`) use a
  folder of their own; `TOL_SAVEDIR` overrides it.

Settings (F2 in the modern interface, F12 in both) chooses the interface and the controls:

- **Modern interface** (default): the world fills the screen. Space / Enter (A) is the action:
  talk to the person in front of you, pick up what is at your feet, or fight. E (X) examines.
  Esc or Tab (Start, B) opens the pause menu: Resume, Bag (use, drop, or offer an item to someone
  nearby), Map, Settings, Save, Load, Leave. I (Y) opens the bag, M (Back) the map.
- **Original interface**: the 1988 stone screen. Enter fights or turns the scroll's page, Space
  opens the row of buttons (Left/Right, Enter), F1-F8 or 1-8 press them, P pause.
  Gamepad: A fights, B opens the buttons, X talk, Y inventory, LB/RB pick a button.
- **Modern controls** (default): smooth movement, you stop the moment you let go, and you line
  up with doorways by yourself. **Classic controls**: the original's cell-by-cell steps.

Both: arrow keys / WASD / left stick walk, + / - / mouse wheel / right stick zoom (from the
original's size out to five times further).

**The mouse in menus**: point at a line to select it, click to choose it. That covers the title,
the pause menu and bag, Settings, Debug, saved journeys, replies and other choices, and the
tavern's three callings. Click a setting's `<` or `>` to change it. Right-click goes back (in
the modern interface it also opens the pause menu), and a click ends a pause or turns a page of talk.

**Debug (F10 in play)**: the map editor, Ghost (walk through walls), Invincible, the time of
day, and Game speed (the world runs at a quarter of the original's pace; Double is half, Quadruple the original's). It is only in builds for yourself, and in the browser it opens only on this computer or a
local network. `./web/build.sh release` (for GitHub or a public site, into
`build-web-release/web/`) and `cmake -DTOL_DEBUG=OFF` leave it out of the game altogether.

The game follows LORE.EXE (`src/gameplay.inc`): the start in the inn, doors, stairs and floors,
the townsfolk's homes and daily schedules, wandering monsters, fighting, food and the hours, and
the eight buttons. `tools/extract_assets.py` reads the tables, messages and conversations out of
the game's own files into `world/` in `assets.pak`.

## The Enchanted Forest (this port's own)

Three encounters in nooks of the forest round Treela (`src/forest.inc`):

- **The brownie** (north, 1079,459): a tiny brown fellow who slips away when you come near. Leave
  your boots by his nook and walk off: he takes them, and a day later they are back, mended. Worn
  out of doors, the mended boots charge: hold the action button (Space / Enter, pad A) - you run on
  the spot kicking up dust, then off at twice the boots' speed. You cannot turn; let go and you skid
  to a stop. A creature you run into is left seeing stars for 3 seconds (not the dragon, the giant
  or anyone with a name); the Valkyrie's charge also hurts a little.
- **The magic pool** (west, 951,587): 25 gold a throw. 25% a potion or scroll (5% the scroll of
  town warp), 25% healing, 15% a vision of what to do next, 10% a vision of the past (25 of them),
  20% a potion's power for a minute (quickness, unseen, might, bark skin), 5% sleep - and you wake
  in the Dark Forest, far away.
- **The unicorn** (south, 1229,703): seen from afar; come close and it is gone into the trees.

## Points of interest (this port's own)

32 places marked on the map with the editor's tool 6 (`I` lines in the edits), each with something
built there: `src/poi.inc` (props, people, encounters, creatures, treasure) and `src/poimap.inc`
(the dungeons carved in the south-east rock beside the lairs, their doors, the stone circle's glade
- put into the edits each time they are read, so the editor shows them). Where trees must go (the
glade, set where the fewest have to), whole trees go, cell by cell; every other tree stays as it was. The plan, pin by pin:
`docs/poi-plan.md`.

- **Dark Forest:** a dead scout and a lost traveller (their notes), the black well (a coin for a
  whisper), a taunting raven, a talking willow, the Asp's burnt hut, the orc hole (a warren full of
  orcs), the Grey Abbot's shrine, a will-o'-wisp that leads you astray, a humming stone circle, the
  poacher's bear traps, an Elden waymarker (heals once a day).
- **Elsewhere:** an old battlefield and a haunted graveyard (their dead walk again each day; the Pale
  Knight leaves a scroll of town warp), the Gypsy (tells your alignment once: it shows in the pause
  menu), two fishermen (one warns of sea monsters - after that they can rise near large water, 1 spawn
  in 100; the other has a fish for you a day later: +5 health), a bandit camp you can overhear, the
  market (arrows), the archery stall (**the bow**), great doors north and south, chained and padlocked, the
  old trade road, an overturned cart, the witch (a frog for 20 seconds), a little graveyard, the
  lighthouse keeper, a ship at a wharf.
- **Dungeons** (each with an entrance you can see: a pit with a ladder, a timbered mine, a cave
  mouth with a lantern, a tower door, stairs going down in a ruin): the orc hole; the green dragon's tower, five levels
  down, with a princess to rescue; the sunken mine; the smugglers' caves; the mad apprentice's ruin.
- **How they look:** drawn as the game sees its world - from above, a thing's top up and to the
  left of its foot (`src/propart.inc`). The towers (the lighthouse, the green dragon's), the
  apprentice's ruin and the stairs inside the dungeons are the game's own cells, copied in (the
  castle's corner towers, lengths of its wall, the inn's stairs: `src/poi.inc`, stampTower and
  stampStairs); the rest is this port's own pixel art.
- **The bow:** with nothing in reach of your sword, Fight throws the axe if you have it, else looses
  an arrow (5 damage, one at a time), else throws the dagger (3 damage). Arrows: 10 with the bow, bundles of 5
  lying about, 10 for 10 gold at the market; up to 99.

Tests: `TOL_POICHECK=1` (everything reachable, every door both ways) and `TOL_POIPLAY=1` (the
encounters played through), with `--shot play`.

## Local co-op (this port's own)

Up to three players on one screen, each on a controller of their own (`src/coop.inc`). While you
play (modern interface), press **Start** or **A** on another controller: a second hero joins beside
you - one of the two callings you are not - with a dagger of their own at their feet. A third
controller, a third hero.

- **The screen splits:** two side by side; three with the first player on the left and the others
  stacked on the right. Each part is that player's own screen - view, zoom, prompts, messages, bag,
  map, menus - and each sees the others (numbered).
- **Each has their own** bag, gold (joined players start with 30), health, food, boots and weapons.
  Joined players can buy their own boots and axe from the sellers; people chat with them, but the
  tale is the first player's: only they can take the tale's things, give them, or talk of the quest.
- **A joined player's Start** opens their menu: Resume, Bag, Map, **Drop out**. Unplugging their
  controller drops them out too. If one of them falls, they come to beside the first player.
- The first player's pause menu pauses everyone; a new or loaded game (or leaving to the title)
  ends the others' turn. Saves keep the first player's journey.

Test: `TOL_COOPTEST=1 --shot play`.

## Map editor

Debug (F10), Map editor. It edits a layer over the original map that is always used in play: the
newest of `data/mapedits.txt` and any `mapedits*.txt` in `data/` or the project folder (natively it
saves back into that file, keeping the previous one in `data/mapedits-backups/`; the browser keeps
edits in its storage, keeps five backups, and downloads the file on saving). The game's own files
are never changed. The build ships the newest edits file.

The panel shows the tool, brush, zoom, cell and current dungeon. **F1 (controller: Back) opens
the full list of controls**, by function, with its key and its button:

| Function | Keyboard / mouse | Controller |
|---|---|---|
| Tools: 1 Paint, 2 Hide, 3 Unhide, 4 Erase, 6 Point of interest, 7 Label a dungeon, 8 Door, 9 Music area | 1-9 | Y (next tool) |
| Use the tool | left mouse (drag) | A (hold) |
| Rectangle | Shift + drag | L3, then A at two corners |
| Pick up the 16x16 patch here | right click / P | X |
| Brush size (4, 16, 64) | [ ] | LB / RB |
| Turn a block (its other tiles) | , . | LT / RT |
| Cave tiles (second floor, daylight exit) | C / Shift+C | D-pad left / right |
| Undo | Z | B |
| Remove the point, label, door or music area here | Del | R3 |
| Point window: save / cancel / delete | Enter / Esc / Ctrl+Del (or its buttons) | A / B / X |
| Next dungeon (for doors) | Tab | D-pad up / down |
| Move (Shift: fast) / zoom | arrows, WASD / wheel, + - | left stick / right stick |
| Save / save and leave / import | Ctrl+S / Esc / I | - / Start / - |
| Warp the hero to the pointer (and play on there) | G | - |
| Everything back to the original map | R twice | - |

- Paint lays down the picked patch, repeating seamlessly; the edges of what you paint are fitted
  with the tiles the original map uses where such land meets.
- Caves: paint them with the cave tiles (C picks them; the tile set is this port's own art,
  `tools/make_cave.py`).
- Points of interest (6): click a cell (exactly the one under the pointer) for a new point: it gets
  an id (POI-1, POI-2...) and a note you type of what is to go there. Click a point to change its
  note or delete it. They are kept in the edits file as `I cx cy id note` and never show in play:
  they are for asking for something to be built there ("at POI-3, a cave entrance").
- Dungeons: 7 - drag over an area and type its name (Tab: names already used). It goes dark until
  you are inside, and its monsters are a dungeon's. 8 - doors of the current dungeon: inside its
  area it is the way in and out, outside it the entrance; in play, walking onto one takes you to
  the other.
- Music areas (9): drag over an area and choose its tune (it plays as you choose), or Silence.

## Music and Settings

**World music** (Settings, on by default; the original is silent in the world): inns play the
title tune, the Ganestor tavern the tavern page's, the Regent's castle the High King's (story 1),
the Warden's castle the Council's (6), the temple the wizards' (3), the prison the summons' (7),
the dungeons the barbarians' (2); music areas from the editor come first. **Music test**
(Settings) plays any of the game's 11 tunes.

The title, the eight story pages and choosing a calling play the original AdLib tunes
(`*.M`, see `src/music.cpp`). Settings (title menu, F2, or Start) picks:

- **Original (AdLib)**: the tunes played on an emulated AdLib chip (Nuked-OPL3, LGPL 2.1).
- **Better instruments**: the same notes on General MIDI instruments (TinySoundFont with
  `soundfonts/tol-music.sf2`, made from GeneralUser GS by `tools/make_soundfont.sh`).
- **Off**, and the volume. Settings are kept in `settings.txt` (browser: IndexedDB).

## Updates (browser)

`web/build.sh` writes `version.json` (the version, the game's files, and "What's new" from
`web/CHANGES.txt`, newest first). The page loads the files tagged with that version, checks the
server every 5 minutes and on focus, and the title shows "New update!" when it changed. Exit
on the title menu saves and opens `exit.html`: the versions here and on the server, What's new,
Update now, Start the game. Add a line to `web/CHANGES.txt` with each change.

## Original data formats

The world (`world/` in `assets.pak`, read by `loadWorld` in `src/main.cpp`): 2048 x 2048
cells of 8x8 pixels, wrapping. A cell is `TILE4[TILE16[64BLOCKS[256BLOCK[WORLDMAP[sector]]]]]`,
each table a 4x4 grid of the next (WORLDMAP 8x8 sectors of 256 cells; only the first 640
bytes of 256BLOCK, 40 sectors, are used; sector 63 is open sea). Cells 160-191 are animated
water: `320 + ANIMCHAR[frame*32 + cell-160]`. CHARTYPE gives one class per cell (1 blocks).
Houses and castles are overlays from BUILDING, placed by the 47-slot list in LORE.EXE's data
(written to `world/buildings.txt`): level 0 is the roof, the last level the ground floor.


- `*.16` / `*.4`: LZW (LSB-first, 9-12 bit, clear `0x100`, end `0x101`) with a
  u32 uncompressed size. Decoded images are sprite lists with 4bpp packed pixels,
  palette index 0 transparent.
- `TILE16.TOL`, `CELLS.16`: tile sheets, 8x8 4bpp packed tiles.
- `CREATE.DAT`, `ENDGAME.DAT`: LZW text; `CONVERSE.DAT`: NUL-separated text.
- `WORLDMAP` (8x8), `CHARTYPE` (64x10), `256BLOCK` (32x32), `BUILDING` (48x51).

All conversion lives in `tools/extract_assets.py`; the engine reads a single
`assets.pak` made by `tools/pack.py`, so the original files are never needed at
runtime.
