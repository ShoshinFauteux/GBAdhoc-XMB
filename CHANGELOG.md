# Changelog

## 1.0.4 (2026-12-13)

**Online over USB, ready for GBAdhoc 5.1.0: its PSP side is out, and both now run on real
PSPs.**

- **Windows app, online over USB: a PSP whose server setting names this PC still finds rooms.** A
  PSP that once played through this PC's own relay keeps its address as its server. Over USB, the
  PSP now asks this app about that address: if nothing is hosting on it, the PSP uses the public
  server instead of showing *No room list*, and the Online tab's log says so in one line. When
  this PC really is hosting, nothing changes. Needs GBAdhoc 5.1.0 or later on the PSP;
  older apps and PSP builds still link with each other as before.
- **Tested on hardware:** a PSP Go online over USB through this app: Find a match, a trade, and
  hosting from Open rooms with Link Cable and with Wireless Adapter; Quick match between the Go
  over USB and a PSP-3000 over Wi-Fi; a PSP-1000 over USB trading Pokémon Emerald online with a
  PSP-3000 over Wi-Fi, each hosting, and in Open rooms and Quick match. With this app's driver
  and bridge, a PSP-3000 was online in about 1 s over USB instead of about 12 s on its Wi-Fi.
- **Ships as the installer only**, which also installs the USB driver; there is no separate
  portable exe for this version.
- **PSP app:** unchanged (the 1.0.2 EBOOT; it still shows version 1.0.2).
- Docs: the README and the installer's README name GBAdhoc 5.1.0 as the PSP side.

## 1.0.3 (2026-12-08)

**A Windows installer, which also sets up the USB driver for playing online over USB.**

- **Windows: `GBAdhoc-XMB-Setup-1.0.3.exe`, the installer (recommended).** One Windows prompt;
  the app in Program Files, a Start menu shortcut, a desktop shortcut if you want one, and
  GBAdhoc XMB in Settings › Apps (publisher GBAdhoc). The portable zip stays: the same exe,
  nothing installed.
  - **The USB driver at install time** (ticked by default, Windows 8 or later): the installer
    runs the app's own driver step (the same code as *Install driver…*), so WinUSB for the PSP in
    *USB (via PC)* mode is ready before you ever plug it in. With the PSP unplugged, the driver
    waits in Windows' driver store and binds the first time it is plugged in. A driver that is
    already there is left alone. If it cannot be installed, setup says why and the app's button
    still works.
  - **Updates in place**: a newer installer installs over this one in the same folder and keeps
    your choices. A running GBAdhoc XMB is closed first, after asking.
  - **Uninstall** removes the app and its shortcuts, then asks whether to remove the USB driver
    this app installed (only its own package and certificate; one Zadig installed is left) and
    the app's settings and downloads in `%LOCALAPPDATA%\GBAdhoc XMB`. Entries, ROMs and saves
    on the PSP are never touched.
- **Windows app, the USB driver:** installed with the PSP unplugged, it now also reaches a PSP
  that was plugged in before without a driver (Windows had remembered it as "no driver").
- **PSP app:** unchanged (the 1.0.2 EBOOT; it still shows version 1.0.2).
- Docs: the README's Install section offers the installer first and the zip as the portable
  choice; its features no longer say "nothing to install".

## 1.0.2 (2026-12-08)

**GBAdhoc Link in the Windows app: a PSP online over USB (experimental; the PSP side comes with
GBAdhoc 5.1.0, coming soon). And one game, one XMB entry.**

- **Both apps: no second entry for a game.** Cases that gave a game two XMB entries, or two rows:
  - **PSP app: a ROM in two folders is listed once**, as the Windows app now does (the same file,
    e.g. `roms/Tetris.gb` beside `roms/GB/Tetris.gb`: same name, size and CRC-32). *Make all*
    gave each copy its own entry.
  - **Windows app: Resume after the PSP was away reads it again first.** A queue stopped by an
    unplug resumed on what the page knew before; a game made meanwhile (in the PSP app, say) got
    a second entry. Resume also goes on from where it stopped, never from the start again.
  - **PSP app: an entry whose ROM is there always gets its game.** With a stale entry for the same
    file name (its ROM moved away) listed first, the game took the stale one ("ROM moved") and
    its real entry showed as "ROM missing".
  - **Both apps: a second entry for one game is called that.** Two entries that start the same
    ROM (made by both apps, or copied by hand) showed one of them as "ROM missing" though the ROM
    is there; it now says *Second entry*, names the other, and offers Remove.
- **Windows app, PSP over USB:** *Stop* stays stopped while the PSP stays plugged in (any device
  change used to start the link again); *Uninstall* stops the link before it removes the driver;
  a PSP that has WinUSB and still cannot be opened no longer offers *Install driver* (it says why
  instead); the driver check no longer shares one buffer between two threads; the link log no
  longer points at an INSTALL.txt the app does not have.
- **Windows app: a PSP online over USB (experimental).** GBAdhoc Link, the PC end of GBAdhoc's
  USB connection mode (*USB (via PC)* in GBAdhoc's Online › Network, coming with GBAdhoc 5.1.0),
  is built into the app: the PSP's online datagrams come over the cable and leave through this
  PC's network. The Online
  tab's new **PSP over USB** section says *Waiting for your PSP*, *PSP connected via USB* or *In a
  session*, with the cable's round trip, kB/s each way and the datagram counts, and says plainly
  what is wrong: the driver missing, another driver on the PSP, the PSP in its memory-stick USB
  mode, another program holding it. The link runs on its own threads; it starts by itself when
  the PSP appears in that mode (Windows' device list, read only: no other USB device is touched).
  The core is vendored unchanged from GBAdhoc (`desktop/third_party/gbadhoc-link`).
- **Windows app: the PSP's USB driver in one click.** *Install driver…* puts Microsoft's WinUSB on
  the PSP in USB (via PC) mode (054C:01CF) only, with libwdi as Zadig does: an explanation first,
  then one Windows prompt. *Uninstall* removes the driver, its certificate and the device's entry.
  WinUSB as Windows 8 and later have it: no Microsoft files in the app, and **Windows 7 and older
  are not supported** for USB mode (the app says so).
- **Windows app: the two USB modes told apart.** A PSP in USB (via PC) mode takes the app to the
  Online tab and shows in the side bar as such; back in its memory-stick mode, to the Library.
- **Windows app: the notification area.** While the USB link runs, closing or minimising the
  window keeps the app (and the PSP's session, and a hosted room) running in the notification
  area; *Quit* there stops the link cleanly.
- **Windows app: a Lab console's Memory Stick is never touched.** A volume with a `GBALAB` folder
  at its top (a GBAdhoc-Lab console's card, mounted only during the Lab's windows) is not listed
  as a PSP: no scan, no id, no art, no entries; the side bar names it "Lab console (ignored)". The
  app used to write its id file to every PSP volume it saw, and could pick such a card as the PSP
  to work on.
- **Windows app: the id file is written only to the PSP you work on** (when it is scanned), not
  to every PSP volume that appears.
- **Windows app: Get art and Make no longer stall.** A queue works on the PSP it was started on:
  if that PSP goes away it pauses ("PSP disconnected"); it no longer moves to another PSP that
  appeared meanwhile (it used to write the next game's art there, then stop for good on that
  game). A game whose lookup or write does not answer in 2 minutes is skipped with a note, and
  the queue goes on.
- **Windows app: a ROM in two folders is listed once** (e.g. `roms/Tetris.gb` beside
  `roms/GB/Tetris.gb`, same file): the copy kept is the one an XMB entry starts, else the one in
  GBAdhoc's `roms/GB`, `roms/GBC` or `roms/GBA`.
- **Windows app: the driver install shows its time.** While Windows installs the driver (a minute
  or two), the dialog counts the seconds and says it closes by itself when done.
- Licences: libusb (LGPL-2.1) and libwdi (LGPL-3.0, its WinUSB templates modified for Windows 8+)
  are statically linked; the Windows exe as a whole is distributed under the GPL, version 3 or
  later. NOTICE, THIRD_PARTY.md, LICENSES/.

## 1.0.1 (2026-12-03)

- **PSP app: Woodblock Night draws its cards dark.** The title card and *Box + title* were
  paper in both looks; by night they are now the Windows app's dark card: a near-black ground,
  moon-cream text, a darker moon and the night's system rules. That covers the Library's tiles,
  the game page, the XMB preview and the ICON0 written when you make or update an entry in
  Night, as on Windows (the card follows the look you are in when the entry is made). Entries
  already in the XMB keep the icon they were written with until you update them. Woodblock by
  day is unchanged.
- **PSP app: switching the look no longer leaves an icon in the other one.** An icon that was
  being drawn while you changed between Woodblock and Woodblock Night could keep the look it
  started in; it is now drawn again in the new one.

## 1.0.0 (2026-12-03)

**Woodblock: both apps in the GBAdhoc print's colours, and in motion.**

- **Two looks, the same on the PSP and on Windows: Woodblock and Woodblock Night.** Mono,
  Graphite, Slate, Teal and Classic are gone, and so is the Windows app's theme row in
  Settings. A PSP that had one of them chosen starts in Woodblock; on Windows, *Light* and
  *Dark* at the foot of the side bar are the whole choice, and a theme saved by an older
  version is ignored (the saved Light or Dark is kept).
- **PSP app: Woodblock is the new look, and the default**: warm paper, indigo ink, the moon and the
  mountains of the 5.0.0 print on the start screen and on an empty library, game and screen
  names in Shippori Mincho. **Woodblock Night** is its dark side, on the GBAdhoc site's
  ground. The ground is one flat colour (nothing to band on the LCD), every piece of text is
  4.5:1 or better against what it sits on, and status is the lobby's: green is in the XMB,
  amber is waiting for art, the seal red is something wrong. The wordmark is the real one,
  from its SVG.
- **The icons it writes are paper cards.** The title card (a game with no art) and *Box +
  title* are drawn on the print's paper with an ink title and a 3 px rule in the system's
  colour, the same in every theme: an icon belongs to the XMB, not to the app's colours.
  Titles are set in Shippori Mincho; *Settings › Icon titles* switches them to Inter. The
  other layouts (Blur frame, Smart fill, Stretch, Fitted) are unchanged. Entries already in
  the XMB keep the icon they have until you update them.
- **A game with no hero art gets the woodblock night plate behind it in the XMB**, instead of
  nothing: a night view of the print, painted dark where the XMB puts its own text. On by
  default; *Settings › Woodblock background* turns it off (the XMB's own wave shows, as
  before). When hero art is found for the game later, updating the entry uses it.
- **The app's own icon and background in the XMB** are the brand's too: the wordmark over the
  moon on paper, and the night plate. The amber pill is gone.
- **It moves.** A change of screen cross-fades in a fifth of a second with a short slide in
  the direction you went (forward to the left, back to the right); the art pickers come up
  from a little smaller; dialogs fade in and out. In every list the highlight glides to the
  row and the list scrolls to keep a row of margin around it; the library's strip and its
  focus ring do the same sideways. A held button repeats faster the longer you hold it, the
  list eases to a stop when you let go, and it gives a little at either end. Icons and
  backgrounds fade in as they load. All of it follows the clock, not the frame count, and a
  press is never held up by an animation: it bends it.
- An empty library says what to do and offers *Add a folder* and *Rescan* on the spot.
- **60 frames a second on a PSP-1000 and a PSP-3000**, measured on both: the library takes
  9 ms of a frame's 16.7 (the old app took 22 ms there and ran at 30). What a PSP was slow
  at turned out to be pictures stored in plain rows, measuring the same text every frame,
  and painting the screen twice.
- About 0.6 MB more memory free while the app runs (the ground is one colour and needs no
  full-screen picture). The app file is 0.5 MB larger (the serif faces and the print).
- **Windows app: Woodblock, the default.** Warm paper and indigo ink by day, the
  site's dark ground with moon cream as the one light by night: *Light* and *Dark* at the foot
  of the side bar are its two forms. Names are set in Shippori Mincho (screen names, a game's
  title, dialog titles); everything you read while working stays Inter. Buttons, chips and
  pills are pills, hairlines are solid, and nothing is violet except the 3 px rule under a
  Game Boy Advance icon. The print itself shows only where a screen is otherwise empty:
  *Connect your PSP*, the Home banner, and the foot of the side bar.
- **The side bar is glass.** One band of the print runs the full width of the window, under
  the side bar too, and the side bar shows it softly blurred, so each cloud carries on across
  its edge at any window size. The band is cut from the new 3840-pixel woodblock plate
  (`desktop/mkclouds.py`), so it is never drawn above its own size, at any Windows scaling; the
  icons on the cards and the PSP's picture are drawn at their own pixel size too.
- **Icons drawn in Woodblock.** A game with no art gets a paper title card (a quarter moon,
  the system's name, the title in the serif), and the default *Box + title* icon is the box
  art beside the title on the same card; both carry the system's colour as a rule along the
  foot. By night the card is the dark one. The earlier themes' coloured title cards and their
  *Box + title* over blurred art are gone with them.
  The cards in the library show these icons sharp at any window size.
- **No hard cuts.** Changing section, opening a game and switching Dark and Light go through
  short transitions (180 to 280 ms, one easing curve); dialogs fade and scale in, centred; the
  queue sheet slides. The library is built once and updated in place: it keeps its scroll
  position, cards come in with a small stagger on the first load only, art fades in as it is
  ready, and one ring glides from card to card. Arrow keys and a gamepad (d-pad or stick, A to
  open, B to close) move that ring, with Enter or Space to open. *Reduce motion* in Windows
  turns all of it off. Measured with 499 games: 60 frames a second while scrolling, typing in
  the search box and moving by keyboard.
- **Online: codes as tiles, two invites, each labelled.** The room code and the invites are
  drawn as code tiles (as on the lobby) and are inked in when they appear; the note carries
  the link light, which changes state smoothly. The two invites say who they are for:
  **Internet invite**, for friends elsewhere, and **LAN invite**, for PSPs on this Wi-Fi. A PSP
  at home must use the LAN invite: a router does not loop its public address back, and a PSP on
  a WPA2 plugin hears no broadcasts, so the old line "PSPs on this network find this PC by
  itself" was wrong for it and is gone. The tab also says that the
  PSP's Code box takes more than four places: press → after the 4th letter to type more. A
  room's row says *Linked* or *Waiting*; *Via host* is now *Via this PC*.
- **The message to send a friend no longer asks for a BIOS file.** It said "the same GBAdhoc
  build, with gba_bios.bin in place", the opposite of GBAdhoc's guidance. It now says: both
  PSPs need GBAdhoc 5.0.0 and the same BIOS setup, easiest with a fresh install and no
  `gba_bios.bin`. The README's desync answer says the same.
- **A new app icon,** drawn in code at every size from 16 to 256: a paper square, the moon, an
  ink band and the logo's seven-colour rule.
- **README:** the animated hero again, in Woodblock (the Windows app recedes, the PSP turns to
  the camera and its screen plays the PSP app at work, ending on Woodblock by day and by
  night), the lockup with the outline XMB badge, and every picture of both apps in Woodblock.

**Art you get in the app shows in GBAdhoc, and arrives faster.**

- **Art goes into GBAdhoc's folders when it is fetched**, in both apps, for one game or a
  batch. It was copied there only when an entry was made, so art fetched with *Get art* never
  showed in GBAdhoc. It is written as `<ROM name>.565` in `hero/` and `boxart/`, the file
  GBAdhoc 5.0.0 loads first: the picture already in the PSP's own format (a hero 480x272, box
  art inside 128x128, dithered). Only into an empty slot; a picture that is there is kept.
  Running *Get art* again on a game whose art is in the app's cache puts it there with no
  download.
- **The PSP app downloads art ready-made.** It asked for each hero's 1.3 MB master and resized
  it itself. It now asks GBAdhoc-heroart's `psp/` folder: the hero as a `.565` or as a 480x272
  PNG (published, about a seventh of the bytes, nothing to resize), box art as a `.565` of at
  most 33 KB, and only for a title that is in neither the picture as before. A batch does not
  download again what GBAdhoc already has.
- **Use your own picture (both apps).** Pick a picture as a game's hero or box art and it also
  becomes GBAdhoc's art for that game, resized, cropped and dithered to a `.565`. On the PSP
  the picker lists the pictures in `PICTURE` and the folders in it, on the Memory Stick and a
  PSP Go's internal storage (where the PSP's browser saves them); PNG, JPEG and BMP up to
  960x640. On Windows, any picture file. A picture GBAdhoc already has is replaced only after
  asking.
- **Only a picture is kept.** A network that answers every request with its own sign-in page
  (a hotel, a cafe) had that page saved as box art, which was never fetched again. Such an
  answer is now a network failure, the HTTPS mirror is asked, and a page an earlier version
  kept is removed.
- **A batch stops when the network keeps failing**: after two games in a row, with the step
  that failed, instead of waiting out every retry for every game.
- New setting on the PSP, on by default: *Put art in GBAdhoc's folders*.

**A game whose name has an accent starts from its entry with the same save as from GBAdhoc's
list.** The Windows app wrote such a ROM's whole path in FAT 8.3 names
(`GAMEBO~1/POKMON~1.GBA`); GBAdhoc keeps the save under the name its own list opens the ROM
by, which can be the long one, so the entry had a save of its own, and the PSP app showed the
entry as *ROM missing*. `launch.ini` now has the long path, and the 8.3 one beside it
(`rom8`); the launcher looks the ROM up in its folder on the PSP and starts it under the name
GBAdhoc's list uses. Entries made by 0.2.0-beta.1 keep working as they did; *Update entry*
gives them the new launcher.

**Two PSPs (Windows app).** A queue interrupted on one PSP could be resumed onto another one
that took its drive letter. Each PSP storage now carries an id of its own
(`PSP/COMMON/GBAdhocXMB/id.txt`, written once): a queue resumes only on the PSP it was started
on, on whichever letter it comes back, and another PSP is told the queue is not its own. With
two PSPs connected, the rail lists both, marks the one shown, and shows one plugged in later.

**Smaller fixes.**

- Windows app: the *Save* mark looks where GBAdhoc 5.0.0 keeps the save (`saves/`, mirroring
  `roms/`) and nowhere else; an entry in a folder renamed by hand can be updated and removed.
- PSP app: after removing an entry whose ROM is gone, the page no longer shows another game;
  `.agb`, `.cgb` and `.sgb` files are no longer listed (GBAdhoc does not run them as what they
  are); a new entry that cannot be written whole (a full Memory Stick) leaves no broken folder.
- `build.sh` regenerates the launcher the PSP app embeds when it is out of date, so both apps
  always write the same launcher.

**Checked against GBAdhoc 5.0.0.**

- **Entries start GBAdhoc 5.0.0.** In PPSSPP, an entry started the released 5.0.0, which opened
  the ROM `launch.ini` names and used its `saves/` folder (a save left beside the ROM, as 4.5.0
  kept it, was moved to `saves/GBA/hacks/`; another game's was not touched). Also from a
  Categories Lite folder (`launcher/tests/test_real_gbadhoc.sh` with the 5.0.0 download).
- **The online host runs GBAdhoc 5.0.0's relay** (`shared/relay`, from tag `v5.0.0`): the same
  core and wire format as the players' relay. Against the core in 0.2.0-beta.1 it keeps a PSP
  that is silent for up to 45 s (was 20 s), carries 1000 datagrams and 256 KB a second per player
  (was 300 and 64 KB), offers a router forward as a third direct path, and tries a direct path
  when only one side is behind a symmetric NAT.
- **The PC answers GBAdhoc 5.0.0's home relay discovery**: a PSP that asks on the home network
  is told where the PC is, once the PC knows its public address (UPnP). A PSP on a WPA2 plugin
  hears no broadcasts, so a PSP at home should use the LAN invite (see *Online* above).
- **Windows app: the Save mark** follows GBAdhoc's `saves/` folder for a ROM in any sub-folder
  (`roms/racing/Game.gba` saves to `saves/racing/Game.sav`); it looked only in `saves/` and
  `saves/GBA`, `GB`, `GBC`.

**Network reliability (PSP).**

- **A new Wi-Fi connection from inside the app.** *Settings › Network* opens a Wi-Fi panel:
  the saved connections, and *New connection*, or *Set up a new connection* on a PSP that has
  none. The app scans, you pick the network and type its password in the PSP's keyboard
  (checked before anything is saved), and the connection is saved into the first free slot
  the way the XMB's own Network Settings save one, then connected and tested. A saved
  connection is never changed, a failed test offers to type the password again, keep it or
  remove it, and the password is never logged. Before, a PSP with no saved connection had to
  quit to the XMB to make one.
- **Hotspots connect.** The connection that worked last is remembered (`net.ini`) and tried
  first, each connection gets 30 s and up to three attempts, and the firmware's own error code
  is shown and logged (such as `80410A0B`, a timeout).
- **Art downloads retry.** Four tries with growing waits, a cut-off download resumed where it
  stopped, the GitHub mirror when thumbnails.libretro.com fails, and a message that names the
  step and code (*Hero art failed: TLS ... after 4 tries*) with *Try again*. A network failure
  is no longer remembered as "no art".
- **A name lookup that hangs is stopped.** After 5 s the app asks the connection's DNS servers
  itself, and a batch looks each host up once. Every attempt has an overall time limit.
- **XMB Net Test** (`./build.sh netdiag`, a separate EBOOT): a one-time Wi-Fi measurement for
  art downloads. It writes only its own log.
- Tests in PPSSPP against a fault-injecting server: cut downloads with and without resume, 503
  and 429 answers, a stalled answer, a dead mirror, everything down, a name that does not
  resolve, a hung lookup.

**GBAdhoc in a Categories Lite folder ([#1](https://github.com/ShoshinFauteux/GBAdhoc-XMB/issues/1)).**
With GBAdhoc in `PSP/GAME/CAT_Emulators/GBAdhoc`, neither app found it. Both apps and every entry
now look in `PSP/GAME` and one folder down, in the category folders, as Categories Lite uses them.

- **Every mode, no settings read.** A category is a folder in `PSP/GAME` named `CAT_<name>`, or
  any folder there that is not a game (the plugin's prefix option on or off); sorted names
  (`CAT_01Name`, `01Name`) too. One level only, as in the plugin. GBAdhoc, the PSP app and its
  `custom` folder, and entries are all found this way, on the Memory Stick and a Go's internal
  storage.
- **New entries go beside GBAdhoc:** in its category when it is in one, else in `PSP/GAME` as
  before. By default Categories Lite hides games left directly in `PSP/GAME`, so an entry there
  would not show. In a category the entry's folder name is cut so the category and the name fit
  the plugin's Folders mode limit of 30 characters (8 at least); the XMB title is unchanged.
- **Entries moved by hand** to a category are found there, and updated and removed in place
  (in any number of category folders; the PSP app looked in 64 at most).
  Both apps now update an entry on its own storage: on a PSP Go, an update of an entry on the
  other storage was written beside GBAdhoc, leaving the old entry behind (and, for one in a
  category, making that category on GBAdhoc's storage). The Windows app also removes such an
  entry there.
- **GBAdhoc moved after entries were made:** the launcher looks for GBAdhoc's folder name in
  `PSP/GAME` and in each category folder there (never inside a game), the entry's storage first,
  when it is not where
  `launch.ini` says. Moving GBAdhoc into, out of or between categories keeps every entry
  working. The apps show such an entry as *GBAdhoc moved*, and *Update entry* writes the new
  path. Entries made by 0.2.0-beta.1 have the old launcher: update them after moving GBAdhoc.
  On a PSP Go with GBAdhoc on both storages, an entry whose `launch.ini` names the other
  storage's GBAdhoc is not *GBAdhoc moved*: the launcher starts that one (the Windows app said
  so when it showed the entry's own storage).
- **A new entry never replaces another one.** Folder names cut for a category often match
  (*Need for Speed: Carbon* and *Most Wanted* both start `XMB_Need_for_Spee` in
  `CAT_Emulators`). Both apps now make a new entry in the first free one of the name, `_2` ...
  `_99`, cut to the same length, the suffix kept; when all are taken they say so and write
  nothing. The Windows app used to write a new entry over another game's entry of the same name
  without a word ("Make all" left 55 entries for 64 games in `CAT_Emulators`; 62 at the top of
  `PSP/GAME`, as in 0.2.0-beta.1, where *Underground 2* replaced *Need for Speed: Underground*
  and *Shaman King: Master of Spirits 2* the first one). The PSP app stopped at `_19` and then
  wrote over the 19th.
- **Safer writes.** No maker writes into a folder that is there and is not an entry, such as a
  category with the name an entry would get (both apps take the next name, `_2`), nor an
  entry inside a game folder, where it would never be found. Entries
  are refused when GBAdhoc's own path is longer than GBAdhoc holds (127 characters with `ms0:/`;
  GBAdhoc runs from a default folder past that); the Windows app checked 200. The PSP app no
  longer cuts that path at 95 characters.
- **Fixed (Windows app): an update cut off by an unplug** just before the new entry replaced the
  old one is now finished by the next scan. Its staged copy used to stay, and the entry kept
  its old content.
- **Tests.** The launcher in PPSSPP with a probe in GBAdhoc's place: at the top, in a `CAT_`
  category, moved into a category with no prefix, out of a sorted one, between two (passing a
  same-named folder without `roms/`), two folders down and inside a game folder (refused, and
  said so), two installs (launch.ini's wins), a GBAdhoc folder of another name, and a PSP Go:
  GBAdhoc on the other storage, moved there, or on both (the entry's storage first); the
  0.2.0-beta.1 launcher fails every move. The real GBAdhoc 4.6.0-beta.4.1 started from an entry
  in `PSP/GAME/CAT_Emulators` in PPSSPP runs from its own folder there
  (`launcher/tests/test_real_gbadhoc.sh`). The PSP app in PPSSPP: GBAdhoc and the app in
  categories, `CAT_` and sorted with no prefix, a homebrew with the new entry's name, an entry
  inside a game folder (not found), GBAdhoc moved, no categories, a PSP Go with GBAdhoc in a
  category on the internal storage and entries on both, a name and its `_2` to `_19` taken (`_20`),
  every name taken (refused), an entry in a 197-character category updated in place, and 70
  category folders before GBAdhoc's. The Windows app: four category styles,
  an unplug while writing into a category, GBAdhoc moved, a category named like an entry, an
  entry inside a game folder, a Go with GBAdhoc on one storage and entries on the other,
  updated, removed and an update cut off by an unplug there, a Go with GBAdhoc on both, and
  games whose cut names match made with the Make button and *Make all* (each its own folder;
  every name taken: refused). PPSSPP has no Go internal storage,
  so the Go cases run with a test build that keeps it in a folder of the Memory Stick. Not yet
  run on hardware.

## 0.2.0-beta.1

**Friends outside your network join with a code (Windows, experimental).** A PSP no longer has
to be pointed at this PC with `online_relay`: it types a code in GBAdhoc's Wireless › Online ›
Join with code.

- **Room code, via the directory.** Hosting picks a four-letter room code and lists it in a small
  directory on the shared server (`relay.rayquaza.ca`, GBAdhoc's new REGISTER / LOOKUP messages).
  A PSP looks the code up and then talks only to this PC; the directory never carries game
  traffic. Registration is refreshed every 60 s (32 bytes, answered with 24) and removed on Stop.
  On by default: Settings › *List the room in the directory* (`XMB_DIRECTORY=off` for experts).
- **Invite code, no server.** Eight Crockford base32 characters (this PC's public address and a
  CRC-8 check, the default port), eleven with another port (address, port, CRC-7). Works when
  the directory is down; the tab then puts it first. A LAN invite code is shown for PSPs at home.
- **Direct or via host.** Two PSPs that join this PC are introduced and hole-punch a direct path;
  this PC forwards only when that fails. Each player's row says *Direct* or *Via host*.
- **The same relay core**, vendored again from GBAdhoc (`shared/relay/README.md`):
  the directory, the home code, `relay_dirclient.c` and `invite_code.h`.
- **What it costs the shared server:** about 3.8 KB of UDP payload per two-player room-hour by
  room code (measured: 3,480 B an hour to stay listed, 176 B to register, 105 B per lookup),
  about 7 KB with IP/UDP headers. A room joined only by invite code costs the server just its
  registration.
- **Tests** (loopback only): the desktop-host + directory NAT model and the invite-code tests
  (every single typo and swap refused), fuzzing over the new messages, the Online tab's codes on
  fixtures, and a discovery run of the real host code: it registers with an in-process directory
  on 127.0.0.1, one console joins by the room code, the other by the invite code, and Stop frees
  the code. In PPSSPP, two GBAdhoc instances joined a desktop-mode host by invite code alone,
  went direct, and completed an Emerald Union Room trade; then again with one PSP by room code
  (one LOOKUP at a loopback directory, 393 B there for the whole session) and the other by invite
  code (GBAdhoc `docs/ONLINE-TUNNEL.md`). The
  fuzzer no longer checks a timer's PEER LEFT as a reply (a false "amplification" on one seed).
- **How the codes work:** both codes, one PSP Join box (room code first, invite code as
  the backup); codes never expire (an invite is valid while the address and port stay the same);
  the public address hidden until *Show* (an invite code encodes it, so that is cosmetic for
  anyone holding the code); no QR code; relay via this PC when the punch fails.
- **Both players join.** On the PSP both press *Join with code*; the first in hosts the session
 . The PSP's online module checks the code (4 letters, or an
  invite's check) before it opens a socket, so the PSP app's boot memory is unchanged.
- **Vendored invite decoder** is GBAdhoc's 32-bit one; `test_invite` checks it against the first
  decoder on 4 M inputs.

**Hosting, made simpler (Windows).**

- **One plain status.** When the room is reachable, the banner says *Ready: friends can join with
  code ABCD* (or the invite code, if the directory is down).
- **Copy message.** A big button copies a sentence to paste in a chat: the code, where to type it
  on the PSP, the backup invite code, and "the same GBAdhoc build, with gba_bios.bin". It never
  includes the public address.
- **When the router blocks hosting, the tab names the fix:** turn on UPnP (or Port forwarding in
  a provider's phone app), or forward the ports to this PC's address, then Stop and Host again.
  Otherwise, let the friend host, because joining needs nothing from a router.
- **Trouble connecting?** An *Open the FAQ* button opens the README's FAQ and troubleshooting,
  which is the only place the answers are kept (phone hotspots, desyncs, routers, Via host,
  same house, a PSP host, port in use).
- **Host when GBAdhoc XMB starts** (Settings on the Online tab, off by default), remembered with
  the other online settings.
- Tests: the Online tab's new states (`online_ui.js`, 125 checks). `test_online directory` runs
  the loopback directory alone, for the README screenshots.

**Mono, the new default theme (both apps).** A true mono black: a near-black
ground with layered dark greys, off-white and mid-grey text, and one soft silver accent. There
is no orange or yellow: warnings are a muted sand and info is a cool grey-blue. Gradients stop
short of pure black. The XMB badge is an outline, 2 px on the PSP (1 px lines alias on the LCD).
In the light window the accent turns black. Text meets WCAG AA (fg-4 on cards 5.0:1). New
installs start in Mono, and a saved theme is kept. Graphite, Slate, Teal and Classic stay
selectable. `tools/test_themes.py` covers five themes.

**README:** shown in Mono, with a neutral outlined "XMB" mark and neutral badges. Every image
is recaptured: the PSP app in PPSSPP, the Windows app with its own capture, and the hero with
the real PSP model. A short *Play online* section has the host and join steps; all troubleshooting is in the FAQ at the end.

**Windows app fixes.**

- **A busy port is handled.** When Host finds UDP 27420-27421 taken on this PC, the app sends a
  GBR1 PROBE there. If a GBAdhoc relay answers (the standalone `gbadhoc-relay`, say), the tab
  offers *Use it*: that relay's LAN invite, and its internet invite when the router forwards the
  port. It also offers *Host on the next free port*, and the invite code then carries the port.
  Another program on the port: the app hosts on the next free pair by itself. It never binds over
  the program holding the port, or stops it.
- **Any window size.** A maximised window fills: the UI zooms up to 1.3x on big windows (less
  under Windows' 125/150 % scaling), the library grid takes more columns, Settings, Art sources
  and Online centre a 1040 px column, and the empty states centre in the content area.
- **"Connect your PSP"** shows a render of the real PSP with GBAdhoc XMB on its screen (the README
  hero's model, "Sony PSP" by Ilya Ostrovsky, CC BY 4.0, credited in Settings › About) instead
  of the drawn one.
- Test flags for screenshots: `--size WxH`, `--max`, `--scale 1.25`.

**PSP fixes, found on a real PSP Go.**

- **PSP: Wi-Fi connects with any saved connection.** The app tried only connection slot 1; it now tries every saved XMB connection (the one that worked last first), as GBAdhoc does, and opens the network dialog only when none connects. Every network failure shows its step and firmware code (Settings > Network, toasts, log).
- **PSP: clean rounded shapes on hardware.** Pills, rings, outlines and the boot "XMB" plate no longer show seams or doubled edges: the shape tiles are no longer mirrored with flipped UVs and are sampled with filtering.
- **PSP: the logo's rainbow underline sits on whole pixel rows** instead of stepping between colours.

**Host online room (Windows, experimental).** The Windows app becomes a 2-in-1: besides making
XMB entries, its new **Online** tab can host GBAdhoc's online play (4.6.0-beta.4 and later) on
this PC, so the PSPs connect here instead of the shared relay.

- **The same relay as the server.** GBAdhoc's GBR1 relay core is vendored in `shared/relay/`
  (from GBAdhoc `cb6eb47f`, GPL-2.0-or-later) and runs on a background thread of the app. It
  keeps the server's hardening: the cookie challenge, no amplification, per-address and
  per-player rate limits, expiring rooms, fixed-size tables. One read-only addition lists the
  rooms for the tab.
- **UPnP-IGD.** Hosting asks the router to forward UDP 27420-27421 (lease 1 h, renewed every
  30 min; without a lease when the router only allows that) and removes the mappings on Stop.
  An answer that points outside your network is never followed.
- **Says when it cannot work.** No UPnP router, a refused mapping, a port already forwarded to
  another device, carrier-grade NAT or a second router in front: each gets its own message, and
  the shared relay (`relay.rayquaza.ca`) is suggested. PSPs on your network can still join.
- **The tab:** Host / Stop; the listening ports, the router, where the room is reachable from,
  and the public address (hidden until *Show*); every room's code and its players with the ping
  to this PC, the loss and packets per second; a network check; a log. And the note: *no game
  files pass through this PC*.
- **Never touches the firewall.** The tab explains what to allow if Windows asks. While hosting,
  the PC is kept from sleeping.
- **Tests** (`desktop/tests/online/test_online.sh`, loopback only): the relay core's NAT model and
  fuzz test (ASan/UBSan, and again built with mingw), the UPnP client against a simulated router
  in 11 modes, start/stop x50 with no leaked allocation, handle, thread or socket, two simulated
  consoles through create, join, the relay and the direct path, and the real app's Online tab.
- The PSP app is unchanged apart from its version number.

## 0.1.0-beta.2

**Themes.** Both apps now come in four colour themes, chosen in Settings › Theme:

- **Graphite**, the new default: neutral near-black greys, a white focus ring and the logo's
  amber as the one accent. Warnings move to orange so they never read as the accent.
- **Slate**: cool slate greys with a steel-blue accent.
- **Teal**: the slate ground with the logo's own teal as the accent; information moves to
  steel blue.
- **Classic**: the indigo and violet of 0.1.0-beta.1, unchanged.

On the PSP, press ◀ or ▶ on the Theme row; on Windows, click a theme. The change applies at
once and is kept: `theme = graphite` in the PSP app's `xmbapp.ini`, `"palette"` in the Windows
app's `prefs.json`. Dark and light in the Windows app work with every theme.

- **Title cards follow the theme.** A Game Boy Advance game with no art gets a title card in
  the theme's colour family. Entries already written keep their icon; only entries made or
  updated after a change use the new theme.
- **The app's own icon** in the XMB is drawn in Graphite.
- **PSP Settings scroll**, so the last rows are no longer cut off by the button bar.
- **Contrast.** Graphite, Slate and Teal meet WCAG AA for every piece of text on the PSP
  (`psp/tools/check_shots.py`). Classic keeps beta 1's colours exactly, including its dimmer
  small text.
- Windows: the confidence chips on art keep readable colours in light mode; the selected card
  has a visible focus ring in light mode.
- **Fixed:** the PSP app no longer says "The network dialog could not open" when the dialog
  opened fine (a missing block in `psp/main.c`).

## 0.1.0-beta.1

The first test build: the PSP app and the Windows app, making XMB entries that open straight
into GBAdhoc 4.6.0-beta.4 or later.
