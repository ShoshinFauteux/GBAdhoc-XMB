<p align="center">
  <picture>
    <source srcset="docs/img/logo-xmb-dark.png" media="(prefers-color-scheme: dark)">
    <source srcset="docs/img/logo-xmb-light.png" media="(prefers-color-scheme: light)">
    <img src="docs/img/logo-xmb-light.png" alt="GBAdhoc XMB" width="400">
  </picture>
</p>

<h3 align="center">Every GBA, Game Boy and Game Boy Color game its own icon in your PSP's XMB,<br>opening straight into GBAdhoc.</h3>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-GPL--2.0--or--later-6f6a80?labelColor=3a3555" alt="Licence: GPL-2.0-or-later"></a>
  <a href="https://github.com/ShoshinFauteux/GBAdhoc-XMB/releases/latest"><img src="https://img.shields.io/badge/release-1.0.4-0b7d77?labelColor=3a3555" alt="Release: 1.0.4"></a>
  <img src="https://img.shields.io/badge/PSP-1000%20%C2%B7%202000%20%C2%B7%203000%20%C2%B7%20Go-6f6a80?labelColor=3a3555" alt="PSP-1000, 2000, 3000 and Go">
  <img src="https://img.shields.io/badge/Windows-10%20%C2%B7%2011-6f6a80?labelColor=3a3555" alt="Windows 10 and 11">
</p>

<p align="center">
  <a href="https://github.com/ShoshinFauteux/GBAdhoc-XMB/releases/latest"><b>⬇&nbsp; Download</b></a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="#how-it-works">How it works</a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="#install">Install</a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="#play-online-host-from-your-pc"><b>Play online</b></a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="#faq-and-troubleshooting">FAQ</a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="#i-use-categories-lite">Categories Lite</a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="#known-issues">Known issues</a>
  &nbsp;&nbsp;·&nbsp;&nbsp; <a href="https://github.com/ShoshinFauteux/GBAdhoc">GBAdhoc</a>
</p>

<p align="center">
  <picture><source srcset="docs/img/hero-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/hero-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/hero.avif" type="image/avif"><img src="docs/img/hero.webp" alt="Animation: GBAdhoc XMB over the GBAdhoc woodblock print, a pale moon above clouds and mountain ridges: the wordmark with its XMB badge, the line Every game its own place in the XMB, the Windows app's library of box art with Golden Sun's entry open, and a PSP in front of it showing the PSP app's library. The Windows app recedes and the PSP turns to the camera; its screen plays the PSP app at work: the library, getting art from the internet, icon layouts, making four entries, an entry starting GBAdhoc with Golden Sun, and Settings switching from Woodblock to Woodblock Night and back" width="880"></picture>
  <br>
  <sub><b>The Windows app and the PSP app</b>, in Woodblock. The PSP is a 3D render of the <a href="https://sketchfab.com/3d-models/sony-psp-dca89d10ec304d0cab76837750df7761">Sony PSP model</a> by <a href="https://sketchfab.com/strov">Ilya Ostrovsky</a>, <a href="http://creativecommons.org/licenses/by/4.0/">CC BY 4.0</a>.</sub>
</p>

**GBAdhoc XMB is a companion to [GBAdhoc](https://github.com/ShoshinFauteux/GBAdhoc),** the
GBA, Game Boy and Game Boy Color emulator for the PSP. It gives each of your games its own
entry in the XMB's Game column, with its own title, icon and background. Pick the game in the
XMB and it opens straight into GBAdhoc, with the same saves and save states as the game list.

It comes as two apps with one design. **The PSP app** does everything on the console: it
finds your ROMs, recognises them, fetches their art over Wi-Fi and makes the entries.
**The Windows app** does the same over USB, for a whole library at once.
Both wear **Woodblock**, shown here: the GBAdhoc print's warm paper and indigo ink by day,
and its moonlit night after dark.

**New: play online from your PC.** The Windows app can host GBAdhoc's online link play: press
*Host*, send your friend a four-letter code, and your PSPs link over the internet, directly
whenever the networks allow. See [Play online](#play-online-host-from-your-pc).

An entry is a small launcher of about 130 KB and a `launch.ini` that names the ROM. **Your
ROMs are never copied.**

> **Use it with GBAdhoc 5.0.0**, the current release, from the [GBAdhoc releases page](https://github.com/ShoshinFauteux/GBAdhoc/releases).
> Entries start with GBAdhoc 4.6.0-beta.4 or later, which added the launch mode they use; online
> play needs 5.0.0 on both PSPs. What is still rough is listed under [Known issues](#known-issues).

<br>

## What it does

<table>
<tr>
<td width="50%" valign="top">
<picture><source srcset="docs/img/psp-library-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-library-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-library.avif" type="image/avif"><img src="docs/img/psp-library.webp" alt="Animation: the PSP app starts and scans the Memory Stick, then the library: a filmstrip of box art, the selection moving from Advance Wars 2 to Golden Sun with a preview of each game's place in the XMB, and the L and R filters" width="100%"></picture>
<b>Your library, on the PSP</b><br>
<sub>Every ROM in GBAdhoc's <code>roms</code> folder, recognised by its No-Intro name, with a preview of its place in the XMB. L and R filter by what is in the XMB, what is not, and what needs attention.</sub>
</td>
<td width="50%" valign="top">
<picture><source srcset="docs/img/psp-game-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-game-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-game.avif" type="image/avif"><img src="docs/img/psp-game.webp" alt="Animation: Kirby and the Amazing Mirror opened with no box art yet; Get art from the internet finds its box art on libretro-thumbnails and the hero art, and the box art goes into the XMB preview" width="100%"></picture>
<b>One game, your way</b><br>
<sub><i>Get art from the internet</i>: box art from libretro-thumbnails and hero art from GBAdhoc-heroart, over the PSP's own Wi-Fi. Or change the title, pick the art yourself, or use a picture from the PSP.</sub>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<picture><source srcset="docs/img/psp-layouts-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-layouts-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-layouts.avif" type="image/avif"><img src="docs/img/psp-layouts.webp" alt="Animation: Golden Sun's ICON row cycling through the icon layouts, Smart fill, Stretch, Fitted and Blur frame, and back to the default Box and title, in the XMB preview" width="100%"></picture>
<b>Your icon, your layout</b><br>
<sub>The icon is composed from the box art and the hero art: <i>Box + title</i> by default, or Smart fill, Stretch, Fitted and Blur frame. The preview shows each one in the XMB.</sub>
</td>
<td width="50%" valign="top">
<picture><source srcset="docs/img/psp-make-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-make-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-make.avif" type="image/avif"><img src="docs/img/psp-make.webp" alt="Animation: four games marked in the library, Library actions, the Make 4 entries dialog with each icon, and the queue writing them one by one, then the new icons in the XMB" width="100%"></picture>
<b>Several at once, or all of them</b><br>
<sub>Mark the games you want, or choose <i>Make all entries</i>. The app shows every icon before it writes, and how much space they take.</sub>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<picture><source srcset="docs/img/psp-xmb-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-xmb-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/psp-xmb.avif" type="image/avif"><img src="docs/img/psp-xmb.webp" alt="Animation: Make entry for Golden Sun, the new icon over its hero art in the XMB's Game column, then the entry starting GBAdhoc, which loads Golden Sun and boots it" width="100%"></picture>
<b>In the XMB, and straight into the game</b><br>
<sub>Quit to the XMB and the new icon is there, over its hero art. Pick it and GBAdhoc opens with the game.</sub>
</td>
<td width="50%" valign="top">
<picture><source srcset="docs/img/psp-themes.avif" type="image/avif"><img src="docs/img/psp-themes.webp" alt="Animation: Settings, Theme: the app's colours changing from Woodblock to Woodblock Night and back to Woodblock" width="100%"></picture>
<b>By day and by night</b><br>
<sub>Woodblock on its warm paper, or its night, in Settings. The Windows app has the same two, as Light and Dark.</sub>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<picture><source srcset="docs/img/desktop-entry-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/desktop-entry-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/desktop-entry.avif" type="image/avif"><img src="docs/img/desktop-entry.webp" alt="Animation: the Windows app's library of box art cards; Pokemon Emerald opened, its XMB preview with and without the hero background, Make entry, and Pokemon Emerald is in the XMB" width="100%"></picture>
<b>The Windows app</b><br>
<sub>The same design over USB. It finds the PSP by itself, shows every game as a card, and previews each entry in the XMB before it writes.</sub>
</td>
<td width="50%" valign="top">
<picture><source srcset="docs/img/desktop-queue-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/desktop-queue-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/desktop-queue.avif" type="image/avif"><img src="docs/img/desktop-queue.webp" alt="Animation: four games chosen in the Windows app and Make 4 entries; the PSP drops off USB at the third one, the queue stops with nothing half-written, the PSP comes back, Resume, and all four are made" width="100%"></picture>
<b>Safe to unplug</b><br>
<sub>Each entry is written to a staging folder, checked, and only then moved into place. Pull the cable mid-queue and nothing is left half-written; plug it back in and the queue resumes.</sub>
</td>
</tr>
</table>


## Play online: host from your PC

> **Experimental**, like GBAdhoc's online play itself. Both PSPs need GBAdhoc 5.0.0.

**Link play with a friend anywhere.** Press **Host** in the Windows app's Online tab, send your
friend the four-letter code, and your PSPs link over the internet as if a cable ran between
them. The PSPs connect directly to each other whenever their networks allow it. When they can't,
your PC passes the traffic along. `relay.rayquaza.ca` is only a directory that turns the code
into your PC's address; game traffic never goes through it.

<p align="center">
  <picture><source srcset="docs/img/desktop-online-night.avif" type="image/avif" media="(prefers-color-scheme: dark)"><source srcset="docs/img/desktop-online-night.webp" media="(prefers-color-scheme: dark)"><source srcset="docs/img/desktop-online.avif" type="image/avif"><img src="docs/img/desktop-online.webp" alt="Animation: the Windows app's Online tab; Host online room; the router opens the ports and the app says Ready, friends can join with code, with the message to send, the room code as four tiles and the Internet and LAN invites; then two PSPs join the room, both Direct" width="880"></picture>
  <br>
  <sub><b>Hosting:</b> one click, a code to share, and both PSPs connect directly.</sub>
</p>

**On the PC (the host):**

1. Open GBAdhoc XMB and click **Online**, then **Host online room**. If Windows asks whether the
   app may use the network, allow it.
2. The app opens the ports on your router with UPnP and checks your connection. When it says
   **Ready: friends can join with code ABCD**, click **Copy message** and send it to your friend.
3. Keep the app open while you play. *Stop hosting* closes the room.

**On each PSP (you and your friend):** in GBAdhoc, turn on Settings › Online play. Then go to
Wireless › Online › **Join with code**, type the code and join. The first PSP in hosts the link
session, and the second follows it.

Something not working? See the [FAQ and troubleshooting](#faq-and-troubleshooting) at the end.

### Play online over USB

> **New:** the PSP side, **USB (via PC)**, is in **GBAdhoc 5.0.2 beta 1** and later; everything
> else in this app works with GBAdhoc 5.0.0. Needs Windows 8, 10 or 11 (Windows 7 and older are
> not supported for USB). Tested on a PSP Go so far.

A PSP plugged into this PC can play online **through the PC's network instead of its own Wi-Fi**:
on the PSP, GBAdhoc › Wireless › Online › Network › **USB (via PC)**. The Windows app has GBAdhoc
Link built in: its Online tab shows **Waiting for your PSP**, **PSP connected via USB**, then
**In a session**, with the cable's round trip, the traffic each way and the datagram counts. The
first time, Windows needs a driver for the PSP in this mode: the installer sets it up (ticked by
default, PSP plugged in or not), or **Install driver…** in the app puts Microsoft's WinUSB on that
one device, as Zadig does, after one Windows prompt (and Uninstall takes it off again). Close the window and the app keeps the PSP online from the notification area; quit it
there. Everything else works as on Wi-Fi: the shared relay, a friend's room, or a room this PC
hosts (join it with the LAN invite). Details: [docs/USB-LINK.md](docs/USB-LINK.md).

## Features

### PSP app

- **Runs on the console.** A standalone app in the Game column. It finds GBAdhoc on the Memory
  Stick or on a PSP Go's internal storage, in `PSP/GAME` or in a
  [Categories Lite](#i-use-categories-lite) category folder, and scans its `roms` folder, the
  per-system folders `roms/GBA`, `roms/GB` and `roms/GBC` included, plus up to 16 folders you add.
- **Recognises your games by name** against about 9,300 names built into the app (No-Intro titles and GBAdhoc-heroart's), so
  recognition works offline. ROM hacks with their own hero art are recognised too.
- **Fetches art over Wi-Fi:** box art from libretro-thumbnails, in the region you prefer, and
  hero art from GBAdhoc-heroart, over TLS. Art is downloaded once and goes straight into
  GBAdhoc's own `boxart` and `hero` folders, so GBAdhoc shows it too, with or without entries.
  Art GBAdhoc already has is used first, and never replaced.
- **Makes, updates and removes entries**, one at a time, for the games you mark, or all at once.
  An entry whose ROM has moved is found and can be fixed with one button.
- **Composes the icon** from the hero and the box art, uses the box art alone, or draws a title
  card for a game with no art yet. Your own pictures work too, from the PSP's `PICTURE`
  folders: pick one as a game's hero or box art, and GBAdhoc shows it as that game's art as well.
- **Previews the XMB** for each game before it writes anything.
- **Uses the PSP's own network settings** and works offline: without Wi-Fi you can still make
  entries with the art already on the stick.
- **Makes a new Wi-Fi connection** without leaving the app: Settings › Network lists the saved
  connections and offers *New connection*. Pick the network from a scan, type its password,
  and the app saves the connection as the XMB's Network Settings would, then tests it.
- **Woodblock, by day and by night.** Woodblock (the GBAdhoc print: warm paper, indigo ink,
  the moon and the mountain ridges, with a serif for names; the default) and Woodblock Night
  (the same on a dark ground, the moon as the one light). Change it in Settings ›
  Theme with ◀ and ▶; it applies at once and is kept. A PSP that had one of the earlier
  colour themes starts in Woodblock, as new installs do.
- **Moves like one piece.** Screens cross-fade with a short slide in the direction you went;
  the highlight glides from row to row and lists scroll smoothly, faster the longer a button is
  held, easing to a stop and giving a little at either end; art fades in as it loads.

### Windows app

- **An installer, or one portable exe.** The installer puts the app in Program Files with a
  Start menu shortcut and can set up the USB driver; the zip is the same exe with nothing to
  install. The UI is inside the exe, shown by the WebView2 runtime that Windows 10 and 11 include. It wears Woodblock, as the PSP app does: Light and Dark at the
  foot of the side bar are its paper and its night. It moves without hard cuts: sections,
  a game's panel and dialogs fade and slide in, and the library scrolls at 60 frames a second
  with hundreds of games.
- **Finds the PSP by itself**, whatever drive letter Windows gives it, on a PSP-1000, 2000, 3000
  or Go. A Go's Memory Stick and internal storage are both shown. GBAdhoc and the entries are
  found in `PSP/GAME` or in a [Categories Lite](#i-use-categories-lite) category folder.
- **Recognises ROMs properly** against the No-Intro lists from libretro-database: by checksum,
  by file name or by the game code in the ROM's header. A ROM with a game's code but not its
  dump is recognised as a hack of that game.
- **Box art from libretro-thumbnails** in every region it exists in, **hero art from
  GBAdhoc-heroart**, or your own pictures, from the PSP's PICTURE folder or from the PC.
- **Make, update and remove,** one game or a whole queue, with a preview of the XMB for each.
- **Safe staged writes.** An entry is written to `<GBAdhoc>/xmb/stage/` (on a PSP Go's other
  storage, `PSP/xmb/` there), flushed, read back and only then moved into `PSP/GAME` in one
  rename. After an unplug, the next scan finishes or undoes what was interrupted, and the queue
  resumes at the game it stopped on.
- **Hosts GBAdhoc online play** (experimental): the Online tab runs GBAdhoc's relay on this
  PC, opens its ports with UPnP while you host, and shows the rooms, the players and their
  ping. See [Play online](#play-online-host-from-your-pc).
- **A PSP online over USB** (experimental): GBAdhoc Link built in, for GBAdhoc's USB (via PC)
  mode (GBAdhoc 5.0.2 beta 1 or later), with a live readout, the WinUSB driver in one click, and the notification area while
  it runs. See [Play online over USB](#play-online-over-usb).
- **Light on the network.** Lists and art are cached in `%LOCALAPPDATA%\GBAdhoc XMB`, GitHub is
  asked a few times a week, and when GitHub rate-limits, thumbnails.libretro.com is used
  instead.

## How it works

An entry is a folder in `PSP/GAME`, or in a category folder one level down
(`PSP/GAME/CAT_Emulators/XMB_Pokemon_Emerald`), that looks like any other game to the XMB:

```
PSP/GAME/XMB_Pokemon_Emerald/
├── EBOOT.PBP     about 130 KB: the launcher, with this game's title, ICON0 and PIC1
└── launch.ini    which ROM to start, and where GBAdhoc is
```

```ini
rom = Pokemon - Emerald Version (USA, Europe).gba
gbadhoc = PSP/GAME/GBAdhoc
```

- **Every entry has the same launcher code.** Only its title, its icon (ICON0, 144x80), its
  background (PIC1, 480x272) and its `launch.ini` differ.
- **The launcher starts your installed GBAdhoc** in its launch mode, with the ROM from
  `launch.ini`. Updating GBAdhoc updates every entry.
- **The look is only the app's.** What of an entry it reaches is the icon the app draws
  for a game with no art (the title card) and the default *Box + title* icon (the box art
  beside the game's name): a card with the title in a serif and a rule in the system's colour
  along the foot. Both apps draw it in the look you are in: paper by day, a dark card with
  cream text by night (on the PSP, Settings › Icon titles sets the title in Inter instead). On the PSP, a
  game with no hero art gets the woodblock night plate as its background unless you turn that
  off (Settings › Woodblock background). An entry keeps the icon and background it was written
  with until you update it. Box art, hero art, your own pictures and the launcher are the same
  in both looks.
- **No ROM is copied.** The ROM stays in GBAdhoc's `roms` folder, so an entry is never a copy
  of a game. Saves, save states, settings and cheats are the game list's own: a game is the
  same game from its entry or from the list.
- *Exit* in the game goes back to the XMB, and *Quit to game list* opens GBAdhoc's list. If the
  ROM or GBAdhoc is missing, the launcher says so on screen, with the path it looked for.
- An entry on a PSP Go's internal storage can start a GBAdhoc on the Memory Stick, and the
  other way round.
- If GBAdhoc moved after the entry was made, into a category folder, out of one or to another,
  the launcher looks for GBAdhoc's folder name in `PSP/GAME` and in each folder there, on the
  entry's own storage first. The apps show such an entry as *GBAdhoc moved*, and *Update entry*
  writes the new place into it.

Both apps write entries with the same code (`shared/xw_core.c`), so an entry is the same
whichever app made it. The full contract is in [docs/XMB-LAUNCH.md](docs/XMB-LAUNCH.md).

## Install

First, install **GBAdhoc 5.0.0** (4.6.0-beta.4 or later works for entries) in `PSP/GAME/GBAdhoc`, or in a category
folder such as `PSP/GAME/CAT_Emulators/GBAdhoc` if you use Categories Lite, with your ROMs in its
`roms` folder. Then use either app, or both.

### PSP app

1. Download `GBAdhoc-XMB-1.0.4-psp.zip` from the
   [latest release](https://github.com/ShoshinFauteux/GBAdhoc-XMB/releases/latest) and unzip it to the
   **root** of your Memory Stick or your PSP Go's internal storage. It lands in
   `PSP/GAME/GBAdhocXMB`; you can move that folder into a category folder.
2. Start **GBAdhoc XMB** from the Game column. It finds GBAdhoc and scans your ROMs.
3. Open a game with ✕, choose *Get art from the internet* if you are online, then *Make entry*.
   Or press △ for the library actions and choose *Make all entries*.
4. Quit with HOME. Your games are in the Game column.

### Windows app

The [latest release](https://github.com/ShoshinFauteux/GBAdhoc-XMB/releases/latest) has the
Windows app two ways. Both are the same app; pick one.

- **`GBAdhoc-XMB-Setup-1.0.4.exe`, the installer (recommended).** One Windows prompt, then:
  - GBAdhoc XMB in `Program Files\GBAdhoc XMB`, with a Start menu shortcut and, if you tick
    it, a desktop shortcut. It is listed in Settings › Apps, where you remove it.
  - **The USB driver for [playing online over USB](#play-online-over-usb)** (ticked by default,
    Windows 8 or later): Windows' own WinUSB for the PSP in *USB (via PC)* mode only, set up
    whether or not the PSP is plugged in, so it just works the first time you plug it in. If
    the driver is already there, it is left as it is.
  - Running it again, or a newer installer, updates the app in place and keeps your choices.
    A running GBAdhoc XMB is closed first, after asking.
  - Uninstalling removes the app and its shortcuts, and asks whether to remove the USB driver
    it installed (and its certificate) and your settings and downloads in
    `%LOCALAPPDATA%\GBAdhoc XMB`. Your PSP's entries, ROMs and saves are never touched.
- **`GBAdhoc-XMB-1.0.4-windows.zip`, portable.** One exe, nothing installed: unzip it anywhere and
  run `GBAdhoc-XMB.exe`. For USB play, the Online tab's **Install driver…** sets up the driver
  when you need it. To remove it, delete the folder (and `%LOCALAPPDATA%\GBAdhoc XMB` if you
  want your settings gone).

Then:

1. Connect the PSP in USB mode (on a Go, Settings › USB Connection) and start GBAdhoc XMB. It
   finds the PSP and scans it.
2. Click a game for its entry, or use *Make all entries*. When the app says *Done*, leave USB
   mode. The entries are in the Game column.

Neither the installer nor the exe is signed yet, so Windows SmartScreen may say *Windows
protected your PC*. Click **More info**, then **Run anyway**.

To undo everything, use *Remove entry* in either app, or delete the entry folders in `PSP/GAME`
and its category folders (each one holds a `launch.ini`; the Windows app names them
`XMB_<title>`).
ROMs, saves and GBAdhoc are never touched.

## Requirements

- **GBAdhoc 5.0.0.** Entries also start 4.6.0-beta.4 and later, which added the launch mode they
  use; earlier versions do not have it. Online play needs 5.0.0 on both PSPs.
- **A PSP running custom firmware.** Developed and tested on ARK-4. PSP-1000, 2000, 3000 and Go.
- **For art over Wi-Fi on the PSP:** a 2.4 GHz network. For WPA2 networks, ARK-4 with its WPA2
  plugin. Without Wi-Fi the PSP app still makes entries, with the art already on the stick or
  a title card.
- **For the Windows app:** Windows 10 or 11 with the WebView2 runtime, which both include. The
  app explains what to do if it is missing.

## Known issues

- **The Windows installer and exe are unsigned**, so SmartScreen warns about them the first
  time: click **More info**, then **Run anyway**.
- **Wi-Fi on the PSP needs a 2.4 GHz network.**
- **Making a new Wi-Fi connection from inside the PSP app** is new and has been tested only in
  PPSSPP so far. Connections saved in the XMB's Network Settings work as before. Reports from a
  real PSP are welcome, with your PSP model and firmware.
- **Room codes rely on the directory at `relay.rayquaza.ca`.** If it is down, the invite codes
  still work, with no server at all.
- **Online hosting is experimental**, like GBAdhoc's online play. Reports are welcome, with the
  Online tab's log; see the [FAQ](#faq-and-troubleshooting) for common problems.
- **Online over USB has been tested on one PSP Go and one PC so far.** A fresh driver install, from
  the app or from the installer, has not yet run on a real PC (that PC already had the driver; it
  is tested as a dry run, and the installer in a test environment without a real driver store). The driver's catalog is signed with a certificate the app makes on your
  PC (as Zadig does), not by Microsoft.
- **A ROM hack's match confidence is fixed** rather than measured, so a hack's score does not
  yet say how close it is to its base game.

Found something else? Open an [issue](https://github.com/ShoshinFauteux/GBAdhoc-XMB/issues)
with your PSP model, and for the PSP app, `PSP/GAME/GBAdhocXMB/log/xmbapp.log` (in its category
folder if you moved it there); for the Windows
app, `%LOCALAPPDATA%\GBAdhoc XMB\log.txt`.

## Building from source

Docker supplies both toolchains: `pspdev/pspdev` for the PSP, and a small Debian image with
mingw-w64 for Windows (`desktop/Dockerfile`, built on first use). libusb and libwdi (the
PSP's USB driver install) are built from `desktop/third_party/`.

```bash
./build.sh            # the launcher, the PSP app and the Windows app
./build.sh psp        # launcher/EBOOT.PBP and psp/EBOOT.PBP
./build.sh desktop    # launcher/EBOOT.PBP and desktop/dist/GBAdhoc-XMB.exe
installer/build.sh    # after ./build.sh desktop: GBAdhoc-XMB-Setup-<version>.exe (Inno Setup 6,
                      # Windows only; installer/GBAdhoc-XMB.iss)
```

It runs from Git Bash on Windows or from Linux and WSL. Each part also builds on its own; the
command is at the top of `launcher/Makefile`, `psp/Makefile` and `desktop/build.sh`.

Tests:

```bash
tools/test_core.sh        # Linux/WSL: entries checked byte by byte, PARAM.SFO against the SDK's mksfoex
desktop/test_app.sh       # Windows: the real app on fake PSPs, offline, cable pulls included
desktop/tests/online/test_online.sh  # Windows: online hosting, loopback only (relay core NAT model and
                                     # fuzz, UPnP vs a fake router, start/stop x50, two simulated consoles,
                                     # and the real app's Online tab)
desktop/tests/labcard/test_labcard.sh  # Windows: a Lab console's card is never touched, a ROM in two
                                     # folders is one game, a queue never moves to another PSP
desktop/tests/usblink/test_usblink.sh  # Windows: the PSP over USB, loopback only (the real app with a
                                     # simulated PSP on a loopback "cable", a session through its own
                                     # relay, the tray; the driver install as dry runs). Needs
                                     # desktop/build.sh fakeusb
installer/tests/test_installer.sh    # Windows: the installer under Wine in a throwaway container
                                     # (install, upgrade, closing a running app, uninstall). Needs
                                     # installer/build.sh
psp/tools/run_ppsspp.sh   # Linux/WSL: the PSP app in PPSSPP, driven by a key script
psp/tools/test_categories.sh    # Linux/WSL: the PSP app in PPSSPP with Categories Lite folders
psp/tools/test_dupes.sh   # Linux/WSL: the PSP app in PPSSPP: one game, one entry (a ROM in two
                                     # folders, a stale entry, two entries for one ROM)
launcher/tests/test_launch.sh   # Linux/WSL: the launcher in PPSSPP: where it finds GBAdhoc
launcher/tests/test_real_gbadhoc.sh <GBAdhoc zip>   # Linux/WSL: a real GBAdhoc started from a category
python tools/test_themes.py                  # the Woodblock tokens, in both apps
python psp/tools/check_shots.py <shots dir>  # contrast, size and overlap of the text in those shots
```

The test folders hold placeholder ROMs only: correct headers and names, no game.

| Folder | What is in it |
|---|---|
| `launcher/` | The per-game launcher every entry carries |
| `psp/` | The PSP app. `psp/gen/` holds generated headers (fonts, art, the name list, the launcher), committed; `psp/tools/` regenerates them |
| `desktop/` | The Windows app: the C host, the WebView2 bridge and the UI in `desktop/ui/`; `desktop/third_party/` holds GBAdhoc Link, libusb and libwdi ([PSP over USB](docs/USB-LINK.md)) |
| `shared/` | The entry writer and the No-Intro matcher both apps build; `shared/relay/`, GBAdhoc's online relay core ([provenance and licence](shared/relay/README.md)) |
| `tools/` | The command-line maker, the entry checker and the core test |
| `docs/` | [The entry contract](docs/XMB-LAUNCH.md) and [the shared core](docs/SHARED-CORE.md) |

## Credits

- **[GBAdhoc](https://github.com/ShoshinFauteux/GBAdhoc)**, the emulator these entries start.
  Its launch mode is what makes an entry possible.
- **[libretro-thumbnails](https://github.com/libretro-thumbnails)**, where the box art comes
  from, and **[libretro-database](https://github.com/libretro/libretro-database)**, for the
  No-Intro lists the Windows app recognises ROMs with.
- **[GBAdhoc-heroart](https://github.com/ShoshinFauteux/GBAdhoc-heroart)**, the hero art.
- **No-Intro**, whose naming every lookup is built on.
- **Mbed TLS**, for https:// on the PSP; **stb_image** by Sean Barrett, for decoding and encoding
  art; **Inter** by Rasmus Andersson, **JetBrains Mono** and **Shippori Mincho** by FONTDASU,
  the typefaces (all SIL OFL 1.1); **libusb**, and **libwdi** by Pete Batard (the library behind
  Zadig), for the PSP over USB and its driver; **PSPSDK / pspdev**
  and **psp-cfw-sdk**, the PSP toolchain.
- **ShoshinFauteux**, project lead.

Full third-party notices: [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

GPL-2.0-or-later, the same as GBAdhoc. See [LICENSE](LICENSE) and [NOTICE](NOTICE). The Windows
exe links libusb (LGPL-2.1) and libwdi (LGPL-3.0) statically, so as a whole it is distributed
under the GPL, version 3 or later; see [THIRD_PARTY.md](THIRD_PARTY.md).

GBAdhoc XMB contains no games, BIOS files or game artwork. PSP and XMB are trademarks of Sony
Interactive Entertainment, and Game Boy is a trademark of Nintendo; this project is not
affiliated with either.

## FAQ and troubleshooting

Categories first, then common questions about online play from the Windows app.

#### I use Categories Lite

Both apps and every entry work with it. They look for GBAdhoc, the PSP app and the entries in
`PSP/GAME` and one folder down, in the category folders: named `CAT_Emulators` (the plugin's
prefix option on) or any folder that is not a game (prefix off), sorted ones (`CAT_01Emulators`,
`01Emulators`) included. The plugin's settings are not read.
- **New entries go beside GBAdhoc:** in its category folder when it is in one, else in
  `PSP/GAME`. By default Categories Lite hides games left directly in `PSP/GAME` (*Show
  uncategorized: No*), so keep GBAdhoc in a category.
- **Entries you move** to another category folder are found there, and updated and removed
  where they are.
- **Moving GBAdhoc** into a category, out of one or to another keeps every entry working. The
  apps then show *GBAdhoc moved*; *Update entry* writes the new place. Entries made by
  0.2.0-beta.1 cannot look for GBAdhoc, so update them after moving it.
- **Folder mode needs short names.** In the plugin's *Folders* mode, the category folder's name
  and the entry folder's name together must fit in 30 characters (a non-ASCII letter counts as
  two), or the entry does not show. Entry folders made in a category are cut to fit (two games
  whose names start alike get `_2`, `_3` ... so neither replaces the other); keep to it when you
  rename or move one by hand. A category folder name longer than 22 characters leaves
  no room: use a shorter one.
- **One level only,** as in the plugin: a folder inside a category folder is not looked in.
- **GBAdhoc's own folder path** (from `ms0:/` to the end of its name) must stay within 127
  characters for GBAdhoc itself; the apps say so if it is longer.
- On a PSP Go, the plugin's readme says a change of category may need the XMB restarted.

#### My friend's PSP says "server did not answer"

The PSP could not reach your PC. Check these in order:
- The Online tab says **Ready**.
- Windows Firewall allows GBAdhoc XMB (Windows Security › Firewall & network protection › Allow an
  app through firewall).
- The code is typed exactly.

If it still fails, send the **Internet invite** instead: it needs no server. A PSP in your own
house uses the **LAN invite** (see below).

#### I'm using my phone's hotspot and it won't connect

Turn the phone's **Wi-Fi off**. When a phone is also connected to Wi-Fi, many phones (Samsung and
others) share that Wi-Fi instead of mobile data.

#### The games fell out of step (desynced)

Both players need **GBAdhoc 5.0.0** and **the same BIOS setup**, and the simplest setup is none:
a fresh 5.0.0 install with no `gba_bios.bin` on either PSP (GBAdhoc bundles its own BIOS). A
`gba_bios.bin` left on one PSP only is the most common reason a link is refused or falls out of
step: delete it from `PSP/GAME/GBAdhoc/`, or make sure both players have the same file. That
includes a player in PPSSPP.

#### Hosting says my router blocks it

<p align="center">
  <picture><source srcset="docs/img/desktop-online-blocked-night.png" media="(prefers-color-scheme: dark)"><img src="docs/img/desktop-online-blocked.png" alt="The Online tab when the router opened no port: only this network can join, the fix named, and the option to let the friend host" width="720"></picture>
</p>

The app says *Your router didn't open a port, so only this network can join*. To fix it:
1. Turn on **UPnP** in your router's settings. Some provider gateways are managed only from a
   phone app: look there for UPnP or **Port forwarding**. You can also forward UDP 27420-27421 to
   your PC by hand.
2. Press **Stop**, then **Host** again.

If your router has neither setting, or the app says carrier-grade NAT or a second router, **let
your friend host instead**. Joining needs nothing from a router.

#### It works, but the player list says "Via this PC", not "Direct"

That is fine. The two networks would not let the PSPs reach each other directly, so your PC
passes the traffic along. It adds a little ping. Phone
networks and some routers cause it, and nothing needs fixing.

#### We're in the same house as the PC and can't connect

Use the **LAN invite**. The Online tab shows two invites, each labelled for who it is for: the
**Internet invite** for friends elsewhere, and the **LAN invite** for PSPs on the same Wi-Fi as
the PC. Many routers do not loop their own public address back into the house, so the room
code and the Internet invite lead nowhere from inside it; and a PSP on a WPA2 plugin hears no
broadcasts, so it never finds the PC by itself. The LAN invite is the PC's address on your own
network, and it works.

An invite is longer than four letters. On the PSP the Code box shows four places and takes
more: **press → after the 4th letter to type more.**

#### Can a PSP host instead of a PC?

Yes, with GBAdhoc's own *Create room*, but the PSP's router must forward **UDP 27500** to that
PSP. Letting a PC host is easier, because GBAdhoc XMB opens its own ports.

#### It says the port is already in use

A GBAdhoc relay is already running on this PC: the standalone `gbadhoc-relay`, or another copy of
the app. The app never starts a second relay on the same port or stops the first one. It offers
**Use it**, with that relay's invite code, or to host on the next free port.

#### Does my IP address get shared?

With the person you invite, yes. A friend on the internet connects to your PC, so they learn its
public IP, and the invite code contains it. The app keeps the address hidden on screen until you
click *Show*, and *Copy message* never includes it. The room code does not contain it, though
the directory gives it to whoever looks the code up. Share codes only with people you would
tell your address.

#### Do codes expire?

No. A room code lasts while you host. An invite code stays valid while your PC keeps its public
address and port.

#### Does the PC have to stay on?

Yes. The room lasts while the app is open and hosting, and the app keeps the PC from sleeping
meanwhile. Settings › *Host when GBAdhoc XMB starts* (off by default) opens the room as soon as
the app opens.

#### What does the USB driver install change on my PC?

Only the driver of the PSP in USB (via PC) mode, USB ID 054C:01CF: Windows' own WinUSB is bound to
it (Windows 8 or later; nothing is downloaded or copied). The memory-stick USB mode and your other devices keep their drivers. To let Windows trust the
driver file, the app adds a certificate it makes for this driver to the PC; its private key is
destroyed straight away, so it can sign nothing else. **Uninstall** in the Online tab removes the
driver, the certificate and the PSP's entry in Device Manager. The installer installs the same
driver the same way (with the PSP unplugged, Windows keeps it ready for the first time it is
plugged in), and uninstalling the app offers to remove it.

#### Is it safe to open a port?

The ports are open only while you host, and *Stop* removes them from the router. Only link
traffic passes through your PC, never game files. The relay is GBAdhoc's own server code
(`shared/relay/`), with the same protections as the public server:
- a cookie challenge before any room is made;
- no reply larger than its request;
- per-address and per-player limits;
- rooms that expire;
- fixed-size tables.

The app never changes Windows Firewall, and it only follows a UPnP answer to an address on your
own network.

#### How many players, and what are the limits?

One room per PC, up to five players. The app's check confirms your public address but cannot
test traffic arriving from outside. Only UPnP-IGD is tried, not NAT-PMP or PCP. On *Stop* the
code is removed from the directory at once. After a crash it stays listed for 3 minutes.
