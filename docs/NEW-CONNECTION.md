# A new Wi-Fi connection from inside the PSP app

Settings > **Network** (and the *Network settings* button a fetch shows when offline) opens the
Wi-Fi panel (`psp/newconn.c`):

- no saved connection: **Set up a new connection** / Not now;
- otherwise: the saved connections (X connects with that one, then the firmware's dialog if it
  fails, as before) and **New connection…**.

A new connection is:

1. **scan** (`sceNetApctlScanUser`, then the BSS list; the network thread runs it);
2. **pick** a network (strongest first, one row per name, hidden networks are not listed);
3. **password** in the firmware's keyboard (`sceUtilityOsk`); WPA 8-63 characters or 64 hex,
   WEP 5/13 characters or 10/26 hex, checked before anything is written;
4. **security** from the scan; asked only when the scan cannot name it (the firmware's
   "unsupported", usually a WPA2/WPA3-only router);
5. **save** into the first free slot of 1..10, never over a saved one;
6. **connect** to it and wait for an address (the same 30 s bring-up as the app's own).

If the test fails the panel offers *Type the password again* (the slot it just made is removed
first), *Keep it saved* or *Remove it*.

## How a connection is written, and the safety rules

Through the firmware's own netparam functions, never the registry, in the order the XMB's own
wizard uses (below), with one change: every value goes into the scratch connection 0 *before*
the new slot is made, so a crash can leave a blank connection only between two calls.

1. reset scratch 0 (`DeleteNetParam(0)`, `CreateNetParam(0)`); set name (= SSID), SSID,
   security, the key, DHCP into it, each value by pointer, strings in zero-filled 128-byte
   buffers;
2. the first slot of 1..10 for which `CheckNetParam` answers exactly 0x80110601 (no
   connection); any other answer stops the save;
3. `CreateNetParam(slot)`, `CopyNetParam(0, slot)` (this commits to flash), read the slot's
   SSID and security back;
4. on any failure after step 3 began, delete that slot, and only that slot;
5. always reset scratch 0 again (this also wipes the password from it).

Suspend is held off (`scePowerLock`) during the writes, as the firmware does. The password is
never logged. DNS and proxy keep the firmware's defaults.

## Evidence (firmware 6.61, disassembled)

From the official 6.61 update (archive.org copy, MD5 `6be8878f…d301`, the hash in Sony's own
download URL), decrypted with pspdecrypt, read with prxtool:

- `sceUtility_netparam_internal` is exported by `kd/utility.prx` with attribute 0x4001 (syscall
  export: user mode may call it). Its NIDs were re-scrambled in 6.x, and psplibdoc's names for
  them are wrong (it swaps Create and Delete). But utility.prx keeps a table of the OLD NIDs
  that loadcore resolves: PSPSDK's 0x072DEBF2 Create, 0x9CE50172 Delete, 0xFB0C4840 Copy and
  0xFC4516F3 Set (params 0-24) map to the real functions, so PSPSDK's stubs link.
- Create(n) makes connection n at once with the firmware defaults (version 5, device 1,
  auth_proto 0, empty name/SSID, proxy port 8080) and does NOT touch connection 0 (PSPSDK's
  header says it clears 0: not on 6.61). Set writes only connection 0, which must exist
  (0x80110601), checks values (0x80110605), refuses params 25-31. Copy(src, dest) needs both
  to exist and flushes the registry. Delete has no guard at all (even 0 or a saved slot).
- The wizard in `vsh/module/netconf_plugin.prx`: Delete(0), Create(0); CheckNetParam 1..10 to
  the first 0x80110601, Create(n) (none free: 0x80110404); Set each value; Copy(0, n); on error
  delete n; always Delete(0), Create(0); all under power and reboot locks.
- auth_proto (param 2): 0 none, 1 WEP 64, 2 WEP 128, 3 WPA-PSK (TKIP), 4 WPA-PSK (AES).
  wep_key (3): the key's 5/13 bytes. wpa_key_type (21): 1 passphrase 8-63, 0 raw 64 hex as 32
  bytes. wpa_key (22): 64-byte field. Slots: the XMB uses 1..10 (Sony's manual: "up to 10").
- The scan: `sceNetApctlScanUser` 0xE9B2E5E6, `GetBSSDescIDListUser` 0x6BDDCB8C,
  `GetBSSDescEntryUser` 0x04776994 are unchanged hash-matched user exports of sceNetApctl on
  6.60 (psplibdoc); pspautotests' `net/inet/apscan` records their shape on a real PSP. The
  scan's security numbers (0 none, 1 WEP, 2 WPA TKIP, 3 unsupported, 4 WPA AES) come from
  PPSSPP/JPCSP, not from the firmware: the log prints them so a hardware run confirms them.
- WPA2: ARK-4's built-in `wpa2` setting (on by default in its SETTINGS.TXT) makes a WPA2 router
  scan and save as WPA-PSK (AES); with it on, WEP and TKIP stop working.

Not known: what the firmware's in-game network dialog (netconf CONNECTAP) shows with no saved
connection. No source shows it offering "New Connection"; PPSSPP and JPCSP skip its list.

## Tested

PPSSPP only (it fakes 4 open access points and has none of the netparam writers, so every save
there fails at its first call): the panel with and without saved connections, the scan, the
list, the password checks, the security choice and the save-failure path ("Not saved … nothing
was saved"). Harness tokens for this: `nc:none` (list no saved connection), `nc:sec=N` (every
network scans as security N), `osk:TEXT` (the next keyboard answers TEXT). PPSSPP cannot show the firmware's keyboard being typed into, a real scan,
a real save or a real connect: those need a PSP.

## On hardware (the owner)

Use a PSP whose saved connections you can live with changing, and a network whose password you
know. Before starting, note the connections in the XMB: **Settings > Network Settings >
Infrastructure Mode**.

1. Copy the test EBOOT to `PSP/GAME/GBAdhocXMB/EBOOT.PBP` and start *GBAdhoc XMB*.
2. Settings > Network > X. The panel lists your saved connections and *New connection…*.
3. *New connection…* > X. After 2-5 s the networks in range are listed with their security and
   signal. Check your router is there with the right security (WPA-PSK (AES) for a WPA2 router
   with ARK-4's WPA2 option on).
4. Pick it, type its password in the keyboard, confirm.
5. Expected: *Saving…*, then *Connected to "…" (IP). It is saved on this PSP as connection N.*
6. Quit to the XMB: Network Settings > Infrastructure Mode lists a new connection named like the
   network, every old one unchanged. *Test Connection* on it should pass.
7. Also try: a wrong password (expect *It did not connect* and the three choices; *Remove it*
   must leave the XMB's list as it was before step 3), and O at each step (nothing saved).
8. Send `PSP/GAME/GBAdhocXMB/log/xmbapp.log`: its `newconn:` lines show the scan, the slot
   used, every firmware code, and how each saved connection is set (security numbers, never a
   key).

**Removing the test connection afterwards:** XMB > Settings > Network Settings > Infrastructure
Mode, highlight the new connection, Triangle > *Delete* > Yes.
