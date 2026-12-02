# The entry contract

What a GBAdhoc XMB entry is, what it asks of GBAdhoc, and what every maker in this
repository writes. GBAdhoc's side of it is its *launch mode*
([GBAdhoc issue #29](https://github.com/ShoshinFauteux/GBAdhoc/issues/29)), in
GBAdhoc 4.6.0-beta.4 and later.

## The design

- **A small launcher per game, not a copy of the emulator.** An entry is a folder
  `PSP/GAME/<folder>/` (or `PSP/GAME/<category>/<folder>/`, see
  [Categories Lite](#categories-lite)) holding an `EBOOT.PBP` of about 130 KB plus its art, and a
  `launch.ini`.
  The EBOOT's code is the same launcher for every game (`launcher/`); what makes it a game is
  its PARAM.SFO title, its ICON0 (144x80) and PIC1 (480x272), and `launch.ini`.
- **The launcher starts the installed GBAdhoc** with
  `argv = { <GBAdhoc>/EBOOT.PBP, "launch", <rom> }`, through the firmware's own launch call for
  the device it is on (`sctrlKernelLoadExecVSHMs2` on a Memory Stick, `...Ef2` on a PSP Go's
  internal storage). Updating GBAdhoc updates every entry. Saves, save states, settings, cheats
  and art are the game list's own: a game is the same game from its entry or from the list.
- **No ROM is copied into an entry.** `launch.ini` names the ROM relative to GBAdhoc's `roms`
  folder, so an entry is never a shareable copy of a game.
- **GBAdhoc's launch mode:** the first session boots the named ROM with the list's own save and
  state paths. *Exit* returns to the XMB; *Quit to game list* opens the list. A ROM that is not
  there opens the list instead.

## launch.ini

```
rom = Pokemon - Emerald Version (USA, Europe).gba
gbadhoc = PSP/GAME/GBAdhoc
```

- `rom`: relative to GBAdhoc's `roms` folder (subfolders allowed, such as `GBA/` or `hacks/`),
  or an absolute `dev:/` path. Always the long names.
- `rom8` (only when a part of `rom` is not ASCII, such as `Pokémon`): the same path in FAT 8.3
  names, `GAMEBO~1/POKMON~1.GBA`. The Windows app reads them off the card.
- **The name the game is started under is settled by the launcher, on the PSP**
  (`shared/rom_resolve.h`). GBAdhoc keys a game's save, states and art on the path its own
  list opens the ROM by: each folder by the name the firmware lists it under, and the file by
  its long name when the firmware can open that, else by its 8.3 name. Which one it is for a
  name that is not ASCII depends on the PSP's firmware, so no maker can know it. The launcher
  finds each part of `rom` (or `rom8`) in its folder's own listing, by its long name or its
  8.3 alias, and passes GBAdhoc the path the list would use. So an entry starts the same game
  as the list, with the same save, whichever app made it. Entries made by 0.2.0-beta.1 have
  8.3 names in `rom` and the old launcher, which passes them on as they are: *Update entry*
  gives them the new launcher.
- `gbadhoc`: GBAdhoc's folder, `PSP/GAME/GBAdhoc` or `PSP/GAME/<category>/GBAdhoc`. A bare
  `PSP/GAME/...` is looked for on the entry's own device first, then on the other one (ms0: and
  ef0:), so an entry on a PSP Go's internal storage can start a GBAdhoc on its Memory Stick and
  the other way round.
- If GBAdhoc is not there (it moved after the entry was made), the launcher looks for its folder
  name, the last part of `gbadhoc`, in `PSP/GAME` and one folder down,
  `PSP/GAME/<folder>/<name>`, in each folder the rule below looks inside: on the entry's device
  first, then the other one. A folder counts when it holds `EBOOT.PBP` and `roms/` (an entry
  has no `roms/`, so it is never taken for GBAdhoc). Launchers in entries made by 0.2.0-beta.1
  do not look.

The launcher checks both before launching and says on screen what is missing.

## Categories Lite

[Categories Lite](https://github.com/codestation/gclite) groups the Game column by the folders
directly in `PSP/GAME`. A folder there that is not a game (it holds no `EBOOT.PBP`, `PARAM.PBP`
or `PBOOT.PBP`) is a category; with the plugin's prefix option on, a folder named `CAT_<name>` is
one. Version 1.6's sort option only hides two characters after it (`CAT_01Name`, `01Name`). The
games inside are real folders, `PSP/GAME/<category>/<game>/EBOOT.PBP`: the plugin changes what
the XMB lists, not the paths homebrew, the launcher or Windows see. One level only.

Every part of GBAdhoc XMB uses one rule for it (`shared/xw_core.h`, `xw_is_container`; the
launcher, which does not link the shared code, has the same test in `launcher/main.c`): GBAdhoc,
the PSP app and entries are looked for in `PSP/GAME` and inside each folder there whose name
starts with `CAT_` (any case) or that is not a game folder. Never deeper, never inside a game
folder; no maker writes an entry inside one either. The plugin's
settings (`seplugins/gclite.bin`) are not read; the rule covers every mode. It finds a little
more than the XMB shows (a non-`CAT_` folder with the prefix on, a filtered name), which does no
harm: launching goes by path.

- **Where new entries go:** beside GBAdhoc, in its category when it is in one, else in
  `PSP/GAME` as before. With the plugin's default *Show uncategorized: No*, a game directly in
  `PSP/GAME` is hidden, so an entry there would not show next to a GBAdhoc in a category.
- **Folder names:** in the plugin's *Folders* mode, `<category>/<folder>` is listed only up to 30
  characters (its readme). In a category, both makers cut the entry's folder name to
  `30 - length(category)` characters, at least 8 (`xw_folder_cap`); the XMB title comes from
  PARAM.SFO, so the name is never seen. Names that short often match, so a new entry goes in
  the first free one of `<name>`, `<name>_2` ... `<name>_99`, each cut to the same length with
  its suffix kept (`xw_folder_unique`, both makers); when all 99 are there, nothing is written.
  A new entry never replaces a folder that is there, another game's entry included; only an
  update writes into an entry's folder.
- **Updates and removal** happen where the entry is, on its own storage, in its own category:
  on a PSP Go an entry on the other storage is updated there, never copied beside GBAdhoc.
- **GBAdhoc's own path** is kept in 128 bytes by GBAdhoc (`g_dir_base`), the device included; a
  longer one is replaced by a default. The makers refuse to make entries for such an install.
- **Never written into:** a folder that exists and is not an entry (another program, or a
  category with the name an entry would get). Both apps pick the next free name (`_2`);
  `xmbwrap`, given a folder by hand, says so.

## The makers

All three write entries through the same code, `shared/xw_core.c`, so an entry is the same
bytes whichever one made it.

### Art in GBAdhoc's own folders

GBAdhoc 5.0.0 shows `<GBAdhoc>/hero/<ROM stem>.565` and `boxart/<ROM stem>.565` (then `.png`,
`.jpg`, `.jpeg`, `.bmp`); the stem is the ROM's file name without its extension. A `.565` is
the texture as the PSP samples it (16-byte header, RGB565 rows at the texture's stride): one
read, nothing to decode. Both apps write that file (`shared/xw_core.h`, `xw_565_from_rgba`:
the 4x4 ordered dither of GBAdhoc's `tools/heroforge/raw565.py`, bit for bit):

- a hero is 480x272 at stride 512;
- box art is fitted inside 128x128 at stride 128. GBAdhoc 5.0.0's list holds box art in a
  128-texel-wide texture and refuses a `.565` taller than that stride, though its box is
  128x176, so a tall cover is 91x128, not 126x176.

Art goes there **when it is fetched**, for one game or a batch, so GBAdhoc shows it with or
without entries, and when the owner picks a picture of their own for a game. Only into an
empty slot: a picture that is there (any of the five extensions) is never replaced, except
when the owner picks their own picture and says yes to replacing. The file is written under
another name and renamed (a rename onto a file fails on the PSP).

The PSP app downloads the art ready-made from
[GBAdhoc-heroart](https://github.com/ShoshinFauteux/GBAdhoc-heroart)'s `psp/` folder:
`psp/hero/<name>.565`, else `psp/<name>.png` (480x272), else the full-size master, which it
resizes itself; box art from `psp/boxart/<system>/<name>.565`, else the picture from
libretro-thumbnails. The Windows app converts what it downloads itself.

One limit: the Windows app names art by the ROM's long name. Where a PSP's firmware opens a
name that is not ASCII only by its 8.3 name, GBAdhoc looks for art under that 8.3 name, and
finds art for such a game only when the PSP app fetched it (it knows the name).

### On the PSP (`psp/`)

A standalone EBOOT. It finds GBAdhoc on the Memory Stick or the Go's internal storage, in
`PSP/GAME` or a category folder, scans its
`roms` folder (and any folders added in Settings), recognises each ROM by its No-Intro name,
fetches box art and hero art over Wi-Fi with TLS (mbedTLS), uses the owner's own pictures from
`PICTURE` and the folders in it (the Memory Stick's and a PSP Go's internal storage's), and
makes, updates and removes entries. The names it recognises are baked into the
EBOOT (`psp/gen/xmb_names.h`, titles only), so recognition works offline.

### On Windows (`desktop/`)

`GBAdhoc-XMB.exe` finds the PSP by itself (any drive letter; a PSP Go's internal storage is
`SONY "PSP" SS`, ef0:), scans GBAdhoc's `roms` and any folders added in Settings, recognises
each ROM against the No-Intro lists (libretro-database: checksum, file name or game code; a ROM
with a game's code but not its dump is a hack of it), fetches box art from libretro-thumbnails
(Named_Boxarts) and hero art from GBAdhoc-heroart, shows each entry in a preview of the XMB,
and makes, updates and removes entries one at a time or as a queue.

- One exe, nothing to install: a C host with the UI inside it, shown in the WebView2 runtime
  that Windows 10 and 11 include (the app explains what to do if it is missing).
- Writing is staged: an entry is written to `<GBAdhoc>/xmb/stage/`, flushed, read back and
  only then moved into PSP/GAME in one rename. Pulling the cable never leaves half an entry in
  the XMB; the next scan finishes or undoes what was interrupted (an update too: the old entry
  goes aside and the new one in), and a queue resumes at the game it stopped on. An entry for
  a category is staged as `<category>~<name>` (a name never holds `~`), so the next scan
  finishes it in the same category. The stage is on the entry's own storage, for that one
  rename: an update of an entry on a PSP Go's other storage, which has no GBAdhoc folder, is
  staged in `PSP/xmb/` there, removed again once empty.
- **Which PSP it is.** A drive letter is not an identity: with two PSPs, the second gets the
  first one's letter when the first is unplugged. Each storage carries an id of its own, 16
  random hex digits in `PSP/COMMON/GBAdhocXMB/id.txt`, written the first time the app sees it
  (a PSP Go's two storages each have one). The storage shown, and a queue, go by that id: an
  interrupted queue resumes only on the PSP it was started on, on whichever letter it comes
  back; another PSP is told the queue is not its own. With two PSPs connected the rail lists
  both and marks the one shown.
- The PSP app's `custom` folder is found where the app is: `PSP/GAME/GBAdhocXMB`, or a folder
  of that name, or titled *GBAdhoc XMB*, in a category folder.
- Lists and art are cached in `%LOCALAPPDATA%\GBAdhoc XMB`; GitHub's API is asked a few times a
  week (ETags), and when it rate-limits, thumbnails.libretro.com is used instead.

### On the command line (`tools/xw_cli.c`)

`xmbwrap.exe` (built with the desktop app) makes one entry:

```
xmbwrap.exe --rom-file G:\PSP\GAME\GBAdhoc\roms\Game.gba [--title T]
            [--icon IMG] [--background IMG] [--no-art] [--folder NAME]
xmbwrap.exe --rom-file G:\PSP\GAME\CAT_Emu\GBAdhoc\roms\Game.gba --folder CAT_Emu/NAME
```

Any PNG, JPEG or BMP works as art; the icon is fitted into 144x80 and the background fills
480x272.

## Testing

- `tools/test_core.sh` (WSL or Linux, docker): a fake card, one entry per case, each checked by
  `tools/check_entry.py` (PBP layout, DATA.PSP is the launcher's, art sizes, launch.ini), and
  every PARAM.SFO byte-identical to the SDK's own `mksfoex` for the same title; GBAdhoc and
  entries in category folders (`CAT_`, none, sorted), and the shared PSP/GAME rules
  (`shared/tests/test_paths.c`). It also runs the No-Intro matcher's unit test and builds the
  shared code with psp-gcc.
- `launcher/tests/test_launch.sh` (WSL or Linux, docker, a PPSSPP SDL build): the launcher in
  PPSSPP, starting a probe in GBAdhoc's place that records its argv: GBAdhoc at the top, in a
  category, moved into one, out of one and between two; two folders down and inside a game
  folder (not found: the launcher must say so); two installs (launch.ini's wins); a GBAdhoc
  folder of another name, as launch.ini says and moved; and a PSP Go: GBAdhoc on the other
  storage, moved there, and a copy on each (the entry's own storage first). PPSSPP has no ef0:,
  so the launcher is built with `shared/tests/psp_go_sim.h` (tests only), which sends ef0: file
  calls to `ms0:/EF0`.
- `launcher/tests/test_real_gbadhoc.sh <GBAdhoc zip>` (WSL or Linux): a real GBAdhoc release in
  `PSP/GAME/CAT_Emulators/GBAdhoc`, started in PPSSPP from an entry beside it; passes when GBAdhoc
  ran from that folder (it makes its `roms/GBA`, `GB`, `GBC` there, not its default folder).
- `desktop/test_app.sh` (Windows, Git Bash): the real app, host, WebView2 and UI, on fake PSPs
  made by `desktop/tests/make_fakepsp.py` (placeholder ROMs, no games), offline, including
  a pulled cable in the middle of a queue and a PSP Go's internal storage; and with category
  folders: GBAdhoc, the app and entries in them, an unplug while writing into one, GBAdhoc moved
  after entries were made, a category named like an entry, an entry inside a game folder (never
  found), and a Go with entries on the other storage (updated and removed there, an update there
  interrupted by an unplug and finished by the next scan); an update interrupted on GBAdhoc's
  storage too.
- `psp/tools/run_ppsspp.sh` (Linux or WSL, a PPSSPP SDL build): the PSP app on a fixture card
  from `psp/tools/make_fixture.py` (empty placeholder ROMs), driven by a key script, with
  screenshots. `psp/tools/test_categories.sh` runs it with category folders (the app in one
  too, an entry inside a game folder never found), GBAdhoc moved after an entry was made, none at
  all, and a PSP Go (the app built with `shared/tests/psp_go_sim.h`): GBAdhoc in a category on
  ef0:, entries on both storages made, updated and removed where they are.
- `psp/tools/test_art.sh` (the same tools; the app built with `XMB_NETTEST=1` against
  `psp/tools/artserver.py`, a local server that plays the art hosts and their faults): the
  ready-made `.565` pack, the published 480x272 hero PNGs, no pack, a picture GBAdhoc already
  has (kept), the setting off, a network's sign-in page instead of a picture, cut downloads,
  503 and 429 answers, a stalled answer, every host down, a batch that stops after two failed
  games, and the owner's own picture as hero and box art. `tools/check_565.py` holds GBAdhoc
  5.0.0's own loader tests for a `.565`.
- `shared/tests/test_resolve.c` (host, run by `tools/test_core.sh`): the ROM-name rule on a
  model card listed by four model firmwares; the result must equal what GBAdhoc 5.0.0's own
  scan gives. `launcher/tests/test_launch.sh` runs the launcher with such names in PPSSPP,
  which opens every long name and reports no 8.3 names: the 8.3 side needs a PSP (below).
- `make XMB_LABTEST=1` in `psp/` (never a release; `psp/labtest.c`): the PSP app as a GBAdhoc Lab task on the
  test rig's consoles -- boot and scan, Wi-Fi, art, making entries, an entry launched into GBAdhoc -- with every step's
  memory and each entry's files checked. A release build is byte-identical with or without it.
- On hardware, a ROM whose name is not ASCII (it settles which name this PSP's firmware
  opens, and that an entry and the list share one save):
  1. On the PC copy any GBA ROM twice into `PSP\GAME\GBAdhoc\roms\GBA\`, as `Pokémon Rojo.gba`
     and `Pokémon Verde.gba`.
  2. On the PSP start GBAdhoc, open the GBA list, start *Pokémon Verde*, save in the game, exit
     to the XMB.
  3. On the PC look in `PSP\GAME\GBAdhoc\saves\GBA\`: `Pokémon Verde.sav` means this firmware
     opens long names, `POKMON~2.sav` (or `~1`) that it uses the 8.3 ones.
  4. With the Windows app make the entry for *Pokémon Verde*. Its `launch.ini` has
     `rom = GBA/Pokémon Verde.gba` and `rom8 = GBA/POKMON~2.GBA`.
  5. On the PSP start that entry: the save made in step 2 must be there. Save again, exit. On
     the PC `saves\GBA\` must still hold one save for Verde (the same file, newer), and none
     for Rojo.
  6. In the PSP app, *Pokémon Verde* must read *In XMB*, with no separate *ROM missing* row.
- On hardware: an entry on the Memory Stick and one on a PSP Go's internal storage; Exit, Quit
  to game list, sleep in the launched game, a save made from the entry seen from the list.
