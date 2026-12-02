# shared/relay: the GBR1 relay core, vendored from GBAdhoc

GBAdhoc's online play (4.6.0-beta.4 and later, experimental) carries the ad hoc link over the
internet through a GBR1 relay / rendezvous server. GBAdhoc XMB for Windows can host that relay
itself (the Online tab). This folder holds the same core the public server runs, so both hosts
enforce the same rules.

## Where it comes from

| Here | Upstream (github.com/ShoshinFauteux/GBAdhoc) |
|---|---|
| `relay_core.c`, `relay_core.h`, `relay_proto.h`, `relay_dirclient.c/.h`, `invite_code.h` | `netdrv/` |
| `client/transport_relay.c/.h`, `client/netdrv.c/.h`, `client/netdrv_wire.h` | `netdrv/` |
| `tests/test_relay_nat.c`, `tests/test_relay_desktop.c`, `tests/test_invite.c`, `tests/fuzz_relay.c`, `tests/relay_client.c` | `tools/relay/` |

Upstream: GBAdhoc **5.0.0** (tag `v5.0.0`, `e3647c20`, 2026-11-30), the release the players' relay at
relay.rayquaza.ca runs. Against the copy before it (`27529b65`, branch `claude/b5-online`, 2026-11-07) the
relay core and the wire format are unchanged; the console side (`client/`) and its tests gained redundant
DATA for adapter rooms (`ND_T_DATAR`), the side lane beside netdrv's frames, and dropping a peer LAN candidate
that never answered. Earlier copies: `27529b65` (home relay discovery -- DISCOVER / DISCOVERED,
`relay_core_set_discover`, `_set_public_port`, `_set_name` -- with `446ba425`, direct-connect: the relay-LAN
host candidate, `relay_core_set_public_ip`, symmetric-NAT port prediction, the 45 s slot timeout), `092a4879`
(the 32-bit invite decoder; GBAdhoc XMB 0.2.0-beta.1 shipped this one), `7b44d9a5`, `24e3e2dd` (the directory
-- REGISTER / LOOKUP --, the home code and invite codes), `cb6eb47f`. The protocol and its
security rules are specified in GBAdhoc's `docs/ONLINE-TUNNEL.md`, sections 5 and 6 and
"Desktop hosts and discovery" and "Home relay discovery".

`relay_core.c` and `relay_dirclient.c` (the host's side of the directory: register this PC's
room code with the shared server) are built into `GBAdhoc-XMB.exe`, with `invite_code.h`. `client/` (the console side of the
protocol and netdrv, the link-session layer) and `tests/` are built only by the tests, which
drive simulated consoles through the desktop relay.

## Licence

GBAdhoc is a fork of gpSP and is licensed **GPL-2.0-or-later** (its `COPYING`; gpSP's source
headers carry the "or (at your option) any later version" grant). These files are by the same
author as GBAdhoc XMB and come under that same licence, which matches this repository's
(`LICENSE`, GPL-2.0-or-later). No other licence applies to them.

## Local changes

Upstream files are copied unchanged except for one marked addition to the core, a read-only view
of the room table for the Online tab's room and player list:

- `relay_core.h`: `rl_slot_view`, `rl_room_view` and `relay_core_rooms()`;
- `relay_core.c`: `rl_slot.since_ms` (set when a slot is filled) and `relay_core_rooms()`.

The view copies codes, slot numbers, addresses, NAT classes and times; it never copies a token and
never changes state. Every addition is marked `XMB addition`. It is a candidate to upstream.

Updating: copy the upstream files over these, re-apply the marked addition, and run
`desktop/tests/test_online.sh` (the NAT model, the fuzz test, and the desktop host's own tests).
