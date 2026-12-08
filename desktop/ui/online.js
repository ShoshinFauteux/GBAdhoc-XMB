/* GBAdhoc XMB — the Online tab: "Host online room" (GBAdhoc's relay on this PC).
   Pure view code: describe(status) says what the state means, html(status, check, view) draws it.
   desktop.js owns the polling and the buttons; tests/online_ui.js runs these on fixtures.
   Codes are drawn as the lobby's code tiles (a letter a tile); the note carries the link light.
   Two invites, each labelled for who it is for (hardware test 2026-12-02): the Internet invite
   for friends elsewhere, the LAN invite for PSPs on this Wi-Fi. A PSP at home must use the LAN
   invite: the router does not loop the public address back, and a PSP on a WPA2 plugin hears
   no broadcasts, so it never finds this PC by itself. */
(function (root) {
  'use strict';
  const esc = s => String(s == null ? '' : s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/"/g, '&quot;');
  const SHARED = 'relay.rayquaza.ca';
  const FAQ = 'https://github.com/ShoshinFauteux/GBAdhoc-XMB#faq-and-troubleshooting';   // the troubleshooting lives only in the README's FAQ
  const NO_FILES = 'No game files pass through this PC: only link traffic, the same as between two PSPs.';

  function ports(st) { const p = (st && st.port) || 27420; return `UDP ${p}-${p + 1}`; }
  function relayAddr(ip, st) { const p = (st && st.port) || 27420; return p === 27420 ? ip : `${ip}:${p}`; }
  function sharedTip() { return `Joining needs nothing from a router, so the easy way round is to let your friend host on their PC. Or skip the PC: on the PSPs, Create room on the shared server (${SHARED}, the default), which needs nothing from either router.`; }
  // what a friend types, best first: the room code while the directory has it, else the invite
  function bestCode(st) {
    const cd = (st && st.codes) || {}, dir = cd.directory || {};
    if (cd.room && cd.roomRegistered && dir.state === 'registered') return { kind: 'room', code: cd.room, backup: cd.invite || '' };
    if (cd.invite) return { kind: 'invite', code: cd.invite, backup: '' };
    return null;
  }
  // the sentence the big Copy button puts on the clipboard (paste it in a chat)
  function shareText(st) {
    const b = bestCode(st), cd = (st && st.codes) || {};
    const how = 'On your PSP: GBAdhoc > Wireless > Online > Join with code.';
    // GBAdhoc's own guidance for online play (its README and 5.0.0 notes): 5.0.0 on both PSPs and
    // the same BIOS setup; the simplest is none (GBAdhoc bundles its own). A gba_bios.bin left on
    // one PSP only is the most common reason a link is refused. Never tell anyone to add one.
    const same = 'Both of us need GBAdhoc 5.0.0 and the same BIOS setup: easiest is a fresh install with no gba_bios.bin.';
    if (st && st.verdict === 'open' && b)
      return `Join my GBAdhoc room: ${b.code}. ${how}${b.backup ? ` If that code does not work, use ${b.backup}.` : ''} ${same}`;
    if (cd.inviteLan) return `Join my GBAdhoc room on our Wi-Fi: ${cd.inviteLan}. ${how} ${MORE} ${same}`;
    return '';
  }

  // the PSP's Code box shows four places and takes more
  const MORE = 'An invite is longer than 4 letters: press → after the 4th to type more.';
  const LAN_HOME = 'PSPs on this Wi-Fi join with the LAN invite below.';
  // a code as tiles: slot names it for the ink-in (desktop.js), dashes become a small gap mark
  function tiles(code, cls, slot) {
    let i = 0;
    const cells = String(code || '').split('').map(ch => ch === '-' ? '<i class="dash"></i>' : `<span style="--i:${i++}">${esc(ch)}</span>`).join('');
    return `<span class="code ${cls || ''}"${slot ? ` data-slot="${esc(slot)}"` : ''} data-code="${esc(code)}" role="img" aria-label="${esc(String(code || '').split('').join(' '))}">${cells}</span>`;
  }
  function lamp(tone, running) { return `<i class="lamp ${running === false ? 'idle' : tone || 'info'}"></i>`; }
  function noteHTML(d, running) {
    return `<div class="note ${d.tone || 'info'} onote">${lamp(d.tone, running)}<div><b>${esc(d.title)}</b><div class="tx">${esc(d.text)}${d.shared ? ' ' + esc(sharedTip()) : ''}</div></div></div>`;
  }

  // What the state means, in words: {tone, title, text, shared}
  function describe(st) {
    if (!st || !st.running) return { tone: '', title: 'Not hosting', text: 'Host a room on this PC and the PSPs connect here instead of the shared relay: the lowest ping when your router allows it.', shared: false };
    const up = st.upnp || {}, rel = st.relay || {}, wan = up.wan || '';
    switch (st.verdict) {
      case 'checking':
        return { tone: 'info', title: 'Hosting · checking your router…', text: `${LAN_HOME} Asking the router to open the ports with UPnP.`, shared: false };
      case 'open': {
        const pub = rel.state === 'ok' && rel.pub ? rel.pub : wan;
        let text = `Players on the internet can reach this PC at its public address${pub ? ' (shown below)' : ''}.`;
        const dir = (st.codes && st.codes.directory) || {};
        if (dir.state === 'failed')
          return { tone: 'warn', title: 'Hosting on this PC · the directory is unreachable',
            text: `${dir.name || SHARED} did not take the room code${dir.error ? ' (' + dir.error + ')' : ''}, so nobody can look it up right now. The invite code needs no server: share that instead. The room keeps trying to register every 60 s.`, shared: false };
        text = `${ports(st)} open via UPnP. ` + text + ' Friends elsewhere join with the room code or the Internet invite; PSPs on this Wi-Fi with the LAN invite.';
        if (rel.state === 'ok') text += ' The shared relay sees the same address.';
        else if (rel.state === 'noanswer' || rel.state === 'nodns') text += ' Not verified from outside: the shared relay did not answer.';
        const b = bestCode(st);
        if (b) return { tone: 'ok', title: `Ready: friends can join with ${b.kind === 'room' ? 'code' : 'invite code'} ${b.code}`, text, shared: false };
        return { tone: 'ok', title: `Hosting on this PC · ${ports(st)} open via UPnP`, text, shared: false };
      }
      case 'cgnat':
        return { tone: 'bad', title: 'Your internet connection is behind carrier-grade NAT',
          text: `Your router's internet address${wan ? ' (' + wan + ')' : ''} is shared with other customers of your provider, so nobody on the internet can reach this PC. PSPs on this Wi-Fi still can, with the LAN invite.`, shared: true };
      case 'double-nat':
        return { tone: 'bad', title: 'A second router sits in front of this one',
          text: `${wan && /^(10\.|172\.(1[6-9]|2\d|3[01])\.|192\.168\.)/.test(wan) ? `Your router's internet address is ${wan}, a private address: another router (often the provider's modem) is between it and the internet` : 'The internet sees this PC at another address than your router has: another router is in between'}, and UPnP only opened the first one. Put the modem in bridge mode or forward ${ports(st)} on it too.`, shared: true };
      default: break;
    }
    // lan-only
    if (up.state === 'off') return { tone: 'warn', title: 'Hosting for this network only', text: 'Port mapping is off, so only PSPs on this network can join, with the LAN invite (or forward the ports on your router by hand).', shared: true };
    if (up.state === 'conflict') return { tone: 'warn', title: 'The port is taken on your router', text: `${up.detail || ''} Pick another port in Settings below. PSPs on this network can still join, with the LAN invite.`.trim(), shared: true };
    const fix = `The fix: turn on UPnP in your router's settings (a provider gateway you manage from a phone app has it, or Port forwarding, in that app), or forward ${ports(st)} to ${(st.lan || [])[0] || 'this PC'}; then Stop and Host again.`;
    if (up.state === 'failed') return { tone: 'warn', title: "Your router didn't open a port, so only this network can join", text: `${up.detail || 'The router refused the port mapping.'} ${fix} ${LAN_HOME}`, shared: true };
    return { tone: 'warn', title: "Your router didn't open a port, so only this network can join", text: `No UPnP router answered. ${fix} ${LAN_HOME}`, shared: true };
  }

  // What a friend types on the PSP (Wireless › Online › Join with code): the room code, four
  // tiles, looked up in the directory; and the two invites, which need no server, each labelled
  // for who it is for. When the directory cannot be used the invites come first.
  function inviteRow(kind, code, sub, slot) {
    const label = kind === 'lan' ? 'LAN invite' : 'Internet invite', who = kind === 'lan' ? 'for PSPs on this Wi-Fi' : 'for friends elsewhere';
    return `<div class="srow invrow" data-invite="${kind}"><div class="t"><b>${label} <span class="lbl">${who}</span></b><small class="p">${sub}</small></div>${code ? tiles(code, 'sm', slot) + `<button class="b sm" data-copy="${esc(code)}">Copy</button>` : '<span class="none">—</span>'}</div>`;
  }
  function codesHTML(st, view) {
    const cd = (st && st.codes) || {}, dir = cd.directory || {};
    if (!cd.room) return '';
    const outside = st.verdict === 'open';
    const dirOff = dir.state === 'off', dirDown = dir.state === 'failed' || (dir.state === 'registering' && (dir.tries || 0) >= 3);
    const roomNote = dirOff ? 'The directory is off in Settings: only PSPs on this network that point at this PC can use these four letters. Share an invite.'
      : dir.state === 'registering' && !dirDown ? `Registering on ${esc(dir.name || SHARED)}…`
      : dirDown ? `Cannot be looked up: the directory${dir.error ? ' refused it (' + esc(dir.error) + ')' : ' is unreachable'}. The invites need no server.`
      : !outside && st.verdict !== 'checking' ? 'Registered, but players outside cannot reach this PC (see above). PSPs on this network can use it.'
      : `Looked up on ${esc(dir.name || SHARED)}. Lookups only; no game traffic.`;
    const inv = cd.invite || '', lanInv = cd.inviteLan || '';
    const len = s => s.replace(/-/g, '').length;
    const off = dirOff || dirDown || !cd.roomRegistered;
    const msg = shareText(st);
    const share = msg ? `<div class="oshare"><div class="t"><small>Send this to your friend</small><div class="msg" id="on-share">${esc(msg)}</div></div><button class="b primary big" data-copy="${esc(msg)}" data-copylabel="the invite message" id="on-copyshare">Copy message</button></div>` : '<div></div>';
    const room = `<div class="tell"><div class="rc ${off ? 'off' : ''}">${tiles(cd.room, 'big' + (off ? ' idle' : ''), 'room')}
        <div class="acts"><button class="b sm" data-copy="${esc(cd.room)}">Copy code</button><small title="Four letters. The PSP asks the directory where room ${esc(cd.room)} is.">Room code · 4 letters · via the directory</small></div>
        <div class="sub">${roomNote}</div></div>${share}</div>`;
    const invites = inviteRow('internet', inv, inv ? `Send it to a friend in another house. It is this PC's public address${len(inv) === 11 ? ' and port' : ' and the default port'} plus a check character${view.showIp ? '' : ' (hidden above, but anyone with the code can read it)'}; no server needed.` : 'No public address found yet, so there is no Internet invite.', 'inet')
      + (lanInv ? inviteRow('lan', lanInv, 'Same house or Wi-Fi as this PC? Use this one: the Internet invite does not work from inside your own network, and a PSP on a WPA2 plugin never finds this PC by itself.', 'lan') : '');
    const order = dirOff || dirDown ? invites + room : room + invites;
    return `<div class="sec codes"><h3>Tell your friend</h3>${order}
      <div class="srow"><div class="t"><b>On the PSP</b><small class="p">Wireless › Online › <i>Join with code</i>, then type the room code or an invite (one PSP creates the room with it, the other joins). The Code box shows four places and takes more: <b style="display:inline">press → after the 4th letter to type more</b>. GBAdhoc with online play, Settings › Online play on.</small></div></div></div>`;
  }

  function fmtDur(s) { s = Math.max(0, Math.floor(s || 0)); if (s < 60) return s + ' s'; if (s < 3600) return Math.floor(s / 60) + ' min ' + (s % 60) + ' s'; return Math.floor(s / 3600) + ' h ' + Math.floor(s % 3600 / 60) + ' min'; }
  function pathCell(p) {
    return p.path === 'direct' ? '<span class="pill ok" title="The two PSPs exchange game traffic directly; this PC only keeps the room">Direct</span>'
      : '<span class="pill warn" title="No direct path between them, so this PC forwards every packet">Via this PC</span>';
  }
  function pingCell(p) {
    if (p.path === 'direct') return '<span class="dim" title="Game traffic goes between the PSPs, not to this PC">—</span>';
    if (p.pingMs < 0) return '<span class="dim">—</span>';
    const tone = p.pingMs <= 60 ? 'ok' : p.pingMs <= 150 ? 'warn' : 'bad';
    return `<span class="pill ${tone}">${p.pingMs} ms</span>`;
  }
  function lossCell(p) { if (p.path === 'direct' || p.lossPct < 0) return '<span class="dim">—</span>'; return `<span class="${p.lossPct >= 3 ? 'bad' : p.lossPct >= 1 ? 'warn' : ''}">${p.lossPct.toFixed(1)} %</span>`; }
  const MODE = { cable: 'Link Cable', adapter: 'Wireless Adapter', any: 'any link' };

  function roomsHTML(st) {
    const rooms = (st && st.rooms) || [];
    if (!rooms.length) return `<div class="srow"><div class="t"><b>No rooms yet</b><small class="p">When PSPs join with this PC's room code or an invite (Wireless › Online › Join with code), they appear here. The first one in hosts the session.</small></div></div>`;
    return rooms.map(r => `<div class="oroom" data-code="${esc(r.code)}"><div class="orh"><span class="ocode">${tiles(r.code, 'sm', 'r:' + r.code)}</span><span class="t"><b>${r.players.length} ${r.players.length === 1 ? 'player' : 'players'}</b><small class="p">${esc(MODE[r.mode] || 'any link')} · open ${fmtDur(r.ageS)}${r.joined ? '' : ' · waiting for a guest (the code lasts 10 minutes)'}</small></span><span class="pill ${r.joined ? 'ok' : 'warn'}">${r.joined ? 'Linked' : 'Waiting'}</span><button class="b sm" data-copy="${esc(r.code)}">Copy code</button></div>
      <table class="otab"><thead><tr><th>Player</th><th>From</th><th>Path</th><th>Ping to this PC</th><th>Loss</th><th>Packets/s in · out</th><th>Connected</th></tr></thead><tbody>
      ${r.players.map(p => `<tr data-slot="${p.slot}"><td><b>${p.slot === 0 ? 'Host' : 'Guest ' + p.slot}</b>${p.nick ? ' · ' + esc(p.nick) : ''}</td><td>${esc(p.where)}<small> ${esc(p.ip)}</small></td><td>${pathCell(p)}</td><td>${pingCell(p)}</td><td>${lossCell(p)}</td><td class="mono">${p.ppsIn} · ${p.ppsOut}</td><td>${fmtDur(p.connS)}</td></tr>`).join('')}
      </tbody></table></div>`).join('');
  }

  function checkHTML(c, busy) {
    if (busy) return `<div class="srow"><div class="t"><b>Checking…</b><small class="p">Asking the router and the shared relay. This takes a few seconds.</small></div></div>`;
    if (!c) return `<div class="srow"><div class="t"><b>Not run yet</b><small class="p">Finds your router, its internet address and what kind it is, and how the shared relay sees this PC. Nothing is changed.</small></div></div>`;
    const up = c.upnp || {}, rel = c.relay || {};
    const wanCls = { public: 'public', private: 'private: a second router is in front', cgnat: 'carrier-grade NAT (shared with other customers)', loopback: 'loopback', invalid: 'not valid' }[up.wanClass] || '';
    const nat = { open: 'open: one mapping per socket (direct paths can work)', symmetric: 'symmetric: a new port per destination (the relay is used)', unknown: 'unknown' }[rel.nat] || 'unknown';
    const verdict = { open: ['ok', 'Can host for the internet'], cgnat: ['bad', 'Cannot host for the internet: CGNAT'], 'double-nat': ['bad', 'Cannot host for the internet: double NAT'], 'lan-only': ['warn', 'This network only'] }[c.verdict] || ['', '—'];
    return `<div class="srow"><div class="t"><b>UPnP router</b><small>${up.state === 'found' ? esc(up.router) + ' · this PC is ' + esc(up.local) : esc(up.detail || 'none found')}</small></div><span class="pill ${up.state === 'found' ? 'ok' : 'warn'}">${up.state === 'found' ? 'Found' : 'Not found'}</span></div>
      <div class="srow"><div class="t"><b>Router's internet address</b><small>${up.wan ? `<span class="secret" data-secret="${esc(up.wan)}">hidden</span> · ${esc(wanCls)}` : '—'}</small></div>${up.wan ? '<button class="b sm" data-show>Show</button>' : ''}</div>
      <div class="srow"><div class="t"><b>Shared relay (${esc(rel.name || SHARED)})</b><small class="p">${rel.state === 'ok' ? `Sees this PC at <span class="secret" data-secret="${esc(rel.pub)}">hidden</span> · NAT ${esc(nat)}` : rel.state === 'nodns' ? 'Could not be found (no DNS answer)' : rel.state === 'off' ? 'Not asked' : 'Did not answer'}</small></div><span class="pill ${rel.state === 'ok' ? 'ok' : 'warn'}">${rel.state === 'ok' ? 'Reachable' : 'No answer'}</span></div>
      <div class="srow"><div class="t"><b>Verdict</b><small class="p">${c.verdict === 'open' ? 'UPnP and a public address: hosting here should work for players on the internet.' : c.verdict === 'lan-only' ? 'Only PSPs on this network could join, unless you forward the ports by hand.' : 'Use the shared relay for internet play.'}</small></div><span class="pill ${verdict[0]}">${verdict[1]}</span></div>`;
  }

  // The live part in pieces, so the poll redraws only what changed (and the link light, which
  // stays in the page, can change state smoothly): note, codes, pc, rooms.
  // noteData: the plain note's {tone, title, text, running}, or null when the note is a card.
  function parts(st, view) {
    view = view || {};
    const d = describe(st);
    const up = (st && st.upnp) || {}, rel = (st && st.relay) || {};
    const lan = (st && st.lan) || [];
    const pub = rel.state === 'ok' && rel.pub ? rel.pub : up.wan;
    let rows = '';
    if (st && st.running) {
      const reach = { open: ['ok', 'Internet + this network'], checking: ['', 'Checking…'], cgnat: ['bad', 'This network only (CGNAT)'], 'double-nat': ['bad', 'This network only (double NAT)'], 'lan-only': ['warn', 'This network only'] }[st.verdict] || ['', '—'];
      rows = `<div class="srow"><div class="t"><b>Listening</b><small>${esc(ports(st))} on ${st.bind === '0.0.0.0' ? 'every network of this PC' : esc(st.bind)} · for ${fmtDur(st.sinceS)}</small></div><span class="pill ok">On</span></div>
        <div class="srow"><div class="t"><b>Router</b><small class="p">${up.state === 'mapped' ? esc(up.detail) : up.state === 'searching' || !up.state ? 'Looking for a UPnP router…' : esc(up.detail || '—')}</small></div><span class="pill ${up.state === 'mapped' ? 'ok' : up.state === 'searching' || !up.state ? '' : 'warn'}">${up.state === 'mapped' ? 'Ports open' : up.state === 'off' ? 'Off' : up.state === 'searching' || !up.state ? 'Checking' : 'Not open'}</span></div>
        <div class="srow"><div class="t"><b>Reachable from</b><small class="p">PSPs on this network${lan.length ? ': ' + lan.map(ip => `<span class="mono">${esc(relayAddr(ip, st))}</span>`).join(', ') : ''}</small></div><span class="pill ${reach[0]}">${reach[1]}</span>${lan.length ? `<button class="b sm" data-copy="${esc(relayAddr(lan[0], st))}">Copy</button>` : ''}</div>
        ${pub ? `<div class="srow"><div class="t"><b>Public address</b><small>${view.showIp ? esc(relayAddr(pub, st)) : 'hidden · the guest sees this address'}</small></div><button class="b sm" data-showpub>${view.showIp ? 'Hide' : 'Show'}</button><button class="b sm" data-copypub>Copy</button></div>` : ''}`;
    }
    const running = !!(st && st.running);
    const busy = !running && view.conflict ? conflictHTML(view.conflict, view) : '';
    if (busy && view.useExternal) return { note: busy, noteData: null, codes: '', pc: '', rooms: '' };
    const noteData = busy ? null : { tone: d.tone || 'info', title: d.title, text: d.text + (d.shared ? ' ' + sharedTip() : ''), running };
    return {
      note: busy || noteHTML(d, running), noteData,
      codes: running ? codesHTML(st, view) : '',
      pc: `<div class="sec"><h3>This PC</h3>${rows || `<div class="srow"><div class="t"><b>Ports</b><small>${esc(ports(st))} (UDP), opened on the router with UPnP while you host and closed when you stop</small></div><span class="pill">Off</span></div>`}</div>`,
      rooms: `<div class="sec"><h3>Rooms</h3>${running ? roomsHTML(st) : `<div class="srow"><div class="t"><b>Not hosting</b><small class="p">Rooms appear here while this PC hosts.</small></div></div>`}</div>`
    };
  }
  function statusHTML(st, view) {
    const p = parts(st, view);
    return `<div id="on-note">${p.note}</div><div id="on-usb">${(view && view.usbHTML) || ""}</div><div id="on-codes">${p.codes}</div><div id="on-rooms">${p.rooms}</div><div id="on-pc">${p.pc}</div>`;
  }

  // The port was busy when Host was pressed (desktop.js asked onlineConflict):
  //   checking: probing it;  relay: a GBAdhoc relay answers there (the standalone gbadhoc-relay,
  //   or another copy of this app): use it, or host on the next free port;  else another program
  //   holds it (desktop.js has already moved to the free port).  view.useExternal: "Use it" chosen.
  function conflictHTML(c, view) {
    if (!c) return '';
    if (c.checking) return `<div class="note info onote" id="on-conflict">${lamp('info')}<div><b>UDP ${c.port}-${c.port + 1} is in use on this PC</b><div class="tx">Checking whether it is a GBAdhoc relay…</div></div></div>`;
    if (!c.relay) return '';
    const p = c.port, fp = c.freePort;
    const where = c.addr && !/^127\./.test(c.addr) ? `${esc(c.addr)}:${p}` : `UDP ${p}`;
    const up = c.upnp || {};
    const reach = up.state === 'mapped' ? 'Your router forwards the port to this PC (UPnP), so players on the internet can reach it too.'
      : up.state === 'other' ? `Your router forwards UDP ${p} to another device (${esc(up.to)}), so only PSPs on this network can reach this relay.`
      : `Your router has no UPnP mapping of UDP ${p}: the internet invite works if you forwarded UDP ${p}-${p + 1} to this PC by hand.`;
    if (view && view.useExternal) {
      const inv = c.invite || '', lan = c.inviteLan || '';
      return `<div class="note ok onote" id="on-conflict">${lamp('ok')}<div><b>Using the GBAdhoc relay already running on this PC</b><div class="tx">It listens on ${where}. GBAdhoc XMB does not start, stop or watch it: its rooms and players are in that relay's own log. ${reach}</div></div></div>
        <div class="sec codes"><h3>Tell your friend</h3>
          ${inviteRow('internet', inv, inv ? `This PC's public address and port ${p}, plus a check character.${up.state === 'mapped' ? '' : ` Needs UDP ${p}-${p + 1} forwarded to this PC.`}` : 'No Internet invite: no public address was found, or the router forwards this port to another device.', 'xinet')}
          ${lan ? inviteRow('lan', lan, 'Same house or Wi-Fi as this PC? Use this one: the Internet invite does not work from inside your own network.', 'xlan') : ''}
          <div class="srow"><div class="t"><b>Room code</b><small class="p">None here: that relay keeps its own rooms. The first PSP in with an invite creates one and the second joins it. On the PSP the Code box takes more than four places: press → after the 4th letter to type more.</small></div></div>
          <div class="srow"><div class="t"><b>Or host here instead</b><small class="p">${fp ? `GBAdhoc XMB can host its own room on UDP ${fp}-${fp + 1} (the invite code then carries the port). The relay on ${p} keeps running.` : 'No free port pair nearby.'}</small></div>${fp ? `<button class="b sm" data-hostport="${fp}">Host on ${fp}</button>` : ''}<button class="b sm" data-unuse>Back</button></div></div>`;
    }
    return `<div class="note info onote" id="on-conflict">${lamp('warn')}<div><b>A GBAdhoc relay is already running on this PC</b><div class="tx">It answers on ${where}, so GBAdhoc XMB leaves it alone. Use it (PSPs join it with an invite), or host this app's own room on the next free port.</div>
      <div class="oacts"><button class="b sm primary" data-useext>Use it</button>${fp ? `<button class="b sm" data-hostport="${fp}">Host on UDP ${fp}-${fp + 1} instead</button>` : ''}<button class="b sm" data-unconflict>Dismiss</button></div></div></div>`;
  }

  function logHTML(st) {
    const log = (st && st.log) || [];
    if (!log.length) return '<div class="olog empty">Nothing yet.</div>';
    return `<div class="olog">${log.slice().reverse().map(l => `<div class="${esc(l.tone)}"><span class="mono">${esc(l.t)}</span>${esc(l.text)}</div>`).join('')}</div>`;
  }

  // the whole page; #on-live is what the poll redraws
  function html(st, check, view) {
    view = view || {};
    const running = !!(st && st.running);
    return `<div class="tools"><h1>Online play</h1><span class="pill ${running ? 'ok' : ''}" id="on-pill">${running ? 'Hosting' : 'Not hosting'}</span><span class="grow"></span>
      <button class="b" id="on-check" ${view.checking ? 'disabled' : ''}>Network check</button>
      <button class="b ${running ? 'danger' : 'primary'}" id="on-host" ${view.busy ? 'disabled' : ''}>${running ? 'Stop hosting' : 'Host online room'}</button></div>
      <div class="page opage">
        <div id="on-live">${statusHTML(st, view)}</div>
        <div class="sec"><h3>Network check</h3><div id="on-checkres">${checkHTML(check, view.checking)}</div></div>
        <div class="sec"><h3>Settings</h3>
          <div class="srow"><div class="t"><b>Port</b><small class="p">UDP, and the next one up for the address check. GBAdhoc's default is 27420; another port makes an invite 11 characters (it has to carry the port)</small></div><input class="num" id="on-port" type="number" min="1024" max="65534" value="${esc(view.port || 27420)}" ${running ? 'disabled' : ''}></div>
          <div class="srow"><div class="t"><b>Open the ports with UPnP</b><small class="p">Asks your router to forward them to this PC while you host, and removes them when you stop</small></div><span class="tog ${view.upnp !== false ? 'on' : ''}" id="on-upnp" ${running ? 'aria-disabled="true"' : ''}></span></div>
          <div class="srow"><div class="t"><b>Host when GBAdhoc XMB starts</b><small class="p">Opens the room as soon as the app opens, with the settings above. Off by default.</small></div><span class="tog ${view.autoHost ? 'on' : ''}" id="on-auto"></span></div>
          <div class="srow"><div class="t"><b>List the room in the directory</b><small class="p">Registers "this room code is at this PC" on ${esc(SHARED)} so a four-letter code works from anywhere. Off, only the invites work. The directory stores the code and this PC's address while you host; no names, no game traffic. Default on (the owner may change it).</small></div><span class="tog ${view.directory !== false ? 'on' : ''}" id="on-dir" ${running ? 'aria-disabled="true"' : ''}></span></div></div>
        <div class="sec"><div class="srow"><div class="t"><b>Trouble connecting?</b><small class="p">Hotspots, desyncs, routers, "Via this PC": the answers are in the FAQ.</small></div><button class="b sm" data-faq id="on-faq">Open the FAQ</button></div></div>
        <div class="sec"><h3>Before you host</h3>
          <div class="srow"><div class="t"><b>No game files</b><small class="p" id="on-nofiles">${esc(NO_FILES)}</small></div></div>
          <div class="srow"><div class="t"><b>Your address</b><small class="p">A guest on the internet connects to this PC, so they see its public IP address (with the shared relay, nobody sees anyone's).</small></div></div>
          <div class="srow"><div class="t"><b>Keep the PC on</b><small class="p">The room lasts while this PC is on and hosting. GBAdhoc XMB keeps the PC from sleeping while it hosts; closing the app or the lid ends the room.</small></div></div>
          <div class="srow"><div class="t"><b>What it needs</b><small class="p">A router with UPnP and a public IPv4 address. Carrier-grade NAT, many IPv6-only plans, dorms and phone hotspots cannot host: use the shared relay.</small></div></div>
          <div class="srow"><div class="t"><b>Windows Firewall</b><small class="p">The first time you host, Windows may ask whether GBAdhoc XMB may use the network. Allow it on the network you are on (Private, at home). If you said no: Windows Security › Firewall &amp; network protection › Allow an app through firewall, and tick GBAdhoc XMB. The app never changes firewall settings itself.</small></div></div></div>
        <div class="sec"><details id="on-logbox" ${view.logOpen ? 'open' : ''}><summary><h3>Log</h3></summary><div id="on-log">${logHTML(st)}</div></details></div>
      </div>`;
  }

  // the address the Copy button of the public row copies (kept out of the page until asked)
  function publicAddr(st) { const up = (st && st.upnp) || {}, rel = (st && st.relay) || {}; const pub = rel.state === 'ok' && rel.pub ? rel.pub : up.wan; return pub ? relayAddr(pub, st) : ''; }

  // ---------- PSP over USB: GBAdhoc Link inside the app (usblink.c) ----------
  // The host pushes {event:"usb", data:us} (once a second while the link runs, and on every
  // change); `us` is usblink_status_json: {running, auto, held, state: off|waiting|nodriver|cable|
  // linked, speed, rttUs, rttBestUs, lan, sockets, upBytes, downBytes, upKBs, downKBs, dgUp,
  // dgDown, dgFail, bad, pspBuild, why, err, sinceS, linkedS, pid, dev:{link, linkDriver,
  // linkProblem, storage, other}, log:[{t, text}]}.  `plan` is usbdrv_plan_json (the driver).
  // usbDescribe says what it means; usbHTML draws the section; usbFields are the live numbers
  // desktop.js writes in place once a second (the section is redrawn only when usbKey changes).
  const USB_HOW = ['Start GBAdhoc on the PSP', 'Wireless › Online › Network: <b>USB (via PC)</b>', 'Plug the PSP into this PC'];
  const isWinusb = (d) => /^winusb$/i.test(d || '');
  // the PSP is in USB (via PC) mode: Windows lists it (SetupAPI), or the link already has it
  function usbPresent(us) { return !!(us && ((us.dev && us.dev.link) || (us.running && /^(cable|linked|nodriver)$/.test(us.state)))); }
  // a working driver: Windows names WinUSB on the device, a package is installed, or the link
  // has the PSP open right now (which needs one)
  function usbDriverOk(us, plan) { const dev = (us && us.dev) || {}; return isWinusb(dev.linkDriver) || !!(plan && plan.packages && plan.packages.length) || !!(us && us.running && /^(cable|linked)$/.test(us.state)); }
  function usbDescribe(us, ctx) {
    ctx = ctx || {};
    us = us || {}; const dev = us.dev || {}, st = us.state || 'off', why = us.why || '';
    // the driver is WinUSB as Windows 8 and later have it: older Windows cannot use USB mode
    if (ctx.plan && ctx.plan.windowsOk === false)
      return { key: 'oldwin', tone: 'bad', pill: 'Windows 8+', title: 'USB (via PC) needs Windows 8 or later', text: 'Windows 7 and older are not supported for the PSP over USB. Play online on the PSP\'s Wi-Fi instead, or use a PC with Windows 8, 10 or 11.', act: '' };
    if (us.err) return { key: 'err', tone: 'bad', pill: 'Stopped', title: 'GBAdhoc Link could not start', text: us.err + ' Restart GBAdhoc XMB; if it happens again, the log below says more.', act: 'start' };
    if (st === 'nodriver' && /another program/i.test(why))
      return { key: 'busy', tone: 'warn', pill: 'In use', title: 'Another program has your PSP', text: 'Windows lets one program at a time use the PSP. Close the other one (the standalone gbadhoc-link.exe, Zadig, PSPLink), and the link takes the PSP by itself.', act: 'stop' };
    if ((st === 'nodriver' || dev.link) && dev.linkDriver && !isWinusb(dev.linkDriver))
      return { key: 'otherdrv', tone: 'warn', pill: 'Driver needed', title: `Your PSP has another USB driver (${dev.linkDriver})`, text: 'GBAdhoc Link talks to the PSP through WinUSB. Installing replaces the other driver for this PSP mode only (USB ID 054C:01CF); nothing else changes.', act: 'install' };
    if (st === 'nodriver' && isWinusb(dev.linkDriver))
      return { key: 'cantopen', tone: 'warn', pill: 'Cannot open', title: 'GBAdhoc Link cannot open your PSP', text: `The driver is there (WinUSB), but the PSP did not answer as GBAdhoc's USB (via PC) mode does${why ? ` (${why})` : ''}. Unplug the PSP and plug it in again; if a program such as PSPLink or Zadig is open, close it. A GBAdhoc without USB (via PC) cannot use this.`, act: 'stop' };
    if (st === 'nodriver' || (dev.link && !dev.linkDriver && !usbDriverOk(us, ctx.plan)))
      return { key: 'nodriver', tone: 'warn', pill: 'Driver needed', title: 'Your PSP needs its USB driver', text: 'Windows has no driver for the PSP in USB (via PC) mode yet. Install it once, here: one Windows prompt, then about a minute.', act: 'install' };
    if (us.running && st === 'linked')
      return { key: 'linked', tone: 'ok', pill: 'In a session', title: 'In a session', text: `Your PSP plays online through this PC's network${us.lan ? ` (${us.lan})` : ''}, the radio out of the path. It reaches the shared relay, a room this PC hosts, or a friend directly, as a PSP on your Wi-Fi would.`, act: 'stop' };
    if (us.running && st === 'cable')
      return { key: 'cable', tone: 'info', pill: 'Connected', title: 'PSP connected via USB', text: 'The cable is up. On the PSP, choose Find a match, Create room or Join with code: the session starts here.', act: 'stop' };
    if (dev.storage && !dev.link)
      return { key: 'stick', tone: 'info', pill: 'Memory stick mode', title: 'Your PSP is in its memory-stick USB mode', text: "That is the XMB's USB connection, for games and art (the Library). For online play over the cable, leave USB mode, start GBAdhoc and choose Wireless › Online › Network › USB (via PC).", act: us.running ? 'stop' : 'start' };
    if (us.held && dev.link)
      return { key: 'held', tone: '', pill: 'Stopped', title: 'USB link stopped', text: 'You stopped it. Start it again here; it starts by itself again the next time the PSP is plugged in this way.', act: 'start' };
    if (us.running || us.auto)
      return { key: 'waiting', tone: '', pill: 'Waiting', title: 'Waiting for your PSP', text: us.running ? 'GBAdhoc Link is listening on USB. On the PSP:' : 'GBAdhoc Link starts by itself when the PSP is plugged in this way. On the PSP:', act: us.running ? 'stop' : 'start', how: true };
    return { key: 'off', tone: '', pill: 'Off', title: 'USB link off', text: 'A PSP on a USB cable can play online through this PC instead of its Wi-Fi. Start the link, then on the PSP:', act: 'start', how: true };
  }
  const fmtMs = (us) => !us ? '—' : us < 10000 ? (us / 1000).toFixed(1) : String(Math.round(us / 1000));
  const fmtKB = (v) => !v ? '0' : v < 10 ? v.toFixed(1) : String(Math.round(v));
  const fmtN = (n) => Math.round(n || 0).toLocaleString('en-US');
  const fmtBytes = (b) => !b ? 'nothing yet' : b < 1e6 ? `${Math.max(1, Math.round(b / 1e3))} kB in all` : `${(b / 1e6).toFixed(1)} MB in all`;
  // the live numbers, by their data-u name: what desktop.js writes once a second
  function usbFields(us) {
    us = us || {};
    const live = us.running && (us.state === 'linked' || us.state === 'cable');
    const speed = us.speed === 'high' ? 'high speed' : us.speed === 'full' ? 'full speed' : '';
    return {
      rtt: live ? fmtMs(us.rttUs) : '—',
      rttsub: live && us.rttBestUs ? `best ${fmtMs(us.rttBestUs)} ms${speed ? ' · ' + speed : ''}` : speed || 'PSP ⇄ this PC',
      up: live ? fmtKB(us.upKBs) : '—', upsub: live ? fmtBytes(us.upBytes) : 'PSP → network',
      down: live ? fmtKB(us.downKBs) : '—', downsub: live ? fmtBytes(us.downBytes) : 'network → PSP',
      dgup: live ? fmtN(us.dgUp) : '—', dgdown: live ? fmtN(us.dgDown) : '—',
      dgsub: live ? `${us.sockets || 0} ${us.sockets === 1 ? 'socket' : 'sockets'}${us.dgFail ? ' · ' + fmtN(us.dgFail) + ' not sent' : ''}${us.bad ? ' · ' + fmtN(us.bad) + ' bad' : ''}` : 'sent · received',
      since: us.state === 'linked' && us.linkedS ? fmtDur(us.linkedS) : ''
    };
  }
  // The route, drawn: PSP — cable — this PC — network.  Each leg lights as it comes up
  // (cable: the first; linked: both, with the traffic moving).
  function routeSVG(d) {
    const cable = d.key === 'cable' || d.key === 'linked', net = d.key === 'linked';
    return `<svg class="uroute u-${d.key}" viewBox="0 0 196 34" aria-hidden="true">
      <g class="node"><rect x="1.5" y="9.5" width="30" height="15" rx="7.5"/><rect x="11" y="13" width="11" height="8" rx="1"/><circle cx="6.5" cy="17" r="1.6"/><circle cx="26.5" cy="17" r="1.6"/></g>
      <path class="leg ${cable ? 'on' : ''}" d="M35 17H80"/>${cable ? '<path class="flow" d="M35 17H80"/>' : ''}
      <g class="node"><rect x="84.5" y="6.5" width="27" height="18" rx="2.5"/><path d="M92 28.5h12M98 24.5v4"/></g>
      <path class="leg ${net ? 'on' : ''}" d="M116 17H158"/>${net ? '<path class="flow rev" d="M116 17H158"/>' : ''}
      <g class="node"><circle cx="177" cy="17" r="13"/><path d="M164 17h26M177 4c5 4 5 22 0 26M177 4c-5 4-5 22 0 26"/></g></svg>`;
  }
  function usbHow() { return `<ol class="uhow">${USB_HOW.map((s, i) => `<li><i>${i + 1}</i><span>${s}</span></li>`).join('')}</ol>`; }
  // what decides the section's shape (anything else is a number written in place)
  function usbKey(us, ctx) {
    const d = usbDescribe(us, ctx), dev = (us && us.dev) || {}, plan = (ctx && ctx.plan) || null;
    return [d.key, d.title, d.act, !!(us && us.running), !!(us && us.auto), dev.link, dev.storage, usbDriverOk(us, plan), plan ? (plan.packages || []).join() : '?', !!(ctx && ctx.hosting), !!(ctx && ctx.logOpen), !!(ctx && ctx.busy)].join('|');
  }
  function usbLogHTML(us) {
    const log = (us && us.log) || [];
    if (!log.length) return '<div class="olog empty">Nothing yet.</div>';
    return `<div class="olog">${log.slice().reverse().map(l => `<div><span class="mono">${esc(l.t)}</span>${esc(l.text)}</div>`).join('')}</div>`;
  }
  function usbHTML(us, ctx) {
    ctx = ctx || {}; us = us || {};
    const d = usbDescribe(us, ctx), f = usbFields(us), plan = ctx.plan || null, dev = us.dev || {};
    const live = d.key === 'linked' || d.key === 'cable';
    const btn = d.act === 'install' ? `<button class="b primary" data-usb="install" ${ctx.busy ? 'disabled' : ''}>Install driver…</button>`
      : d.act === 'stop' ? `<button class="b" data-usb="stop" ${ctx.busy ? 'disabled' : ''}>Stop</button>`
      : d.act === 'start' ? `<button class="b ${d.key === 'off' ? 'primary' : ''}" data-usb="start" ${ctx.busy ? 'disabled' : ''}>${d.key === 'off' ? 'Start' : 'Start now'}</button>` : '';
    const stat = (k, label, unit, sub) => `<div class="ustat"><small>${label}</small><b><span data-u="${k}">${esc(f[k])}</span>${unit ? `<i>${unit}</i>` : ''}</b><span class="s" data-u="${k}sub">${esc(f[k + 'sub'])}</span></div>`;
    const readout = live ? `<div class="uread u-${d.key}">
        ${stat('rtt', 'Cable round trip', 'ms')}
        ${stat('up', 'Up', 'kB/s')}
        ${stat('down', 'Down', 'kB/s')}
        <div class="ustat"><small>Datagrams</small><b class="dg"><span data-u="dgup">${esc(f.dgup)}</span><i>↑</i><span data-u="dgdown">${esc(f.dgdown)}</span><i>↓</i></b><span class="s" data-u="dgsub">${esc(f.dgsub)}</span></div></div>` : '';
    const host = d.key === 'linked' && ctx.hosting ? `<div class="srow unote"><div class="t"><b>This PC also hosts a room</b><small class="p">Your USB PSP joins it like a PSP on this Wi-Fi: with the <b style="display:inline">LAN invite</b> above. Between your PSP and this room, nothing leaves this PC.</small></div></div>` : '';
    const drvOk = usbDriverOk(us, plan), pk = (plan && plan.packages) || [];
    const drv = `<div class="srow"><div class="t"><b>Driver</b><small class="p">${drvOk
        ? `WinUSB, for the PSP in USB (via PC) mode only (USB ID 054C:01CF)${pk.length ? ' · ' + esc(pk.join(', ')) : ''}.`
        : 'Windows needs it once for the PSP in USB (via PC) mode (USB ID 054C:01CF). Installed here in one click, as Zadig does; the memory-stick mode and other devices keep their drivers. Windows 8 or later.'}</small></div>
        <span class="pill ${drvOk ? 'ok' : ''}">${drvOk ? 'Installed' : plan ? 'Not installed' : '…'}</span>
        ${d.act === 'install' || d.key === 'oldwin' ? '' : `<button class="b sm" data-usb="${drvOk ? 'uninstall' : 'install'}" ${ctx.busy ? 'disabled' : ''}>${drvOk ? 'Uninstall…' : 'Install…'}</button>`}</div>`;
    return `<div class="sec usbsec u-${d.key}" data-key="${esc(usbKey(us, ctx))}">
      <div class="uhd"><h3>PSP over USB</h3><span class="pill ${d.tone === 'ok' ? 'ok' : d.tone === 'warn' || d.tone === 'bad' ? d.tone : ''}" data-u="pill">${esc(d.pill)}${f.since ? ' · ' + esc(f.since) : ''}</span></div>
      <div class="ustate"><i class="lamp ${d.tone || 'idle'}"></i><div class="t"><b>${esc(d.title)}</b><small class="p">${esc(d.text)}</small>${d.how ? usbHow() : ''}</div>${routeSVG(d)}${btn}</div>
      ${readout}${host}${drv}
      <div class="srow"><div class="t"><b>Start by itself</b><small class="p">When Windows reports the PSP in USB (via PC) mode, the link starts. Only that device is opened; nothing else on USB is touched.</small></div><span class="tog ${us.auto ? 'on' : ''}" data-usb="auto" role="switch" aria-checked="${us.auto ? 'true' : 'false'}"></span></div>
      <div class="srow"><div class="t"><b>Closing the window</b><small class="p">While the link runs, GBAdhoc XMB stays in the notification area and your PSP stays online. Quit from its icon there to stop.</small></div></div>
      <details class="ulogbox" ${ctx.logOpen ? 'open' : ''}><summary><h3>Link log</h3></summary><div data-u="log">${usbLogHTML(us)}</div></details></div>`;
  }

  root.ONLINE = { FAQ, describe, shareText, bestCode, publicAddr, html, statusHTML, parts, tiles, logHTML, checkHTML, roomsHTML, codesHTML, conflictHTML, NO_FILES, SHARED,
    usbDescribe, usbHTML, usbFields, usbKey, usbLogHTML, usbDriverOk, usbPresent };
})(typeof window !== 'undefined' ? window : globalThis);
