/* GBAdhoc XMB — the desktop app (Windows). Design A's desktop.js, wired to the real PSP,
   network and entry writer through model.js and the native host. */
(function () {
  'use strict';
  const X = window.XMB; X.injectPreviewCSS();
  const FIT_HINT = {
    side: 'The whole box art on the left, the title beside it, over the art blurred.',
    tile: 'The box art as large as it fits, over a blurred, darkened copy of the hero (or of itself).',
    smart: 'Box art filling the icon, kept on its title band (top, or bottom when the logo sits there).',
    stretch: 'Box art widened 1.3× so less is cropped, kept on its title band.',
    fit: 'Box art fitted on a transparent icon; the XMB shows at the sides.'
  };
  // composed icons arrive after the first paint: each card takes its own (fading in), and the
  // open game's panel redraws the preview it was still waiting for. Never the whole page.
  X.onIcon = (g) => { const c = lib && lib.cards.get(g.id); if (c) updateCard(g, c); };
  X.onComposed = () => { refreshPending(); };
  const H = window.HOST;
  const esc = s => String(s == null ? '' : s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/"/g, '&quot;');
  const $ = (id) => document.getElementById(id);
  const win = $('win');
  const ui = { view: 'lib', filter: 'all', q: '', sel: new Set(), open: null, scanning: true, scanMsg: '', scanP: 0, scanFile: '' };
  const prefs = X.prefs;
  let onSt = null, onCheck = null, onTimer = null; // the Online tab (below)
  let hello = null, netInfo = null, cacheInfo = null, cardDirs = [], queueState = null, lastDevice = null;

  // ---------- motion ----------
  // One easing curve (--ease), 180 to 280 ms. Changing section, opening a game and dark <-> light
  // go through the View Transitions API (WebView2 has it); without it the new content fades and
  // slides in on its own. Nothing waits for an animation: the change is made at once, the
  // overlay takes no pointer events (app.css), and a new change simply ends the one running.
  //   page   another section            fade   the same section, other content
  //   insp   a game opens or closes     swap   another game in the open panel
  //   theme  dark <-> light, or another theme
  const root = document.documentElement;
  const calmMQ = window.matchMedia('(prefers-reduced-motion: reduce)');
  if (/[?&]motion=off/.test(location.search)) root.dataset.motion = 'off';
  const calm = () => calmMQ.matches || root.dataset.motion === 'off';
  const anyDialog = () => win.querySelector('.ovl:not(.out)');
  let vtSeq = 0;   // (state is changed by the caller at once; `change` only redraws)
  // Returns a promise that is done once `change` has run (at once, or a frame later inside a
  // view transition): code that must see the new page waits for it.
  function transit(kind, change) {
    if (calm() || anyDialog() || document.hidden) { change(); return Promise.resolve(); }
    if (!document.startViewTransition) {
      change();
      const m = $('main'); m.classList.remove('vt-fallback'); void m.offsetWidth; m.classList.add('vt-fallback');
      return Promise.resolve();
    }
    const seq = ++vtSeq; root.dataset.vt = kind;
    X.composeHold(340);   // no icon is composed while the page is in motion
    let t, ran = false;
    const once = () => { if (!ran) { ran = true; change(); } };
    try { t = document.startViewTransition(once); } catch (e) { delete root.dataset.vt; once(); return Promise.resolve(); }
    t.ready.catch(() => {});
    t.finished.catch(() => {}).then(() => { if (seq === vtSeq) delete root.dataset.vt; });
    return t.updateCallbackDone.catch((e) => { console.error(e); }).then(once);
  }

  // ---------- window size: a big (maximised) window zooms the UI a little, then reflows ----------
  // 1.0 up to 1480x920 CSS px, then with the smaller of the two ratios, in 5 % steps, at most
  // 1.3 (a 2560x1440 monitor at 100 %). Windows' own scaling (125 %, 150 %) is already in the
  // CSS px, so a scaled monitor zooms less. The window's size is set in zoomed px so it fills.
  let started = false;   // (set once the page's own state below exists: fitWindow runs before it)
  function fitWindow() {
    const w = window.innerWidth, h = window.innerHeight;
    const z = Math.min(1.3, Math.max(1, Math.floor(Math.min(w / 1480, h / 920) * 20) / 20));
    win.style.zoom = z === 1 ? '' : String(z);
    win.style.width = z === 1 ? '' : (w / z) + 'px';
    win.style.height = z === 1 ? '' : (h / z) + 'px';
    win.dataset.zoom = String(z);
    // one device pixel in CSS px, for pictures that must never be drawn above their own size
    const dpr = window.devicePixelRatio || 1;
    win.style.setProperty('--dev-px', (1 / (z * dpr)).toFixed(5));
    // the scale a card's icon is composed at: the widest a card's picture gets in this window
    // (beside the open panel, or without it), in device pixels, over the icon's 144
    const tile = (gw) => { const cols = Math.max(1, Math.floor((gw + 14) / 230)); return (gw - 14 * (cols - 1)) / cols; };
    const full = w / z - 236 - 52, side = full - 372;
    const k = Math.min(6, Math.max(2, Math.ceil(Math.max(tile(full), side > 216 ? tile(side) : 0) * z * dpr / 144 - 0.02)));
    if (k !== X.iconScale) { X.iconScale = k; if (started && lib) render(); }
  }
  fitWindow();
  let fitTimer = 0;
  window.addEventListener('resize', () => { clearTimeout(fitTimer); fitTimer = setTimeout(fitWindow, 120); });

  // ---------- banners ----------
  function banners() {
    const b = [];
    const sc = X.scenario;
    if (sc.pspDisconnected && lastDevice) b.push(`<div class="banner bad"><b>PSP disconnected.</b> ${esc(lastDevice.where)} is gone. Reconnect the PSP in USB mode (Settings › USB connection) and it will be picked up again; nothing is half-written.<span class="sp"></span><button class="b sm" data-act="retry">Look again</button></div>`);
    else if (!sc.pspDisconnected && sc.noInstall) b.push(`<div class="banner bad"><b>GBAdhoc is not on this ${esc(X.storage.label)}.</b> Entries open GBAdhoc, so install it in PSP/GAME, or in a category folder one level down (PSP/GAME/CAT_Emulators/GBAdhoc), first, then rescan.<span class="sp"></span><button class="b sm" data-act="rescan">Rescan</button></div>`);
    if (sc.offline) b.push(`<div class="banner warn"><b>Offline.</b> Entries can still be made with GBAdhoc's own art or your own pictures; box art and hero art cannot be fetched until you are back online.</div>`);
    else if (sc.rateLimited) b.push(`<div class="banner warn"><b>GitHub is rate-limiting this PC.</b> Art already downloaded still works${sc.rateReset ? '; new lookups resume at ' + esc(sc.rateReset) : ''}.</div>`);
    if (!sc.pspDisconnected && X.freeMB() * 1024 < X.ENTRY_KB) b.push(`<div class="banner bad"><b>${esc(X.storage.label)} is full.</b> An entry needs about ${X.ENTRY_KB} KB. Free some space on ${esc(X.where())} and the Make buttons come back.</div>`);
    if (queueState && queueState.paused && !running) {
      const left = queueState.ids.length - queueState.at;
      if (connected() && !queueHere())
        b.push(`<div class="banner warn"><b>A queue was interrupted on another PSP</b>${queueState.where ? ' (' + esc(queueState.where) + ')' : ''}. ${left} ${left === 1 ? 'entry is' : 'entries are'} left there. Connect that PSP to resume it; nothing of it is written to this one.<span class="sp"></span><button class="b sm" data-act="forget">Forget it</button></div>`);
      else
        b.push(`<div class="banner warn"><b>A queue was interrupted.</b> ${left} ${left === 1 ? 'entry is' : 'entries are'} left, starting with "${esc(queueState.next || '')}". Nothing was half-written.<span class="sp"></span><button class="b sm" data-act="resume" ${connected() ? '' : 'disabled'}>Resume</button><button class="b sm" data-act="forget">Forget it</button></div>`);
    }
    $('banners').innerHTML = b.join('');
    const r = $('banners').querySelector('[data-act=retry]'); if (r) r.addEventListener('click', async () => { const d = await X.refreshDevice().catch(() => null); if (!d) { const list = await H.call('devices'); if (X.pickDevice(list)) { scan(); return; } toast('Still no PSP on USB. Check the cable and that the PSP is in USB mode.', 'warn'); } else scan(); });
    const rs = $('banners').querySelector('[data-act=rescan]'); if (rs) rs.addEventListener('click', () => scan());
    const re = $('banners').querySelector('[data-act=resume]'); if (re) re.addEventListener('click', () => resumeQueue());
    const fo = $('banners').querySelector('[data-act=forget]'); if (fo) fo.addEventListener('click', () => { queueState = null; saveQueue(); render(); });
  }
  function connected() { return !X.scenario.pspDisconnected; }
  // the interrupted queue is this PSP's: the storage shown has the id the queue was started on
  // (a queue saved by an older version has none: it goes by the drive, as it did)
  function queueHere() { return !!queueState && (queueState.uid ? queueState.uid === X.storage.uid : queueState.dev === X.storage.id); }
  function canWrite() { return connected() && !X.scenario.noInstall && X.freeMB() * 1024 >= X.ENTRY_KB; }

  function windowTitle() {
    const s = X.storage;
    H.call('title', { text: connected() ? `GBAdhoc XMB · ${s.label} on ${X.where()}` : 'GBAdhoc XMB · No PSP' }).catch(() => {});
  }

  // ---------- rail ----------
  function renderRail() {
    const free = X.freeMB(); const s = X.storage; const used = s.totalMB - free;
    $('dev').className = 'dev' + (connected() || O.usbPresent(usbSt) ? '' : ' off');
    const others = X.devices.filter(d => d.psp || d.install);
    const labNote = X.labs.length ? `<div class="f lab" title="A Lab console's Memory Stick (it has a GBALAB folder): GBAdhoc XMB never reads or writes it">${X.labs.map(l => esc(l.letter || 'A card')).join(', ')} · Lab console (ignored)</div>` : '';
    const pick = others.length > 1 ? `<div class="pick">${others.map(d => `<span class="${X.sameDevice(d, s) ? 'on' : ''}" data-dev="${esc(d.id)}" title="${esc((d.product || '') + (d.installTitle ? ' · ' + d.installTitle : ' · no GBAdhoc') + (X.sameDevice(d, s) ? ' · shown now' : ' · click to work on this one'))}">${esc(d.letter || d.id)} ${d.kind === 'ef0' ? 'internal' : 'stick'}</span>`).join('')}</div>` : '';
    const usbDev = !connected() && O.usbPresent(usbSt);
    $('dev').classList.toggle('usb', !!usbDev);
    const devHTML = usbDev
      ? `<div class="h"><i></i>PSP on USB (via PC)</div><div class="l">${usbSt.state === 'linked' ? 'Online through this PC' : usbSt.state === 'cable' ? 'Connected for online play' : 'Online play mode'}</div><div class="f"><span>Games and art: the XMB's USB mode</span></div>`
      : connected()
      ? `<div class="h"><i></i>${esc(s.model)} on ${esc(X.where())}</div><div class="l">${esc(s.label)} · ${s.installTitle ? esc(s.installTitle) : 'no GBAdhoc'}</div><div class="meter"><b class="${free * 1024 < X.ENTRY_KB ? 'full' : ''}" style="width:${s.totalMB ? Math.min(100, used / s.totalMB * 100) : 0}%"></b></div><div class="f ${free * 1024 < X.ENTRY_KB ? 'bad' : ''}"><span>${X.fmtMB(free)} free</span><span>${X.fmtMB(s.totalMB)}</span></div>${pick}${labNote}`
      : `<div class="h"><i></i>${lastDevice ? 'No PSP' : 'No PSP yet'}</div><div class="l">Waiting for a PSP in USB mode…</div>${lastDevice ? `<div class="f"><span>Last seen: ${esc(lastDevice.where)}, ${esc(lastDevice.model)}</span></div>` : ''}${labNote}`;
    const dev = $('dev');
    if (dev.dataset.h !== devHTML) {
      dev.innerHTML = devHTML; dev.dataset.h = devHTML;
      dev.querySelectorAll('[data-dev]').forEach(sp => sp.addEventListener('click', () => {
        const d = X.devices.find(x => x.id === sp.dataset.dev);
        if (!d || X.sameDevice(d, s) || running) { if (running) toast('The queue is writing to the PSP shown; switch when it is done', 'warn'); return; }
        prefs.device = d.id; prefs.deviceUid = d.uid || ''; X.storage.id = ''; X.storage.uid = ''; X.savePrefs(); scan();
      }));
    }
    const attnKeys = ['unknown', 'moved', 'noart', 'missing'];
    const counts = { lib: X.games.filter(g => !g.orphan).length, xmb: X.games.filter(g => g.entry).length, attn: X.games.filter(g => attnKeys.includes(X.status(g).key)).length };
    const nav = $('nav');
    if (!nav.firstChild) {
      const item = (v, label, n) => `<a data-v="${v}"${v === 'online' ? ' id="nav-online"' : ''}>${NAV_ICON[v]}${label}${n ? `<span class="n" data-n="${v}"></span>` : ''}</a>`;
      nav.innerHTML = `<div class="cap">Games</div>${item('lib', 'Library', 1)}${item('xmb', 'In the XMB', 1)}${item('attn', 'Needs attention', 1)}<div class="cap">App</div>${item('art', 'Art sources')}${item('online', 'Online')}${item('settings', 'Settings')}`;
      nav.addEventListener('click', (e) => { const a = e.target.closest('a[data-v]'); if (a) go(a.dataset.v); });
    }
    nav.querySelectorAll('a[data-v]').forEach(a => {
      a.classList.toggle('on', a.dataset.v === ui.view);
      const n = a.querySelector('[data-n]'); if (n && n.textContent !== String(counts[n.dataset.n])) n.textContent = counts[n.dataset.n];
    });
    const on = $('nav-online'), live = on.querySelector('.live'), hosting = !!(onSt && onSt.running) || !!(usbSt && usbSt.state === 'linked');
    if (hosting && !live) on.insertAdjacentHTML('beforeend', '<span class="n live">Live</span>'); else if (!hosting && live) live.remove();
  }
  const NAV_ICON = {
    lib: '<svg viewBox="0 0 18 18"><rect x="2.5" y="2.5" width="5.5" height="5.5" rx="1"/><rect x="10" y="2.5" width="5.5" height="5.5" rx="1"/><rect x="2.5" y="10" width="5.5" height="5.5" rx="1"/><rect x="10" y="10" width="5.5" height="5.5" rx="1"/></svg>',
    xmb: '<svg viewBox="0 0 18 18"><rect x="2.5" y="3.5" width="13" height="11" rx="2"/><path d="M6 9.2l2.1 2.1L12 7.2"/></svg>',
    attn: '<svg viewBox="0 0 18 18"><path d="M9 2.8l6.6 11.6H2.4z"/><path d="M9 7.4v3.2M9 12.4v.2"/></svg>',
    art: '<svg viewBox="0 0 18 18"><rect x="2.5" y="3.5" width="13" height="11" rx="2"/><circle cx="6.4" cy="7.2" r="1.2"/><path d="M3 13l4-3.6 2.6 2.2 2.4-2 3 2.8"/></svg>',
    online: '<svg viewBox="0 0 18 18"><circle cx="9" cy="9" r="6.5"/><path d="M2.5 9h13M9 2.5c2.2 2 2.2 11 0 13M9 2.5c-2.2 2-2.2 11 0 13"/></svg>',
    settings: '<svg viewBox="0 0 18 18"><path d="M3 5.5h7M13.5 5.5H15M3 12.5h1.5M8 12.5h7"/><circle cx="11.7" cy="5.5" r="1.8"/><circle cx="6.2" cy="12.5" r="1.8"/></svg>'
  };
  // another section: never a hard cut
  function go(v) {
    if (v === ui.view) { if (ui.filter !== 'all') { ui.filter = 'all'; render(); } return; }
    ui.view = v; ui.filter = 'all'; transit('page', render);
    if (v === 'art') refreshNet(); if (v === 'settings') refreshSettings(); if (v === 'online') { pollOnline(); refreshUsbPlan(); }
  }

  // ---------- main ----------
  const ATTN = ['unknown', 'moved', 'noart', 'missing'];
  const FILTERS = {
    lib: [['all', 'All', g => !g.orphan], ['new', 'Not in XMB', g => !g.entry && !g.orphan], ['inxmb', 'In XMB', g => !!g.entry && !g.orphan], ['noart', 'No art', g => X.status(g).key === 'noart'], ['unk', 'Not recognised', g => !g.recognised && !g.orphan]],
    xmb: [['all', 'All entries', g => !!g.entry], ['moved', 'Moved', g => g.entry && (g.entry.romMoved || g.entry.gbMoved) && !g.orphan], ['missing', 'ROM missing', g => !!g.orphan]],
    attn: [['all', 'All', g => ATTN.includes(X.status(g).key)], ['noart', 'No art', g => X.status(g).key === 'noart'], ['moved', 'Moved', g => X.status(g).key === 'moved' || X.status(g).key === 'missing'], ['unk', 'Not recognised', g => X.status(g).key === 'unknown']]
  };
  function visible() {
    const fs = FILTERS[ui.view] || FILTERS.lib; const f = fs.find(x => x[0] === ui.filter) || fs[0];
    return X.games.filter(f[2]).filter(g => !ui.q || (X.state[g.id].title + ' ' + g.file).toLowerCase().includes(ui.q.toLowerCase()));
  }
  const isLib = () => ui.view === 'lib' || ui.view === 'xmb' || ui.view === 'attn';
  function render() {
    banners(); renderRail(); statusbar();
    document.body.classList.toggle('light', win.dataset.theme === 'light');
    const m = $('main');
    m.classList.toggle('paged', ui.view === 'online' || (!ui.scanning && (ui.view === 'settings' || ui.view === 'art')));
    if (ui.view === 'online' || ui.scanning || !isLib() || (!connected() && !X.games.length)) lib = null;
    // the print along the foot of the window shows in the main area only on Connect your PSP
    win.classList.toggle('sky', ui.view !== 'online' && !ui.scanning && isLib() && !connected() && !X.games.length);
    if (ui.view === 'online') return renderOnline(m);
    if (ui.scanning) return renderScanning(m);
    if (ui.view === 'settings') return renderSettings(m);
    if (ui.view === 'art') return renderArt(m);
    if (!connected() && !X.games.length) return renderWaiting(m);
    renderLibrary(m);
  }
  // the scanning screen is updated in place, so the loader never starts over
  function renderScanning(m) {
    if (!m.querySelector(':scope > .scanning')) m.innerHTML = '<div class="scanning"><div class="arc"><i></i><i></i><i></i><i></i><i></i></div><div id="sc-msg"></div><div class="f" id="sc-file"></div><div class="pb"><b id="sc-bar"></b></div></div>';
    $('sc-msg').textContent = ui.scanMsg || 'Scanning the Memory Stick…'; $('sc-file').textContent = ui.scanFile || ''; $('sc-bar').style.width = ui.scanP + '%';
  }
  function emptyHTML() {
    if (ui.q) return `<div class="empty"><h3>Nothing here</h3>No game matches "${esc(ui.q)}".</div>`;
    if (!X.games.length) return `<div class="empty"><h3>No ROMs on this ${esc(X.storage.label)}</h3>GBAdhoc's roms folder (${esc(X.storage.gbadhoc)}/roms) is empty. Copy GBA, GB or GBC games there, or add another folder to scan.<br><button class="b" data-act="settings">Folders to scan…</button></div>`;
    return `<div class="empty"><h3>Nothing here</h3>No games match this filter.</div>`;
  }
  function renderWaiting(m) {
    if (m.querySelector(':scope > .waiting')) return;
    m.innerHTML = `<div class="waiting"><i class="moon"></i><div class="psp" role="img" aria-label="A PSP showing GBAdhoc XMB's library"></div><h2>Connect your PSP</h2><p>GBAdhoc XMB finds the PSP by itself, whichever drive letter Windows gives it, on a PSP-1000, 2000, 3000 or a PSP Go.</p>
      <ol><li><b>1</b>Connect the PSP to this PC with a USB cable.</li><li><b>2</b>On the PSP, open Settings › USB connection.</li><li><b>3</b>Your games appear here.</li></ol></div>`;
  }

  // ---------- the library: tools, the Home banner, the grid ----------
  // Built once per visit and then updated in place: a card is made once for a game and reused
  // (filters and search only hide and show them), so the list keeps its scroll position, art is
  // never decoded twice, and typing, polling or a finished icon never rebuilds the page. One
  // ring element glides from card to card. Nothing listens to the wheel: scrolling is the
  // browser's own, and icons are not composed while it moves (X.composeHold).
  let lib = null, firstGrid = true, followTimer = 0;
  const TITLES = { lib: 'Library', xmb: 'In the XMB', attn: 'Needs attention' };
  const NUM = ['No', 'One', 'Two', 'Three', 'Four', 'Five', 'Six', 'Seven', 'Eight', 'Nine', 'Ten', 'Eleven', 'Twelve', 'Thirteen', 'Fourteen', 'Fifteen', 'Sixteen', 'Seventeen', 'Eighteen', 'Nineteen', 'Twenty'];
  const num = (n, lower) => { const w = n <= 20 ? NUM[n] : String(n); return lower ? w.toLowerCase() : w; };
  // Home: what is on the PSP, in a sentence (Woodblock shows it over the print; app.css hides it elsewhere)
  function bannerHTML() {
    if (ui.view !== 'lib' || ui.filter !== 'all' || ui.q || ui.open || !connected()) return '';
    const real = X.games.filter(g => !g.orphan); if (!real.length) return '';
    const inx = real.filter(g => g.entry).length, left = real.length - inx;
    const noart = real.filter(g => X.status(g).key === 'noart').length, unk = real.filter(g => X.status(g).key === 'unknown').length;
    const h = `${num(real.length)} ${real.length === 1 ? 'game' : 'games'}, ${inx === 0 ? 'none in the XMB yet' : inx === real.length ? 'all in the XMB' : num(inx, true) + ' already in the XMB'}.`;
    const p = [];
    if (left) p.push(`${num(left)} more ${left === 1 ? 'is' : 'are'} ready to make.`); else p.push('Every game on this PSP has its own place in the XMB.');
    if (noart) p.push(`${num(noart)} ${noart === 1 ? 'has' : 'have'} no art yet and will get a title card.`);
    if (unk) p.push(`${num(unk)} ${unk === 1 ? 'was' : 'were'} not recognised.`);
    return `<div class="hbanner"><i class="moon"></i><i class="wstrip"></i><span class="eyebrow">${esc(X.storage.model)} · connected over USB</span><h2>${h}</h2><p>${p.join(' ')}</p></div>`;
  }
  function metaHTML(g) {
    const st = X.status(g), s = X.state[g.id];
    const meta = g.orphan ? `${g.system} · entry ${esc(g.entry.folder)}` : `${g.system} · ${esc(g.folder)} · ${g.size >= 1 ? Math.round(g.size * 10) / 10 + ' MB' : Math.max(1, Math.round(g.size * 1024)) + ' KB'}`;
    return `<h3>${esc(s.title)}</h3><div class="f">${meta}</div>
      <div class="s"><span class="sys">${g.system}</span>${g.orphan ? (g.twin ? `<span class="no">Same ROM as ${esc(g.twin)}</span>` : '<span class="no">ROM not on the stick</span>') : g.recognised ? `${g.save ? '<span class="ok">Save</span>' : '<span>No save</span>'}` : '<span class="no">No No-Intro match</span>'}<span class="badge ${st.tone} k-${st.key}">${esc(st.label)}</span></div>`;
  }
  function mountLibrary(m) {
    m.innerHTML = `<div class="tools"><h1></h1>
      <label class="search"><svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5"><circle cx="11" cy="11" r="7"/><path d="m20 20-4-4"/></svg><input id="q" placeholder="Search titles and files"></label>
      <div class="chips"></div><span class="grow"></span>
      <button class="b" id="getall"></button><button class="b primary" id="makeall"></button></div>
      <div class="content"><div class="grid-wrap" id="gw"><div id="hb"></div><div class="grid" id="grid"><i class="gring"></i></div></div><div id="insp"></div></div>`;
    const q = (sel) => m.querySelector(sel);
    lib = { tools: q('.tools'), h1: q('h1'), q: q('#q'), chips: q('.chips'), getall: q('#getall'), makeall: q('#makeall'), wrap: q('#gw'), hb: q('#hb'), grid: q('#grid'), ring: q('.gring'),
      cards: new Map(), order: [], vis: new Set(), chipsHTML: '', hbHTML: '', emHTML: '', ringId: null, ringW: 0 };
    lib.q.value = ui.q;
    lib.q.addEventListener('input', () => { ui.q = lib.q.value; render(); });
    lib.chips.addEventListener('click', (e) => { const c = e.target.closest('span[data-f]'); if (c && c.dataset.f !== ui.filter) { ui.filter = c.dataset.f; transit('fade', render); } });
    lib.grid.addEventListener('click', (e) => {
      const c = e.target.closest('.card'); if (!c) return;
      const id = c.dataset.id; ui.keys = false;
      if (e.target.closest('.chk')) { ui.sel.has(id) ? ui.sel.delete(id) : ui.sel.add(id); render(); return; }
      openGame(ui.open === id ? null : id);
    });
    lib.getall.addEventListener('click', () => batch('art'));
    lib.makeall.addEventListener('click', () => batch('make'));
    lib.wrap.addEventListener('scroll', () => X.composeHold(140), { passive: true });
    lib.io = new IntersectionObserver((list) => {
      for (const en of list) {
        const id = en.target.dataset.id;
        if (!lib) return;
        if (!en.isIntersecting) { lib.vis.delete(id); continue; }
        lib.vis.add(id);
        const g = X.games.find(x => x.id === id), c = lib.cards.get(id);
        if (!g || !c) continue;
        // a card's icon is composed when the card first comes near the screen, not before
        if (!c.seen) { c.seen = true; c.el.classList.add('seen'); updateCard(g, c); } else X.iconSoon(g);
      }
    }, { root: lib.wrap, rootMargin: '700px 0px' });
    lib.ro = new ResizeObserver(() => { measureCard(); placeRing(false); });
    lib.ro.observe(lib.grid);
  }
  function newCard(g) {
    const t = document.createElement('template');
    t.innerHTML = `<div class="card" data-id="${esc(g.id)}"><div class="tile"><div class="ic0 pending"></div><span class="chk"></span></div><div class="meta"></div></div>`;
    return { el: t.content.firstElementChild, mh: '', is: '', seen: false };
  }
  // a card's text and its icon, each only when it changed; an icon that was still being
  // composed fades in
  function updateCard(g, c) {
    const mh = metaHTML(g);
    if (c.mh !== mh) { c.el.lastElementChild.innerHTML = mh; c.mh = mh; }
    if (!c.seen) return;
    const is = X.iconSig(g);
    if (c.is === is) return;
    const was = c.el.querySelector('.ic0'), waited = was.classList.contains('pending');
    was.outerHTML = X.iconHTML(g); c.is = X.iconSig(g);
    const now = c.el.querySelector('.ic0');
    if (waited && !now.classList.contains('pending') && now.firstElementChild) now.firstElementChild.classList.add('fresh');
  }
  function renderLibrary(m) {
    if (!lib || !lib.grid.isConnected) mountLibrary(m);
    const fs = FILTERS[ui.view] || FILTERS.lib, list = visible(), nsel = ui.sel.size, L = lib;
    L.h1.textContent = TITLES[ui.view];
    L.tools.classList.toggle('narrow', !!ui.open);
    const chips = fs.map(f => `<span class="${ui.filter === f[0] ? 'on' : ''}" data-f="${f[0]}">${f[1]}<i>${X.games.filter(f[2]).length}</i></span>`).join('');
    if (L.chipsHTML !== chips) { L.chips.innerHTML = chips; L.chipsHTML = chips; }
    if (document.activeElement !== L.q && L.q.value !== ui.q) L.q.value = ui.q;
    L.getall.textContent = nsel ? 'Get art · ' + nsel : 'Get all art'; L.getall.disabled = !connected() || X.scenario.offline || running;
    L.makeall.textContent = nsel ? 'Make ' + nsel + ' entries' : 'Make all entries'; L.makeall.disabled = !canWrite() || running;
    const hb = bannerHTML(); if (L.hbHTML !== hb) { L.hb.innerHTML = hb; L.hbHTML = hb; }

    // one card a game, in the library's order; the ones this view does not show are hidden
    const first = L.cards.size === 0, show = new Set(list.map(g => g.id)), have = new Set();
    let prev = L.ring;
    for (const g of X.games) {
      have.add(g.id);
      let c = L.cards.get(g.id);
      if (!c) { c = newCard(g); L.cards.set(g.id, c); L.io.observe(c.el); }
      updateCard(g, c);
      if (prev.nextElementSibling !== c.el) prev.after(c.el);
      prev = c.el;
      const el = c.el, gone = !show.has(g.id), sel = ui.sel.has(g.id);
      if (el.classList.contains('gone') !== gone) el.classList.toggle('gone', gone);
      if (el.classList.contains('on') !== (ui.open === g.id)) el.classList.toggle('on', ui.open === g.id);
      if (el.classList.contains('sel') !== sel) { el.classList.toggle('sel', sel); el.querySelector('.chk').textContent = sel ? '✓' : ''; }
    }
    for (const [id, c] of L.cards) if (!have.has(id)) { L.io.unobserve(c.el); c.el.remove(); L.cards.delete(id); L.vis.delete(id); }
    L.order = list.map(g => g.id);
    // the cards on screen get their icons first (a new theme asks for all of them again)
    [...L.vis].reverse().forEach(id => { const g = X.games.find(x => x.id === id); if (g) X.iconSoon(g); });
    // the first load only: the first rows come in with a small stagger
    if (first && firstGrid && list.length) {
      firstGrid = false;
      if (!calm()) {
        L.grid.classList.add('stagger');
        list.slice(0, 28).forEach((g, i) => L.cards.get(g.id).el.style.setProperty('--i', i));
        setTimeout(() => { if (lib === L) L.grid.classList.remove('stagger'); }, 1400);
      }
    }
    const em = list.length ? '' : emptyHTML();
    if (L.emHTML !== em) {
      const old = L.wrap.querySelector(':scope > .empty'); if (old) old.remove();
      if (em) { L.wrap.insertAdjacentHTML('beforeend', em); const es = L.wrap.querySelector('.empty [data-act=settings]'); if (es) es.addEventListener('click', () => { go('settings'); }); }
      L.emHTML = em; L.grid.style.display = em ? 'none' : '';
    }
    if (ui.cursor && !show.has(ui.cursor)) ui.cursor = null;
    renderInspector();
    // a game that was just opened stays in view (the grid has fewer columns beside the panel)
    if (ui.open && L.shown !== ui.open) { const c = L.cards.get(ui.open); if (c && !c.el.classList.contains('gone')) c.el.scrollIntoView({ block: 'nearest' }); }
    L.shown = ui.open;
    placeRing(true);
  }
  // the height an off-screen card is given (app.css --card-h): that of a card on screen
  function measureCard() {
    const L = lib; if (!L) return;
    let el = null; for (const id of L.vis) { const c = L.cards.get(id); if (c && !c.el.classList.contains('gone')) { el = c.el; break; } }
    const h = el ? el.offsetHeight : 0;
    if (h && h !== L.cardH) { L.cardH = h; L.grid.style.setProperty('--card-h', h + 'px'); }
  }
  // the ring: on the open game, or where the arrow keys or the gamepad are. It moves on
  // transform alone; it jumps (no glide) when the grid itself was laid out anew.
  function placeRing(glide) {
    const L = lib; if (!L) return;
    const c = (ui.open || ui.keys) && ui.cursor ? L.cards.get(ui.cursor) : null, r = L.ring;
    if (!c || c.el.classList.contains('gone')) { r.classList.remove('show'); L.ringId = null; return; }
    const el = c.el, w = el.offsetWidth, x = el.offsetLeft, y = el.offsetTop;
    const jump = !glide || calm() || !L.ringId || L.ringW !== L.grid.clientWidth;
    if (jump) r.style.transition = 'none';
    r.style.width = w + 'px'; r.style.height = el.offsetHeight + 'px'; r.style.transform = `translate(${x}px,${y}px)`;
    r.classList.add('show');
    if (jump) { void r.offsetWidth; r.style.transition = ''; }
    L.ringId = ui.cursor; L.ringW = L.grid.clientWidth;
  }
  // open a game's panel (null closes it); another game while it is open swaps the panel only
  function openGame(id) {
    const was = ui.open;
    if (id === was) return;
    if (id) ui.cursor = id;
    ui.open = id; transit(!was || !id ? 'insp' : 'swap', render);
  }
  // arrow keys and the gamepad: the ring glides, the list follows with a smooth scroll, and an
  // open panel follows the ring once it rests
  function moveCursor(dx, dy) {
    const L = lib; if (!L || !L.order.length) return false;
    const o = L.order; let i = o.indexOf(ui.cursor);
    if (i < 0) i = 0;
    else {
      const cols = getComputedStyle(L.grid).gridTemplateColumns.split(' ').filter(Boolean).length || 1;
      const n = i + dx + dy * cols;
      if (n < 0 || n >= o.length) return true;
      i = n;
    }
    ui.cursor = o[i]; ui.keys = true;
    placeRing(true);
    L.cards.get(ui.cursor).el.scrollIntoView({ block: 'nearest', behavior: calm() ? 'auto' : 'smooth' });
    if (ui.open) { clearTimeout(followTimer); followTimer = setTimeout(() => { if (ui.open && ui.cursor && ui.open !== ui.cursor) openGame(ui.cursor); }, 160); }
    return true;
  }
  function statusbar() {
    const real = X.games.filter(g => !g.orphan); const rec = real.filter(g => g.recognised).length;
    const net = X.scenario.offline ? 'Offline' : X.scenario.rateLimited ? 'GitHub rate limit' + (X.scenario.rateReset ? ' · resets ' + esc(X.scenario.rateReset) : '') : 'libretro-thumbnails · GBAdhoc-heroart reachable';
    $('statusbar').innerHTML = `${!connected() && !X.games.length ? (O.usbPresent(usbSt) ? '<span>PSP in USB (via PC) mode</span>' : '<span>No PSP connected</span>') : `<span><b>${real.length}</b> ROMs in ${Math.max(1, X.storage.folders.length)} ${X.storage.folders.length > 1 ? 'folders' : 'folder'} · <b>${rec}</b> recognised · <b>${real.length - rec}</b> not</span><span><b>${X.games.filter(g => g.entry).length}</b> entries in the XMB</span>`}<span class="sp"></span>${onSt && onSt.running ? `<span class="onl"><b>Hosting online</b> · ${onSt.rooms.length} ${onSt.rooms.length === 1 ? 'room' : 'rooms'}</span>` : ''}${usbSt && usbSt.running && usbSt.state === 'linked' ? `<span class="onl"><b>PSP online via USB</b>${usbSt.rttUs ? ' · cable ' + O.usbFields(usbSt).rtt + ' ms' : ''}</span>` : ''}<span class="net ${X.scenario.offline ? 'bad' : X.scenario.rateLimited ? 'warn' : 'ok'}">${net}</span><span>${connected() ? esc(X.where()) + ' · ' + X.fmtMB(X.freeMB()) + ' free' : 'No PSP'}</span>`;
  }

  // ---------- inspector ----------
  function romRel(g) { return g.launchRom; }
  function renderInspector() {
    const host = $('insp'); if (!host) return;
    const g = X.games.find(x => x.id === ui.open); if (!g) { host.innerHTML = ''; host.className = ''; return; }
    const s = X.state[g.id];
    host.className = 'insp';
    let note = '';
    if (g.orphan && g.twin) note = `<div class="note bad"><b>A second entry for this game.</b> It starts <b>${esc(g.entry.rom)}</b>, as <b>PSP/GAME/${esc(g.twin)}</b> does, so the XMB shows the game twice. Remove one of the two.</div>`;
    else if (g.orphan) note = `<div class="note bad"><b>This entry's ROM is not on the stick.</b> launch.ini points at <b>${esc(g.entry.rom)}</b>, which is gone. Until it is back, the entry opens GBAdhoc's game list instead. Copy the ROM back and rescan, or remove the entry.</div>`;
    else if (g.entry && g.entry.romMoved) note = `<div class="note bad"><b>This entry's ROM moved.</b> launch.ini points at <b>${esc(g.entry.romWas)}</b>, which is gone; the ROM is now in <b>${esc(g.folder)}</b>. Update the entry to rewrite the path. Until then the entry opens GBAdhoc's game list instead.</div>`;
    else if (g.entry && g.entry.gbMoved) note = `<div class="note bad"><b>GBAdhoc moved.</b> launch.ini points at <b>${esc(g.entry.gbWas)}</b>, which is gone; GBAdhoc is now in <b>${esc(X.storage.gbadhoc)}</b>. Update the entry to rewrite the path. Entries made by this version find GBAdhoc by its folder name until then; older ones do not start.</div>`;
    else if (!g.recognised) note = `<div class="note warn"><b>Not recognised.</b> "${esc(g.file)}" did not match a No-Intro title, so box art and hero art cannot be looked up. Give it a title and use your own picture, or rename the ROM and rescan.</div>`;
    else if (g.hack) note = `<div class="note info"><b>ROM hack</b> of "${esc(g.base)}": it has that game's code but not its No-Intro dump. Hero art is looked up by ROM name in GBAdhoc-heroart; box art may not exist (the base game's is shown as nearest).</div>`;
    else if (g.how === 'fuzzy') note = `<div class="note info"><b>Matched by name</b> to "${esc(g.nointro)}" (${g.confidence}%). If that is the wrong game, rename the ROM to its No-Intro name and rescan.</div>`;
    const sugg = [...new Set([g.shortTitle, g.title, g.file.replace(/\.[^.]+$/, '').replace(/\s*\([^)]*\)/g, '').trim()].filter(Boolean))].filter(t => t !== s.title).slice(0, 3);
    const folder = g.entry ? g.entry.folder : X.folderPlanned(s.title, g);
    const st = X.status(g), pill = { inxmb: 'ok', noart: 'warn', ready: '' }[st.key];
    host.innerHTML = `<div class="sc">
      <div class="hd"><h2>${esc(s.title)}</h2><span class="pill ${pill === undefined ? 'bad' : pill}">${esc(st.label)}</span><span class="x" title="Close">✕</span></div>
      ${note}
      <div class="pvbox"><span class="tag">XMB PREVIEW</span></div>
      <div class="pvcap"><span>Game column, as it will look</span><a id="pv-bg">${s.bg.kind === 'none' ? 'No background' : 'Toggle background'}</a></div>
      <div class="fld"><div class="rowh"><label>Title in the XMB</label><span class="cnt" id="title-cnt">${s.title.length} / 64</span></div><input type="text" id="title" maxlength="64" value="${esc(s.title)}"><div class="hint" id="title-hint">${titleHint(s.title, folder)}</div>${sugg.length ? `<div class="sg">${sugg.map(t => `<span data-t="${esc(t)}">${esc(t)}</span>`).join('')}</div>` : ''}</div>
      <div class="fld"><div class="rowh"><label>Box art</label><span class="lk" data-pick="icon">Change…</span></div>${choiceHTML(g, 'icon')}</div>
      <div class="fld"><div class="rowh"><label>Hero art · PIC1 480×272</label><span class="lk" data-pick="bg">Change…</span></div>${choiceHTML(g, 'bg')}</div>
      <div class="fld fit"><div class="rowh"><label>Icon · ICON0 144×80</label><span class="seg" id="fit">${X.FITS.map(([k, n]) => `<b class="${s.iconFit === k ? 'on' : ''}" data-f="${k}">${n}</b>`).join('')}</span></div><div class="hint">${s.icon.kind === 'entry' ? 'The icon the entry has now. Choose box art to make a new one.' : !X.hasIcon(g) ? 'No art yet: the icon is a title card with the game\'s name. Add box art or a hero to change it.' : FIT_HINT[s.iconFit] || ''}</div></div>
      <div class="fld"><label>What gets written</label><div class="ini">PSP/GAME/${esc(folder)}/
  EBOOT.PBP     launcher, 130 KB
  ICON0.PNG     ${s.icon.kind === 'entry' ? '144×80 · as it is now' : !X.hasIcon(g) ? '144×80 title card (no art yet)' : '144×80 · ' + X.fitName(s.iconFit).toLowerCase()}
  PIC1.PNG      ${s.bg.kind === 'none' ? '(none: XMB wave)' : '480×272 from ' + esc(X.sourceLabel(s.bg))}
  launch.ini    rom = ${esc(romRel(g))}
                gbadhoc = ${esc(X.storage.gbadhoc)}</div><div class="hint">The ROM is never copied. Saves, states and settings stay GBAdhoc's.</div></div>
    </div>
    <div class="acts">
      <button class="b" id="a-fetch" ${!g.recognised || X.scenario.offline || g.orphan ? 'disabled' : ''}>Get art</button>
      <button class="b ${g.entry ? 'primary' : 'ok'}" id="a-make" ${!canWrite() || g.orphan || running ? 'disabled' : ''}>${g.entry ? (g.entry.romMoved || g.entry.gbMoved ? 'Update entry · fix path' : 'Update entry') : 'Make entry'}</button>
      ${g.entry ? `<button class="b danger full" id="a-remove" ${connected() && !running ? '' : 'disabled'}>Remove from the XMB</button>` : ''}
    </div>`;
    host.querySelector('.pvbox').insertBefore(X.xmbPreview(g), host.querySelector('.pvbox .tag'));
    host.querySelector('.x').addEventListener('click', () => openGame(null));
    const ti = host.querySelector('#title');
    ti.addEventListener('input', () => { s.title = ti.value; refreshQuiet(g); });
    host.querySelectorAll('.sg span').forEach(sp => sp.addEventListener('click', () => { s.title = sp.dataset.t; render(); }));
    host.querySelectorAll('#fit b').forEach(b => b.addEventListener('click', () => { s.iconFit = b.dataset.f; if (s.icon.kind === 'entry') s.icon = { kind: 'none' }; render(); }));
    let bgOff = false;
    host.querySelector('#pv-bg').addEventListener('click', () => { if (s.bg.kind === 'none') return; bgOff = !bgOff; host.querySelector('.xmbp-bg').style.opacity = bgOff ? 0 : 1; });
    host.querySelectorAll('[data-pick]').forEach(l => l.addEventListener('click', () => pickerSheet(g, l.dataset.pick)));
    host.querySelectorAll('.choice').forEach(c => c.addEventListener('click', () => pickerSheet(g, c.dataset.which)));
    host.querySelector('#a-fetch').addEventListener('click', () => fetchFlow(g));
    host.querySelector('#a-make').addEventListener('click', () => makeFlow(g));
    const rm = host.querySelector('#a-remove'); if (rm) rm.addEventListener('click', () => removeFlow(g));
  }
  function titleHint(t, folder) { return `PARAM.SFO title; folder PSP/GAME/${esc(folder)}/`; }
  function refreshQuiet(g) {
    const host = $('insp'); const t = X.state[g.id].title;
    const lab = host.querySelector('.xmbp-item.sel .xmbp-label'); if (lab) lab.textContent = t;
    host.querySelector('h2').textContent = t; const c = lib && lib.cards.get(g.id); if (c) { const h3 = c.el.querySelector('h3'); if (h3) h3.textContent = t; c.mh = ''; }
    const n = host.querySelector('#title-cnt'); if (n) n.textContent = t.length + ' / 64';
    const h = host.querySelector('#title-hint'); if (h) h.innerHTML = titleHint(t, g.entry ? g.entry.folder : X.folderPlanned(t, g));
  }
  // the open panel's preview, once the icons it was waiting for are composed (the title field
  // and everything else in the panel is left alone)
  function refreshPending() {
    const host = $('insp'); if (!host || !ui.open || anyDialog()) return;
    const pv = host.querySelector('.pvbox .xmbp'); if (!pv || !pv.querySelector('.ic0.pending')) return;
    const g = X.games.find(x => x.id === ui.open); if (g) pv.replaceWith(X.xmbPreview(g));
  }
  function choiceHTML(g, which) {
    const s = X.state[g.id]; const v = which === 'icon' ? s.icon : s.bg;
    const src = which === 'icon' ? X.iconSrc(g) : X.bgSrc(g);
    const im = which === 'icon' ? (src ? `<div class="im"><div class="ic0"><div class="l ${v.kind === 'entry' ? 'fill' : 'fit'}" style="background-image:url('${src}')"></div></div></div>` : '<div class="im none">None</div>') : (src ? `<div class="im bg" style="background-image:url('${src}')"></div>` : '<div class="im none">None</div>');
    const where = v.kind === 'own' ? `GBAdhoc's ${which === 'icon' ? 'boxart' : 'hero'} folder on the PSP` : v.kind === 'scraped' ? (which === 'icon' ? 'libretro-thumbnails' + (v.conf ? ` · ${v.conf}% match` : '') : 'GBAdhoc-heroart') : v.kind === 'picture' ? 'Your own picture' : v.kind === 'entry' ? 'What the entry on the PSP has now' : which === 'icon' ? (s.fetched ? 'Nothing chosen' : g.recognised ? 'Nothing yet: Get art, or choose a picture' : 'Not recognised: choose a picture') : 'The XMB wave shows behind the column';
    return `<div class="choice" data-which="${which}">${im}<div class="t"><b>${esc(X.sourceLabel(v))}</b><small>${esc(where)}</small></div></div>`;
  }
  // A picture of the owner's (a file on this PC, the PSP's PICTURE folder, the custom folder)
  // chosen for a game is also made GBAdhoc's own art for it: hero/ or boxart/, <ROM stem>.565.
  // One that is there already is replaced only when the owner says so.
  async function ownPicture(g, which, path) {
    if (!prefs.keepArt || !connected() || X.scenario.noInstall || g.orphan || !path) return;
    const what = which === 'icon' ? 'box art' : 'hero art';
    const say = (r) => {
      if (r.written) toast(`It is GBAdhoc's ${what} for this game too`, 'ok');
      else if (r.error) toast(`Used for the entry; it could not be put in GBAdhoc's ${which === 'icon' ? 'boxart' : 'hero'} folder (${r.error})`, 'warn');
      render();
    };
    const r = await X.publishArt(g, which, path, false);
    if (!r.taken || r.written) { say(r); return; }
    dialog({ title: `Replace GBAdhoc's ${what}?`, body: `GBAdhoc already has ${what} for "${esc(X.state[g.id].title)}". Your picture is used for the XMB entry either way. Replace GBAdhoc's too? The picture that is there now is deleted.`,
      buttons: [{ label: "Keep GBAdhoc's", cls: 'primary' }, { label: 'Replace', action: async () => say(await X.publishArt(g, which, path, true)) }] });
  }
  function pickerSheet(g, which) {
    const s = X.state[g.id]; const list = cands(g, which).filter(c => c.kind !== 'fetch');
    const d = dialog({ title: `${which === 'icon' ? 'Box art' : 'Hero art'} for ${s.title}`, sub: which === 'icon' ? "Goes into the 144x80 icon. Art you download or pick also goes into GBAdhoc's boxart folder." : "PIC1, 480x272, fills the screen behind the Game column. Art you download or pick also goes into GBAdhoc's hero folder.", body: '', buttons: [{ label: 'Get art from the internet', action: () => fetchFlow(g).then(() => pickerSheet(g, which)) }, { label: 'Close', cls: 'primary' }] });
    d.el.querySelector('.dlg').classList.add('picker');
    if (X.scenario.offline || !g.recognised) d.el.querySelector('.btns .b').disabled = true;
    const loading = !s.fetched && g.recognised && !X.scenario.offline && !g.orphan;
    const tiles = list.map((c, i) => `<div class="pk ${isCurrent(g, which, c) ? 'on' : ''} ${c.below ? 'below' : ''}" data-i="${i}"><div class="im ${c.kind === 'none' || c.kind === 'own-file' ? 'none' : ''} ${c.cover || which === 'bg' ? 'cover' : ''}" ${c.src ? `style="background-image:url('${c.src}')"` : ''}>${c.kind === 'none' ? 'None' : c.kind === 'own-file' ? 'Browse for a file…' : ''}${c.conf !== undefined ? `<span class="conf ${c.below ? 'below' : c.conf < 80 ? 'low' : ''}">${c.conf}%</span>` : ''}</div><div class="lab">${esc(c.label)}${isCurrent(g, which, c) ? '<span class="cur">IN USE</span>' : ''}</div><div class="meta">${esc(c.meta)}</div></div>`);
    if (loading) tiles.splice(list.findIndex(c => c.kind === 'picture' || c.kind === 'own-file'), 0, `<div class="pk"><div class="im loading"><i></i></div><div class="lab">Looking up…</div><div class="meta">${which === 'icon' ? 'libretro-thumbnails' : 'GBAdhoc-heroart'}</div></div>`);
    d.set(`<div class="grid2">${tiles.join('')}</div>`);
    if (loading) { X.fetchArt(g).then(res => { s.fetched = res; if (d.el.isConnected && !d.el.classList.contains('out')) { d.close(); pickerSheet(g, which); } }); }
    d.el.querySelectorAll('.pk[data-i]').forEach(pk => pk.addEventListener('click', async () => {
      const c = list[+pk.dataset.i];
      if (c.kind === 'own-file') {
        const f = await H.call('pickImage').catch(() => null);
        if (!f) return;
        const v = { kind: 'picture', name: f.name, src: f.url, path: f.path };
        if (which === 'icon') s.icon = v; else s.bg = v;
        d.close(); render(); ownPicture(g, which, f.path); return;
      }
      if (c.kind === 'custom') {
        // checked before use: it must decode (the PC resizes it to 144×80 / 480×272)
        const ok = await new Promise(r => { const im = new Image(); im.onload = () => r(im.naturalWidth >= 16 && im.naturalHeight >= 16); im.onerror = () => r(false); im.src = c.src; });
        if (!ok) { toast(c.name + ' is not a picture this PC can read', 'warn'); return; }
        const v = { kind: 'custom', name: c.name, src: c.src, path: c.path };
        if (which === 'icon') s.icon = v; else s.bg = v; d.close(); render(); ownPicture(g, which, c.path); return;
      }
      const v = c.kind === 'own' ? { kind: 'own', src: c.src, path: c.path } : c.kind === 'none' ? { kind: 'none' } : c.kind === 'entry' ? { kind: 'entry', src: c.src } : c.kind === 'picture' ? { kind: 'picture', name: c.name, src: c.src, path: c.path } : which === 'icon' ? { kind: 'scraped', region: c.region, conf: c.conf, src: c.src, path: c.path } : { kind: 'scraped', src: c.src, path: c.path };
      if (which === 'icon') s.icon = v; else s.bg = v; d.close(); render();
      if (c.kind === 'picture') ownPicture(g, which, c.path);
    }));
  }
  function cands(g, which) {
    const s = X.state[g.id]; const out = [];
    const own = which === 'icon' ? g.ownBoxart : g.ownHero;
    if (own) out.push({ kind: 'own', label: "GBAdhoc's own", meta: which === 'icon' ? 'boxart/' : 'hero/', src: own, path: which === 'icon' ? g.ownBoxartPath : g.ownHeroPath });
    if (g.entry && (which === 'icon' ? g.entry.iconUrl : g.entry.picUrl)) out.push({ kind: 'entry', label: 'In the XMB now', meta: 'PSP/GAME/' + g.entry.folder, src: which === 'icon' ? g.entry.iconUrl : g.entry.picUrl, cover: true });
    const f = s.fetched;
    if (f) {
      if (which === 'icon') f.box.forEach(c => out.push({ kind: 'scraped', label: c.region, meta: c.below ? 'below the match line' : 'libretro-thumbnails', conf: c.conf, below: c.below, src: c.src, path: c.path, region: c.region }));
      else if (f.hero) out.push({ kind: 'scraped', label: 'GBAdhoc-heroart', meta: f.hero.name + '.png', src: f.hero.src, path: f.hero.path });
    } else if (g.recognised) out.push({ kind: 'fetch', label: 'Internet', meta: X.scenario.offline ? 'offline' : 'look it up' });
    // the custom folder (the PSP app's, PSP/GAME/GBAdhocXMB/custom or in a category): this game's own file first, then the rest
    const stem = (g.stem || '').toLowerCase(), mine = (c) => { const n = c.name.toLowerCase(); return n.startsWith(stem) && (which === 'bg' ? /^\.bg\.[a-z]+$/ : /^\.[a-z]+$/).test(n.slice(stem.length)); };
    X.customs.filter(mine).concat(X.customs.filter(c => !mine(c))).forEach(c => out.push({ kind: 'custom', label: c.name, meta: mine(c) ? 'custom · matches the ROM' : 'custom folder', src: c.src, name: c.name, path: c.path, cover: which === 'bg' }));
    X.pictures.forEach(p => out.push({ kind: 'picture', label: p.name, meta: 'Pictures on the PSP', src: p.src, name: p.name, path: p.path, cover: true }));
    if (s.icon.kind === 'picture' && which === 'icon' && !X.pictures.some(p => p.name === s.icon.name)) out.push({ kind: 'picture', label: s.icon.name, meta: 'Your own picture', src: s.icon.src, name: s.icon.name, path: s.icon.path, cover: true });
    if (s.bg.kind === 'picture' && which === 'bg' && !X.pictures.some(p => p.name === s.bg.name)) out.push({ kind: 'picture', label: s.bg.name, meta: 'Your own picture', src: s.bg.src, name: s.bg.name, path: s.bg.path, cover: true });
    out.push({ kind: 'own-file', label: 'Browse…', meta: 'PNG, JPEG, BMP on this PC' });
    out.push({ kind: 'none', label: 'None', meta: which === 'icon' ? (s.bg.kind !== 'none' ? 'hero alone as icon' : 'title card as icon') : 'XMB wave' });
    return out;
  }
  function isCurrent(g, which, c) { const v = which === 'icon' ? X.state[g.id].icon : X.state[g.id].bg; if (c.kind !== v.kind) return false; if (c.kind === 'picture' || c.kind === 'custom') return c.name === v.name; if (c.kind === 'scraped' && which === 'icon') return c.src === v.src; return true; }

  // ---------- dialogs ----------
  function dialog(opts) {
    const o = document.createElement('div'); o.className = 'ovl';
    o.innerHTML = `<div class="dlg ${opts.cls || ''}"><h3>${esc(opts.title)}</h3>${opts.sub ? `<div class="sub">${esc(opts.sub)}</div>` : ''}<div class="bd">${opts.body || ''}</div><div class="btns">${(opts.buttons || []).map((b, i) => `<button class="b ${b.cls || ''}" data-i="${i}">${esc(b.label)}</button>`).join('')}</div></div>`;
    win.appendChild(o);
    o.querySelectorAll('.btns .b').forEach(b => b.addEventListener('click', () => { shut(o); const a = opts.buttons[+b.dataset.i]; a.action && a.action(); }));
    o.addEventListener('click', (e) => { if (e.target === o && opts.dismiss !== false) shut(o); });
    return { el: o, close: () => shut(o), set: (html) => { o.querySelector('.bd').innerHTML = html; }, setButtons: (btns) => { opts.buttons = btns; o.querySelector('.btns').innerHTML = btns.map((b, i) => `<button class="b ${b.cls || ''}" data-i="${i}">${esc(b.label)}</button>`).join(''); o.querySelectorAll('.btns .b').forEach(b => b.addEventListener('click', () => { shut(o); const a = btns[+b.dataset.i]; a.action && a.action(); })); }, title: (t) => { o.querySelector('h3').textContent = t; } };
  }
  function shut(o) {
    if (calm() || o.classList.contains('out')) { o.remove(); return; }
    o.classList.add('out'); setTimeout(() => o.remove(), 170);
  }
  function toast(msg, tone) { const t = document.createElement('div'); t.className = 'toast ' + (tone || ''); t.textContent = msg; $('toasts').appendChild(t); setTimeout(() => t.remove(), 3600); }
  const stepsHTML = (steps, live) => `<div class="steps">${steps.map(st => `<div class="step ${st.pending && live ? 'pend' : st.ok === false ? 'bad' : st.warn ? 'warn' : st.ok || !st.pending ? 'ok' : ''}"><i></i><span>${esc(st.msg)}</span></div>`).join('')}</div>`;

  async function fetchFlow(g) {
    const s = X.state[g.id];
    const d = dialog({ title: 'Getting art', sub: s.title, body: '<div class="steps"></div>', buttons: [], dismiss: false });
    const live = [];
    const res = await X.fetchArt(g, (st) => { const last = live[live.length - 1]; if (last && last.pending && (last.src === st.src || !st.pending)) live.pop(); live.push(st); d.set(stepsHTML(live, true)); });
    X.applyFetch(g, res);
    d.title(res.status === 'ok' ? 'Art found' : res.status === 'offline' ? 'Offline' : res.status === 'rate' ? 'Rate-limited by GitHub' : 'No art found');
    d.set(stepsHTML(res.steps.filter(st => !st.pending), false) + (res.box.length ? `<div class="thumbs">${res.box.map(c => `<div style="background-image:url('${c.src}');opacity:${c.below ? .5 : 1}"><span style="color:${c.below ? 'var(--chip-bad)' : 'var(--chip-ok)'}">${c.conf}%</span></div>`).join('')}</div>` : '') + (res.status === 'ok' ? '<p style="margin:10px 0 0">The best match is now the box art and the hero art the background. Change either from the panel.</p>' : ''));
    d.setButtons([{ label: res.status === 'rate' ? 'Finish the rest later' : 'Close', cls: 'primary', action: () => render() }]);
    render();
  }
  function makeFlow(g, replace) {
    const s = X.state[g.id];
    if (!s.title.trim()) { toast('Give the entry a title first', 'warn'); return; }
    const dev = g.entry ? X.devOf(g) : X.storage.id;   // an update is written where the entry is (a PSP Go has two storages)
    if (X.freeMBOn(dev) * 1024 < X.ENTRY_KB) { dialog({ title: 'Not enough space on ' + X.whereOf(dev), sub: X.fmtMB(X.freeMBOn(dev)) + ' free on ' + X.whereOf(dev), body: `An entry needs about ${X.ENTRY_KB} KB: the launcher EBOOT, ICON0 and PIC1. Free some space and try again.`, buttons: [{ label: 'OK', cls: 'primary' }] }); return; }
    if (g.entry && !replace && !g.entry.romMoved && !g.entry.gbMoved) { dialog({ title: 'Replace the existing entry?', sub: `PSP/GAME/${g.entry.folder}/ · made ${g.entry.made}`, body: `"${esc(g.entry.title)}" will be rewritten with the title, icon and background shown. The game's saves and settings are untouched: they belong to GBAdhoc, not to the entry.`, buttons: [{ label: 'Replace', cls: 'primary', action: () => makeFlow(g, true) }, { label: 'Keep it' }] }); return; }
    const d = dialog({ title: g.entry ? 'Updating entry' : 'Making entry', sub: X.whereOf(dev) + '/PSP/GAME/' + (g.entry ? g.entry.folder : X.folderPlanned(s.title, g)) + ' · ' + s.title, body: '', buttons: [], dismiss: false });
    const steps = [];
    running = true;
    (async () => {
      if ((!X.hasIcon(g) || s.bg.kind === 'none') && !s.fetched && g.recognised && !X.scenario.offline) {
        steps.push({ msg: 'Looking up art first…', pending: true }); d.set(stepsHTML(steps, true));
        const r = await X.fetchArt(g); X.applyFetch(g, r); steps.pop();
        steps.push({ msg: r.status === 'ok' ? `Art found: ${r.box.filter(c => !c.below).length ? 'box art' : 'no box art'}, ${r.hero ? 'hero art' : 'no hero art'}` : r.status === 'none' ? 'No art found: a title card is used' : 'Art lookup failed (' + r.status + '): a title card is used', warn: r.status !== 'ok' }); d.set(stepsHTML(steps));
      }
      return X.makeEntry(g, (st) => { st.pending = false; steps.push(st); d.set(stepsHTML(steps)); }, { replace: true });
    })().then(async res => {
      running = false;
      d.title(res.ok ? 'Entry made' : 'Could not make the entry');
      if (res.ok) {
        await X.delay(500);
        d.el.querySelector('.dlg').classList.add('wide');
        d.title(`"${s.title}" is in the XMB`);
        d.set('<div class="arrival"></div><p style="margin:10px 0 0;font-size:12px;color:var(--text-3)">The Game column after the PSP leaves USB mode. Exit in the game returns here; Quit to game list opens GBAdhoc\'s list.</p>');
        d.el.querySelector('.arrival').appendChild(X.xmbPreview(g, { arrive: true }));
      }
      d.setButtons([{ label: res.ok ? 'Done' : 'Close', cls: 'primary', action: () => { render(); if (res.ok) quietRescan(); } }]);
      render();
    });
  }
  function removeFlow(g) {
    dialog({ title: 'Remove this entry?', sub: `PSP/GAME/${g.entry.folder}/`, body: `"${esc(g.entry.title)}" disappears from the XMB's Game column. The ROM, its save and GBAdhoc's art stay; you can make the entry again any time.`, buttons: [{ label: 'Remove', cls: 'danger', action: async () => { try { await X.removeEntry(g); toast('Entry removed', 'ok'); if (ui.open === g.id && g.orphan === undefined) ui.open = null; } catch (e) { toast(e.message, 'bad'); } render(); } }, { label: 'Keep it' }] });
  }

  // ---------- batch (queue drawer), resumable after an unplug ----------
  let running = false;
  function saveQueue() { H.call('store', { key: 'queue', value: queueState }).catch(() => {}); }
  function batch(mode) {
    const chosen = ui.sel.size ? X.games.filter(g => ui.sel.has(g.id) && !g.orphan) : (mode === 'make' ? X.games.filter(g => g.recognised && !g.entry && !g.orphan) : X.games.filter(g => g.recognised && !g.orphan));
    if (!chosen.length) { toast(mode === 'make' ? 'Every recognised game is already in the XMB' : 'Nothing to fetch', 'ok'); return; }
    const noArt = chosen.filter(g => !X.hasIcon(g) && !X.state[g.id].fetched).length;
    const body = mode === 'make'
      ? `${chosen.map(g => esc(X.state[g.id].title)).join(', ')}.<br><br>${noArt ? `${noArt} ${noArt === 1 ? 'game has' : 'games have'} no art yet; box art and hero art are fetched first${X.scenario.offline ? ' (offline now, so they get a title card as the icon)' : ', and any still without art get a title card'}. ` : ''}About ${Math.round(chosen.length * X.ENTRY_KB)} KB will be written to ${esc(X.where())}. Entries that already exist are skipped.`
      : `Box art from libretro-thumbnails and hero art from GBAdhoc-heroart for ${chosen.length} games. Games with art already keep it unless a better match is found.`;
    dialog({ title: mode === 'make' ? `Make ${chosen.length} entries?` : `Get art for ${chosen.length} games?`, body, buttons: [{ label: mode === 'make' ? 'Make them' : 'Get art', cls: 'primary', action: () => runQueue(chosen, mode, 0, ui.sel.size > 0) }, { label: 'Not now' }] });
  }
  async function resumeQueue() {
    if (!queueState) return;
    // the write said "disconnected": is the PSP there again (the same one, by its id)?
    const d = await X.refreshDevice().catch(() => null);
    if (!d) { toast('Still no PSP on USB. Check the cable and that the PSP is in USB mode.', 'warn'); return; }
    if (!queueHere()) { toast('That queue belongs to another PSP. Connect the PSP it was started on.', 'warn'); render(); return; }
    X.scenario.pspDisconnected = false;
    // the PSP was away: what is on it now (the PSP app may have made some of these entries,
    // a write the unplug cut short is finished by the scan), not what the page knew before,
    // or a game made meanwhile would get a second entry
    try { await X.scan(null); } catch (e) { toast(e.message || 'Could not read the PSP', 'bad'); render(); return; }
    if (!queueHere()) { toast('That queue belongs to another PSP. Connect the PSP it was started on.', 'warn'); render(); return; }
    const list = queueState.ids.map(id => X.games.find(g => g.id === id)).filter(Boolean);
    // from the game it stopped at (or the next one still on the PSP), never from the start again
    const left = new Set(queueState.ids.slice(queueState.at));
    const at = list.findIndex(g => left.has(g.id));
    if (at < 0) { queueState = null; saveQueue(); render(); toast('Nothing of that queue is left on this PSP', 'ok'); return; }
    runQueue(list, queueState.mode, Math.max(0, at), queueState.chosen);
  }
  async function runQueue(list, mode, startAt, chosenOnly) {
    const dr = $('drawer'); dr.classList.add('open'); running = true; let stop = false, unplugged = null;
    const items = list.map((g, i) => ({ g, st: i < startAt ? 'ok' : '', msg: i < startAt ? 'Done earlier' : 'Waiting' }));
    // the queue works on the storage it was started on, found by its id (never "whichever is
    // shown now"): if that storage goes, the queue pauses; it never moves to another PSP
    const qUid = X.storage.uid || '', qId = X.storage.id;
    const qDev = () => X.devices.find(d => qUid ? d.uid === qUid : d.id === qId) || null;
    // one game at most ITEM_MS: a lookup or a write that never answers is skipped, with a note
    const ITEM_MS = +((/[?&]itemms=(\d+)/.exec(location.search) || [])[1]) || 120000;   // (?itemms=: tests)
    const timed = (p) => new Promise((res, rej) => { const t = setTimeout(() => rej(Object.assign(new Error('timed out'), { code: 'timeout' })), ITEM_MS); p.then(v => { clearTimeout(t); res(v); }, e => { clearTimeout(t); rej(e); }); });
    queueState = { mode, ids: list.map(g => g.id), at: startAt || 0, chosen: !!chosenOnly, paused: false, dev: X.storage.id, uid: X.storage.uid || '',
      where: `${X.storage.label} on ${X.where()}`, next: '' };
    saveQueue(); render();
    const paint = (done) => {
      const n = items.filter(i => i.st === 'ok').length, bad = items.filter(i => i.st === 'bad').length, warn = items.filter(i => i.st === 'warn').length;
      const head = unplugged ? `Stopped: the PSP was disconnected at "${esc(X.state[unplugged.g.id].title)}"` : done ? (mode === 'make' ? `${n + warn} entries made` : `Art fetched for ${n + warn} games`) + (bad ? `, ${bad} failed` : '') + (stop ? ', stopped' : '') : (mode === 'make' ? 'Making entries' : 'Getting art') + `… ${n + bad + warn} of ${items.length}`;
      const sub = unplugged ? 'Nothing is half-written. Reconnect the PSP and resume from this game.' : done ? (mode === 'make' ? 'Entries appear in the XMB after the PSP is disconnected from USB.' : "The art is in GBAdhoc's boxart and hero folders: GBAdhoc shows it, with or without entries.") : (mode === 'make' ? 'Nothing is half-written if you stop.' : 'libretro-thumbnails first, then GBAdhoc-heroart.');
      const btn = unplugged ? `<button class="b sm primary" id="q-resume" ${connected() ? '' : 'disabled'}>${connected() ? 'Resume' : 'Waiting for the PSP…'}</button><button class="b sm" id="q-close">Close</button>` : done ? '<button class="b sm primary" id="q-close">Close</button>' : '<button class="b sm" id="q-stop">Stop after this one</button>';
      dr.innerHTML = `<div class="dh"><h3>${head}</h3><span class="sub">${sub}</span><span class="sp"></span>${btn}</div>
        <div class="bar2"><b style="width:${(n + bad + warn) / items.length * 100}%"></b></div>
        <div class="list">${items.map(i => `<div class="qr ${i.st}">${i.st === 'pend' ? '<i class="sp"></i>' : `<span class="im">${X.iconHTML(i.g)}</span>`}<span class="t">${esc(X.state[i.g.id].title)}</span><span class="st">${esc(i.msg)}</span></div>`).join('')}</div>`;
      const s = dr.querySelector('#q-stop'); if (s) s.addEventListener('click', () => { stop = true; s.textContent = 'Stopping…'; });
      const c = dr.querySelector('#q-close'); if (c) c.addEventListener('click', () => { dr.classList.remove('open'); dr.repaint = null; render(); });
      const r = dr.querySelector('#q-resume'); if (r) r.addEventListener('click', () => { dr.repaint = null; resumeQueue(); });
    };
    dr.repaint = null;
    paint(false);
    for (let k = 0; k < items.length; k++) {
      const it = items[k];
      if (k < startAt) continue;
      if (stop || unplugged) { it.msg = unplugged ? 'Waiting' : 'Skipped'; continue; }
      const s = X.state[it.g.id];
      if (!s) { it.st = 'bad'; it.msg = 'Not on this PSP any more, skipped'; paint(false); continue; }
      queueState.at = k; queueState.next = s.title; saveQueue();
      const qd = qDev();
      if (!qd) { it.st = 'bad'; it.msg = 'PSP disconnected'; unplugged = it; X.scenario.pspDisconnected = true; paint(false); continue; }
      if (mode === 'art' || ((!X.hasIcon(it.g) || s.bg.kind === 'none') && !s.fetched && it.g.recognised && !X.scenario.offline)) {
        it.st = 'pend'; it.msg = 'Getting art…'; paint(false);
        let res;
        try { res = await timed(X.fetchArt(it.g, null, qd.id)); X.applyFetch(it.g, res); }
        catch (e) {
          // skip and go on: the note stays on the row
          it.st = 'bad'; it.msg = e.code === 'timeout' ? `No answer in ${ITEM_MS >= 60000 ? ITEM_MS / 60000 + " min" : ITEM_MS / 1000 + " s"}, skipped` : `Failed (${e.message}), skipped`;
          console.error(e); paint(false); continue;
        }
        if (mode === 'art') { it.st = res.status === 'ok' ? 'ok' : res.status === 'none' ? 'warn' : 'bad'; it.msg = res.status === 'ok' ? `${res.box.filter(c => !c.below).length} box art · ${res.hero ? 'hero found' : 'no hero'}` : res.status === 'offline' ? 'Offline' : res.status === 'rate' ? 'Rate-limited' + (res.rateReset ? ' until ' + res.rateReset : '') : 'Nothing found'; render(); paint(false); if (res.status === 'rate' || res.status === 'offline') { stop = true; } continue; }
        if (res.status !== 'ok') it.note = res.status === 'offline' ? 'offline' : res.status === 'rate' ? 'rate-limited' : 'no art';
      }
      if (mode === 'make') {
        if (!connected()) { it.st = 'bad'; it.msg = 'PSP disconnected'; unplugged = it; paint(false); continue; }
        it.st = 'pend'; it.msg = 'Writing…'; paint(false);
        if (it.g.entry && !chosenOnly) { it.st = 'ok'; it.msg = 'Already in the XMB, skipped'; paint(false); continue; }
        let r;
        try { r = await timed(X.makeEntry(it.g, null, { replace: true })); }
        catch (e) { r = { ok: false, code: e.code === 'timeout' ? 'timeout' : 'error', steps: [{ msg: e.code === 'timeout' ? `No answer in ${ITEM_MS >= 60000 ? ITEM_MS / 60000 + " min" : ITEM_MS / 1000 + " s"}, skipped` : `Failed (${e.message}), skipped` }] }; }
        if (r.ok) { it.st = X.hasIcon(it.g) ? 'ok' : 'warn'; it.msg = X.hasIcon(it.g) ? 'Made' : `Made with a title card (${it.note || 'no art'})`; }
        else if (r.code === 'disconnected') { it.st = 'bad'; it.msg = 'PSP disconnected'; unplugged = it; X.scenario.pspDisconnected = true; }
        else { it.st = 'bad'; it.msg = r.code === 'nospace' ? 'Not enough space' : r.code === 'exists' ? (it.g.entry ? 'Another folder has this name' : 'Every folder name for it is taken') : (r.steps[r.steps.length - 1] || {}).msg || r.code; if (r.code === 'nospace') stop = true; }
        render(); paint(false);
      }
    }
    running = false;
    if (unplugged) {
      queueState.at = items.indexOf(unplugged); queueState.next = X.state[unplugged.g.id].title; queueState.paused = true; saveQueue();
      dr.repaint = () => paint(false);
      // look for it again every 2 s, so Resume lights up when it is back
      const poll = setInterval(async () => {
        if (dr.repaint === null || !queueState || !queueState.paused || running) { clearInterval(poll); return; }
        // (the host sends no "devices" event for a change this poll has already seen: a PSP
        // plugged in meanwhile is drawn here)
        const was = X.scenario.pspDisconnected, seen = X.devices.map(x => x.uid || x.id).join(); const d = await X.refreshDevice().catch(() => null);
        if (d && was) X.scenario.pspDisconnected = false;
        if ((d && was) || X.devices.map(x => x.uid || x.id).join() !== seen) { render(); if (dr.repaint) dr.repaint(); }
      }, 2000);
      render(); paint(false);
      return;
    }
    queueState = null; saveQueue();
    ui.sel.clear(); render(); paint(true);
    if (mode === 'make') quietRescan();
  }

  // ---------- settings + art sources ----------
  async function refreshSettings() {
    try { cacheInfo = await H.call('cacheStats'); } catch (e) { cacheInfo = null; }
    try { cardDirs = connected() ? await H.call('dirs', { dev: X.storage.id }) : []; } catch (e) { cardDirs = []; }
    if (ui.view === 'settings') render();
  }
  async function refreshNet() { netInfo = await X.netStatus(); render(); }
  function renderSettings(m) {
    const folders = [X.storage.gbadhoc + '/roms', ...prefs.folders];
    const countIn = (f) => X.games.filter(g => !g.orphan && (g.path || '').toLowerCase().startsWith((X.storage.root + f + '/').toLowerCase())).length;
    const options = cardDirs.filter(f => !folders.some(x => x.toLowerCase() === f.toLowerCase()));
    m.innerHTML = `<div class="tools"><h1>Settings</h1></div><div class="page">
      <div class="sec"><h3>Folders to scan on ${esc(X.where())}</h3>${folders.map((f, i) => `<div class="srow"><div class="t"><b class="path">${esc(f)}</b><small class="p">${countIn(f)} ROMs</small></div>${i === 0 ? '<span class="pill ok">GBAdhoc’s own</span>' : `<button class="b sm" data-rm="${esc(f)}">Remove</button>`}</div>`).join('')}
        <div class="srow"><div class="t"><b>Add a folder</b><small class="p">ROMs outside GBAdhoc's roms folder get an absolute ${esc(X.storage.kind)}: path in launch.ini</small></div><select class="sel" id="addf" ${options.length ? '' : 'disabled'}>${options.length ? options.map(f => `<option>${esc(f)}</option>`).join('') : '<option>No other folders</option>'}</select><button class="b sm" id="addb" ${options.length ? '' : 'disabled'}>Add</button><button class="b sm" id="rescan" ${connected() ? '' : 'disabled'}>Rescan</button></div></div>
      <div class="sec"><h3>Art</h3>
        <div class="srow"><div class="t"><b>Prefer GBAdhoc's own art</b><small class="p">Use the boxart and hero folders before asking the internet</small></div><span class="tog ${prefs.preferOwn ? 'on' : ''}" data-p="preferOwn"></span></div>
        <div class="srow"><div class="t"><b>Box art region</b><small class="p">Which No-Intro region wins when several match</small></div><select class="sel" id="region">${['USA, Europe first', 'Europe first', 'Japan first'].map(r => `<option ${prefs.region === r ? 'selected' : ''}>${r}</option>`).join('')}</select></div>
        <div class="srow"><div class="t"><b>Fetch hero art</b><small>github.com/ShoshinFauteux/GBAdhoc-heroart</small></div><span class="tog ${prefs.heroes ? 'on' : ''}" data-p="heroes"></span></div>
        <div class="srow"><div class="t"><b>Put art in GBAdhoc's folders</b><small class="p">Art you download or pick shows in GBAdhoc's own game list too; a picture that is there is never replaced without asking</small></div><span class="tog ${prefs.keepArt ? 'on' : ''}" data-p="keepArt"></span></div>
        <div class="srow"><div class="t"><b>Downloaded art cache</b><small>${cacheInfo ? esc(cacheInfo.dir.replace(/^.*\/(GBAdhoc XMB)/, '%LOCALAPPDATA%/$1')) + ' · ' + cacheInfo.files + ' files · ' + cacheInfo.mb + ' MB' : '%LOCALAPPDATA%/GBAdhoc XMB/cache'}</small></div><button class="b sm" id="clear">Clear</button></div></div>
      <div class="sec"><h3>PSP</h3>
        <div class="srow"><div class="t"><b>GBAdhoc</b><small>${connected() ? esc(X.where()) + '/' + esc(X.storage.gbadhoc) + (X.storage.installTitle ? ' · ' + esc(X.storage.installTitle) : '') : 'No PSP connected'}</small></div><span class="pill ${connected() && !X.scenario.noInstall ? 'ok' : 'bad'}">${connected() ? (X.scenario.noInstall ? 'Not found' : 'Found') : 'No PSP'}</span></div>
        <div class="srow"><div class="t"><b>Launcher</b><small class="p">Every entry gets the same 130 KB launcher; updating GBAdhoc updates every entry</small></div><span class="pill">1.0 · built in</span></div>
        <div class="srow"><div class="t"><b>Written straight through to the stick</b><small class="p">Every file is flushed as it is written and checked after, and an entry only appears in PSP/GAME once it is whole, so pulling the cable never leaves half an entry</small></div><span class="pill ok">Always</span></div></div>
      <div class="sec"><h3>About</h3><div class="srow"><div class="t"><b>GBAdhoc XMB ${esc(hello ? hello.version : '1.0.2')}</b><small class="p">A sibling of GBAdhoc. Box art: libretro-thumbnails (Named_Boxarts). Hero art: GBAdhoc-heroart. No-Intro names: libretro-database. The PSP picture: a render of the "Sony PSP" 3D model by Ilya Ostrovsky (sketchfab.com/strov), CC BY 4.0. WebView2 ${esc(hello ? hello.runtime : '')}.</small></div></div></div></div>`;
    m.querySelectorAll('.tog[data-p]').forEach(t => t.addEventListener('click', () => { prefs[t.dataset.p] = !prefs[t.dataset.p]; X.savePrefs(); render(); }));
    m.querySelector('#region').addEventListener('change', e => { prefs.region = e.target.value; X.savePrefs(); });
    m.querySelectorAll('[data-rm]').forEach(b => b.addEventListener('click', () => { prefs.folders = prefs.folders.filter(f => f !== b.dataset.rm); X.savePrefs(); toast('Folder removed; rescan to update the library', 'ok'); render(); }));
    m.querySelector('#addb').addEventListener('click', () => { const f = m.querySelector('#addf').value; if (!f) return; prefs.folders.push(f); X.savePrefs(); toast(`Added ${f}. Rescan to pick up its ROMs.`, 'ok'); render(); });
    m.querySelector('#rescan').addEventListener('click', () => scan());
    m.querySelector('#clear').addEventListener('click', async () => { try { cacheInfo = await H.call('cacheClear'); X.games.forEach(g => { X.state[g.id].fetched = null; }); toast('Downloaded art cleared', 'ok'); } catch (e) { toast(e.message, 'bad'); } render(); });
  }
  function renderArt(m) {
    const rate = X.scenario.rateLimited, off = X.scenario.offline;
    const pill = off ? '<span class="pill bad">Offline</span>' : rate ? `<span class="pill warn">Rate-limited${X.scenario.rateReset ? ' · resets ' + esc(X.scenario.rateReset) : ''}</span>` : netInfo ? '<span class="pill ok">Reachable</span>' : '<span class="pill">Checking…</span>';
    const own = X.games.filter(g => g.ownBoxart).length, ownH = X.games.filter(g => g.ownHero).length;
    m.innerHTML = `<div class="tools"><h1>Art sources</h1></div><div class="page">
      <div class="sec"><h3>Box art</h3><div class="srow"><div class="t"><b>libretro-thumbnails · Named_Boxarts</b><small>github.com/libretro-thumbnails/Nintendo_-_Game_Boy_Advance, …Game_Boy_Color, …Game_Boy</small></div>${pill}</div>
        <div class="srow"><div class="t"><b>Matching</b><small class="p">ROM → No-Intro title (checksum, file name or game code, from libretro-database) → thumbnail file. Below 80% is "below the match line": shown, never chosen for you.</small></div></div>
        ${netInfo && netInfo.remaining !== undefined ? `<div class="srow"><div class="t"><b>GitHub requests left this hour</b><small class="p">Lists are cached for a week and art for good, so a whole library costs a handful of requests. If GitHub says no, thumbnails.libretro.com is used instead.</small></div><span class="pill ${netInfo.remaining > 5 ? 'ok' : 'warn'}">${netInfo.remaining} of ${netInfo.limit}</span></div>` : ''}</div>
      <div class="sec"><h3>Hero art</h3><div class="srow"><div class="t"><b>GBAdhoc-heroart</b><small>github.com/ShoshinFauteux/GBAdhoc-heroart · files named after the ROM</small></div>${pill}</div>
        <div class="srow"><div class="t"><b>Contribute</b><small class="p">A 480×272 PNG named like the ROM, by pull request. Hero art for ROM hacks lives here too. <span class="lnk" id="contrib">Open the repository</span></small></div></div></div>
      <div class="sec"><h3>On the PSP</h3><div class="srow"><div class="t"><b>${esc(X.where())}/${esc(X.storage.gbadhoc)}/boxart</b><small>${own} ${own === 1 ? 'game has' : 'games have'} art here</small></div><span class="pill">Used first</span></div><div class="srow"><div class="t"><b>${esc(X.where())}/${esc(X.storage.gbadhoc)}/hero</b><small>${ownH} ${ownH === 1 ? 'game has' : 'games have'} art here</small></div><span class="pill">Used first</span></div>
        <div class="srow"><div class="t"><b>Downloaded art is kept there too</b><small class="p">so GBAdhoc's own Shelf and Marquee browsers show it as well</small></div></div></div></div>`;
    const c = m.querySelector('#contrib'); if (c) c.addEventListener('click', () => H.call('openUrl', { url: 'https://github.com/ShoshinFauteux/GBAdhoc-heroart' }));
  }

  // ---------- online: host GBAdhoc's relay on this PC (online.js draws it) ----------
  const O = window.ONLINE;
  const onView = { port: 27420, upnp: true, directory: true, autoHost: false, showIp: false, logOpen: false, busy: false, checking: false };
  function onPrefs() { const o = prefs.online || {}; if (o.port) onView.port = o.port; if (o.upnp === false) onView.upnp = false; if (o.directory === false) onView.directory = false; onView.autoHost = o.autoHost === true; }
  function saveOnPrefs() { prefs.online = { port: onView.port, upnp: onView.upnp, directory: onView.directory, autoHost: onView.autoHost }; X.savePrefs(); }
  let onLast = null;            // the live pieces as they are on the page (O.parts)
  const inked = new Map();      // code slot -> the code inked in there
  // a code that is new in its slot is inked in, tile by tile; one that was there is left alone
  function inkCodes(scope) {
    const seen = new Set();
    scope.querySelectorAll('.code[data-slot]').forEach(el => {
      const k = el.dataset.slot, v = el.dataset.code; seen.add(k);
      if (inked.get(k) !== v) { inked.set(k, v); if (!el.classList.contains('idle')) el.classList.add('inkin'); }
    });
    for (const k of [...inked.keys()]) if (!seen.has(k)) inked.delete(k);
  }
  function renderOnline(m) {
    onView.usbHTML = O.usbHTML(usbSt, usbCtx());
    m.innerHTML = O.html(onSt, onCheck, onView);
    onLast = O.parts(onSt, onView); inkCodes(m);
    m.querySelector('#on-host').addEventListener('click', () => (onSt && onSt.running ? stopHosting() : startHosting()));
    m.querySelector('#on-check').addEventListener('click', () => netCheck());
    const port = m.querySelector('#on-port');
    port.addEventListener('change', () => { const v = parseInt(port.value, 10); if (v >= 1024 && v <= 65534) { onView.port = v; saveOnPrefs(); } else port.value = onView.port; });
    m.querySelector('#on-upnp').addEventListener('click', () => { if (onSt && onSt.running) return; onView.upnp = !onView.upnp; saveOnPrefs(); render(); });
    m.querySelector('#on-dir').addEventListener('click', () => { if (onSt && onSt.running) return; onView.directory = !onView.directory; saveOnPrefs(); render(); });
    m.querySelector('#on-auto').addEventListener('click', () => { onView.autoHost = !onView.autoHost; saveOnPrefs(); render(); });
    m.querySelector('#on-logbox').addEventListener('toggle', (e) => { onView.logOpen = e.target.open; });
  }
  // the live parts only, so the port field and the open log keep their state
  function paintOnline() {
    const live = $('on-live'); if (!live) return;
    const p = O.parts(onSt, onView), was = onLast || {};
    for (const k of ['note', 'codes', 'rooms', 'pc']) {
      if (was[k] === p[k]) continue;
      const el = $('on-' + k); if (!el) { onView.usbHTML = O.usbHTML(usbSt, usbCtx()); live.innerHTML = O.statusHTML(onSt, onView); break; }
      // the note keeps its element, so the link light and the tint change state smoothly
      const note = k === 'note' && p.noteData && was.noteData ? el.querySelector('.onote') : null;
      if (note && note.querySelector('.lamp')) {
        const d = p.noteData;
        note.className = `note ${d.tone} onote`; note.querySelector('.lamp').className = 'lamp ' + (d.running ? d.tone : 'idle');
        note.querySelector('b').textContent = d.title; note.querySelector('.tx').textContent = d.text;
      } else el.innerHTML = p[k];
    }
    onLast = p; inkCodes(live);
    $('on-log').innerHTML = O.logHTML(onSt);
    const pill = $('on-pill'); pill.textContent = onSt && onSt.running ? 'Hosting' : 'Not hosting'; pill.className = 'pill ' + (onSt && onSt.running ? 'ok' : '');
  }
  async function pollOnline() {
    const was = !!(onSt && onSt.running);
    try { onSt = await H.call('onlineStatus'); } catch (e) { return; }
    if (was !== !!onSt.running) { if (ui.view === 'online') transit('fade', render); else render(); return; }
    if (ui.view === 'online') { paintOnline(); paintUsb(); }
    statusbar();
  }
  function onlineLoop() { clearInterval(onTimer); onTimer = setInterval(() => { if (ui.view === 'online' || (onSt && onSt.running)) pollOnline(); }, 1000); }
  // port: this once (a busy port's way out); the saved port stays as it is
  async function startHosting(port) {
    const p = port || onView.port;
    onView.busy = true; onView.useExternal = false; if (port) onView.conflict = null; render();
    try {
      onSt = await H.call('onlineStart', { port: p, upnp: onView.upnp, directory: onView.directory });
      onView.conflict = null;
      toast(`Hosting on UDP ${onSt.port}-${onSt.port + 1}`, 'ok');
    } catch (e) {
      if (e.code === 'busy' && !port) { onView.busy = false; return busyPort(p); }
      toast(e.message, 'bad');
    }
    onView.busy = false; if (ui.view === 'online') transit('fade', render); else render();
  }
  // The port is taken on this PC. Never bind over it: ask whether a GBAdhoc relay answers there
  // (the standalone gbadhoc-relay); if so offer to use it, else host on the next free port.
  async function busyPort(p) {
    onView.conflict = { checking: true, port: p }; render();
    let c = null;
    try { c = await H.call('onlineConflict', { port: p }); } catch (e) { c = null; }
    if (c && c.relay) { onView.conflict = c; render(); return; }
    onView.conflict = null;
    if (c && c.freePort) { toast(`UDP ${p}-${p + 1} is used by another program; hosting on ${c.freePort}-${c.freePort + 1} instead`, 'warn'); return startHosting(c.freePort); }
    toast(`UDP ${p} or ${p + 1} is in use by another program, and no free port was found nearby. Pick another port in Settings.`, 'bad'); render();
  }
  async function stopHosting() {
    onView.busy = true; render();
    try { onSt = await H.call('onlineStop'); toast('Stopped hosting' + (onView.upnp ? '; the router ports are closed' : ''), 'ok'); } catch (e) { toast(e.message, 'bad'); }
    onView.busy = false; if (ui.view === 'online') transit('fade', render); else render();
  }
  async function netCheck() {
    onView.checking = true; render();
    try { onCheck = await H.call('onlineCheck', { port: onView.port }); } catch (e) { toast(e.message, 'bad'); }
    onView.checking = false; render();
  }
  $('main').addEventListener('click', (e) => {
    const ub = e.target.closest('[data-usb]');
    if (ub && !ub.disabled) { usbAction(ub.dataset.usb); return; }
    const c = e.target.closest('[data-copy]');
    if (c) { navigator.clipboard.writeText(c.dataset.copy).then(() => toast('Copied ' + (c.dataset.copylabel || c.dataset.copy) + (c.dataset.copylabel ? ': paste it in your chat' : ''), 'ok'), () => toast('Could not copy', 'bad')); return; }
    if (e.target.closest('[data-copypub]')) { const v = O.publicAddr(onSt); if (v) navigator.clipboard.writeText(v).then(() => toast('Copied the public address', 'ok'), () => toast('Could not copy', 'bad')); return; }
    if (e.target.closest('[data-showpub]')) { onView.showIp = !onView.showIp; paintOnline(); return; }
    if (e.target.closest('[data-faq]')) { H.call('openUrl', { url: O.FAQ }); return; }
    const hp = e.target.closest('[data-hostport]'); if (hp) { startHosting(parseInt(hp.dataset.hostport, 10)); return; }
    if (e.target.closest('[data-useext]')) { onView.useExternal = true; render(); return; }
    if (e.target.closest('[data-unuse]')) { onView.useExternal = false; render(); return; }
    if (e.target.closest('[data-unconflict]')) { onView.conflict = null; onView.useExternal = false; render(); return; }
    const sh = e.target.closest('[data-show]');
    if (sh) { const row = sh.closest('.srow'); row.querySelectorAll('.secret').forEach(x => { x.textContent = x.textContent === 'hidden' ? x.dataset.secret : 'hidden'; }); sh.textContent = sh.textContent === 'Show' ? 'Hide' : 'Show'; }
  });

  // ---------- PSP over USB: GBAdhoc Link in the host (usblink.c; online.js draws it) ----------
  // The host pushes {event:"usb"} (once a second while the link runs, and on each change); the
  // section is redrawn only when its shape changes (O.usbKey), else its numbers are written in
  // place. The link's packets never come here: only its status.
  let usbSt = null, usbPlan = null, usbBusy = false, usbSeenAt = 0;
  const usbView = { logOpen: false };
  function usbCtx() { return { plan: usbPlan, hosting: !!(onSt && onSt.running), logOpen: usbView.logOpen, busy: usbBusy }; }
  function paintUsb() {
    const slot = $('on-usb'); if (!slot) return;
    const sec = slot.querySelector('.usbsec'), ctx = usbCtx(), key = O.usbKey(usbSt, ctx);
    if (!sec || sec.dataset.key !== key) { slot.innerHTML = O.usbHTML(usbSt, ctx); return; }
    const f = O.usbFields(usbSt), d = O.usbDescribe(usbSt, ctx);
    sec.querySelectorAll('[data-u]').forEach(el => {
      const k = el.dataset.u;
      if (k === 'log') { const h = O.usbLogHTML(usbSt); if (el.dataset.h !== h) { el.innerHTML = h; el.dataset.h = h; } return; }
      const t = k === 'pill' ? d.pill + (f.since ? ' · ' + f.since : '') : f[k];
      if (t !== undefined && el.textContent !== t) el.textContent = t;
    });
  }
  async function refreshUsbPlan() {
    try { usbPlan = await H.call('usbDriverPlan'); } catch (e) { /* keep what we had */ }
    if (ui.view === 'online') paintUsb();
  }
  H.on('usb', (d) => {
    const was = usbSt; usbSt = d;
    const pin = O.usbPresent(was), nin = O.usbPresent(d);
    if (nin && !pin) {
      // the PSP came in USB (via PC) mode: this is where it is used
      usbSeenAt = Date.now(); refreshUsbPlan();
      toast('PSP in USB (via PC) mode', 'ok');
      if (ui.view !== 'online' && !running && !anyDialog()) go('online');
    } else if (!nin && pin) refreshUsbPlan();
    if (d.state === 'linked' && was && was.state !== 'linked') toast('Your PSP is online through this PC', 'ok');
    if (ui.view === 'online') paintUsb();
    renderRail(); statusbar();
  });
  $('main').addEventListener('toggle', (e) => { if (e.target.classList && e.target.classList.contains('ulogbox')) usbView.logOpen = e.target.open; }, true);
  async function usbAction(a) {
    if (a === 'auto') {
      const on = !(usbSt && usbSt.auto);
      prefs.usb = Object.assign({}, prefs.usb, { auto: on }); X.savePrefs();
      await H.call('usbAuto', { on }).catch(() => {});
      usbSt = await H.call('usbStatus').catch(() => usbSt); paintUsb(); return;
    }
    if (a === 'start' || a === 'stop') {
      usbBusy = true; paintUsb();
      try { usbSt = await H.call(a === 'start' ? 'usbStart' : 'usbStop'); if (a === 'stop') toast('Stopped the USB link', 'ok'); } catch (e) { toast(e.message, 'bad'); }
      usbBusy = false; paintUsb(); renderRail(); statusbar(); return;
    }
    if (a === 'install' || a === 'uninstall') driverFlow(a);
  }
  // The driver, as Zadig installs it (usbdrv.c, libwdi): what it does first, then one
  // Windows prompt. A test run (XMB_TEST_OFFSCREEN, or a dry-run build) never asks Windows.
  function driverFlow(action) {
    const inst = action === 'install', dry = !!(usbPlan && usbPlan.dryRun);
    const dryNote = dry ? '<p class="udry"><b>Test mode.</b> A dry run: no Windows prompt appears and nothing on this PC changes.</p>' : '';
    const body = inst
      ? `<p>Windows needs a driver to talk to the PSP in USB (via PC) mode. GBAdhoc XMB installs Microsoft's own <b>WinUSB</b> for that one device, the way Zadig does. WinUSB is part of Windows 8, 10 and 11, so nothing else is downloaded or copied; Windows 7 and older are not supported.</p>
        <ul class="ulist"><li><b>One Windows prompt.</b> A driver needs administrator rights to install, once.</li>
        <li><b>Only the PSP in USB (via PC) mode</b> (USB ID 054C:01CF). Its memory-stick USB mode, your other devices and their drivers stay as they are.</li>
        <li><b>A certificate made for this driver</b> is added to this PC so Windows trusts it. Its private key is destroyed straight away, so it can sign nothing else.</li>
        <li><b>Undo it any time</b> with Uninstall, here.</li></ul>${dryNote}`
      : `<p>Removes what Install added: the PSP's WinUSB driver package, its certificate, and the PSP's entry in Device Manager. USB ID 054C:01CF only; nothing else changes. One Windows prompt.</p>
        <p>GBAdhoc's USB (via PC) mode needs the driver again to work.</p>${dryNote}`;
    dialog({ title: inst ? "Install the PSP's USB driver" : "Remove the PSP's USB driver", sub: 'WinUSB · USB ID 054C:01CF', cls: 'wide', body,
      buttons: [{ label: 'Cancel' }, { label: inst ? (dry ? 'Install (dry run)' : 'Install') : (dry ? 'Uninstall (dry run)' : 'Uninstall'), cls: inst ? 'primary' : 'danger', action: () => runDriver(action) }] });
  }
  async function runDriver(action) {
    const inst = action === 'install';
    usbBusy = true; paintUsb();
    // removing the driver takes away the device the link has open: stop it first, cleanly
    if (!inst && usbSt && usbSt.running) { try { usbSt = await H.call('usbStop'); } catch (e) { /* the removal says what went wrong */ } }
    const steps = [{ msg: 'Asking Windows for permission…', pending: true }];
    const d = dialog({ title: inst ? 'Installing the driver' : 'Removing the driver', sub: 'WinUSB · USB ID 054C:01CF', cls: 'wide', body: stepsHTML(steps, true), buttons: [], dismiss: false });
    let res = null, err = null;
    try {
      res = await H.call('usbDriver', { action }, (p) => {
        if (p.stage === 'uac') steps[0] = { msg: p.msg, pending: true };
        if (p.stage === 'working') {
          // the host beats every 2 s while the elevated copy runs: one line, the time so far
          if (steps[0].pending) steps[0] = { msg: steps[0].msg.replace('…', '') + ': done', pending: false };
          const t = p.elapsedS || 0;
          steps[1] = { msg: `${p.msg} ${t ? t + ' s' : ''}`.trim(), pending: true };
        }
        if (p.stage === 'done') steps[1] = { msg: (steps[1] ? steps[1].msg.replace('…', '').replace(/ \d+ s$/, '') : 'Done'), pending: false };
        d.set(stepsHTML(steps, true) + ((steps[1] && steps[1].pending) ? `<p class="udry">Windows can take a minute or two to ${inst ? 'stage and install' : 'remove'} a driver. This closes by itself when it is done.</p>` : ''));
      });
    } catch (e) { err = e; }
    usbBusy = false;
    if (res && res.ok) {
      const done = (res.steps || []).map(m => ({ msg: m }));
      d.title(res.dryRun ? 'Dry run finished' : inst ? 'Driver installed' : 'Driver removed');
      d.set(`${res.dryRun ? `<p>Nothing was ${inst ? 'installed' : 'removed'}. The steps a real ${inst ? 'install' : 'removal'} takes, up to Windows' prompt:</p>` : inst ? '<p>If your PSP is plugged in and on USB (via PC), it connects in a moment.</p>' : ''}${stepsHTML(done, false)}`);
    } else {
      const cancelled = err && err.code === 'cancelled';
      d.title(cancelled ? 'Nothing was changed' : inst ? 'The driver was not installed' : 'The driver was not removed');
      d.set(`<p>${esc(err ? err.message : 'The driver step failed.')}</p>${cancelled ? '' : '<p>The app log (Settings) has the details.</p>'}`);
    }
    d.setButtons([{ label: 'OK', cls: 'primary' }]);
    await refreshUsbPlan(); paintUsb();
  }

  // ---------- scan ----------
  // One scan at a time: a scan asked for while one runs (a PSP arriving as the app starts)
  // waits for it and then runs once more, so two never fill the library at the same time.
  let scanRun = null, scanAgain = false;
  function scan() {
    if (scanRun) { scanAgain = true; return scanRun; }
    scanRun = (async () => { do { scanAgain = false; await scanOnce(); } while (scanAgain); })().finally(() => { scanRun = null; });
    return scanRun;
  }
  async function scanOnce() {
    ui.scanning = true; ui.scanP = 5; ui.scanMsg = 'Looking for the PSP…'; ui.scanFile = ''; render();
    try {
      await X.scan((p) => { if (p.msg) ui.scanMsg = p.msg; if (p.file) ui.scanFile = p.file; if (p.p !== undefined) ui.scanP = p.p; render(); });
    } catch (e) {
      toast(e.message, 'bad');
    }
    if (connected()) lastDevice = { where: X.where(), model: X.storage.model, id: X.storage.id };
    ui.scanP = 100; render(); await X.delay(250);
    if (ui.open && !X.games.find(g => g.id === ui.open)) ui.open = null;
    for (const r of X.storage.recovered || []) toast(r.did === 'finished' ? `Finished writing PSP/GAME/${r.folder}, which an unplug had interrupted` : r.did === 'restored' ? `Put PSP/GAME/${r.folder} back as it was before an unplug` : `Cleared a half-written ${r.folder} left by an unplug (it never reached the XMB)`, 'ok');
    windowTitle();
    // (the scan is over when the library is on the page: both change in the same step)
    await transit('page', () => { ui.scanning = false; render(); });
  }
  async function quietRescan() {
    // after writing: re-read entries (their real ICON0 and PIC1) without the scanning screen
    try { await X.scan(null); } catch (e) { /* keep what we have */ }
    render();
  }

  // ---------- devices coming and going ----------
  H.on('devices', async (list) => {
    if (running) {
      // a queue is working on its own storage: keep the list current, mark that storage
      // gone if it went (the queue pauses there), but never switch to another PSP or rescan
      // under it (it used to: the queue then wrote the next game's art to the new one and
      // stopped on a game the new library did not have)
      X.takeList(list);
      if (!list.find(d => !d.lab && X.sameDevice(d, X.storage))) X.scenario.pspDisconnected = true;
      render();
      return;
    }
    const raw = list; list = X.takeList(raw);   // (the Lab's cards are never a PSP here)
    const had = connected();
    const same = list.find(d => X.sameDevice(d, X.storage));   // by its id: another PSP on its letter is not it
    if (had && !same) {
      X.scenario.pspDisconnected = true;
      toast('PSP disconnected', 'bad');
      render(); windowTitle();
      if ($('drawer').repaint) $('drawer').repaint();
      return;
    }
    // (pickDevice also takes the new list: a second PSP plugged in now shows in the rail)
    if (had && same) { X.pickDevice(raw); X.setDevice(same); render(); return; }
    // nothing connected before: a PSP arrived
    const d = X.pickDevice(raw);
    if (d && ui.view === 'online' && usbSeenAt && !O.usbPresent(usbSt) && !(onSt && onSt.running)) go('lib');
    if (d) {
      toast(`${d.go ? 'PSP Go' : 'PSP'} connected on ${d.letter || 'the test folder'}`, 'ok');
      await scan();
      if ($('drawer').repaint) $('drawer').repaint();
    } else render();
  });

  // ---------- chrome wiring ----------
  // Woodblock is day and night in one: the light window is the paper, the dark one Woodblock
  // Night (the window's own data-theme). There is no other theme to choose.
  function setTheme(t) {
    win.dataset.theme = t; $('theme').querySelectorAll('button').forEach(x => x.classList.toggle('on', x.dataset.t === t));
    document.body.classList.toggle('light', t === 'light');
    H.call('theme', { dark: t === 'dark' }).catch(() => {});
  }
  $('theme').querySelectorAll('button').forEach(b => b.addEventListener('click', () => { if (b.dataset.t === win.dataset.theme) return; transit('theme', () => { setTheme(b.dataset.t); prefs.theme = b.dataset.t; X.savePrefs(); render(); }); }));
  const ARROWS = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] };
  window.addEventListener('keydown', (e) => {
    const typing = /^(INPUT|SELECT|TEXTAREA)$/.test(e.target.tagName);
    if (e.key === 'Escape' && e.target.tagName !== 'INPUT') { const o = anyDialog(); if (o && !o.querySelector('.btns:empty')) { shut(o); return; } if (ui.open) openGame(null); }
    // the library by keyboard: arrows move the ring, Enter or Space opens the game it is on
    if (lib && !typing && !anyDialog() && !e.ctrlKey && !e.altKey && !e.metaKey) {
      if (ARROWS[e.key]) { e.preventDefault(); moveCursor(ARROWS[e.key][0], ARROWS[e.key][1]); }
      else if ((e.key === 'Enter' || e.key === ' ') && ui.cursor && e.target.tagName !== 'BUTTON') { e.preventDefault(); ui.keys = true; openGame(ui.open === ui.cursor ? null : ui.cursor); }
    }
    if ((e.key === 'F5' || (e.ctrlKey && e.key === 'r')) && !running) { e.preventDefault(); scan(); }
  });

  // a gamepad moves the same ring: d-pad or the left stick, A opens, B closes. It is read
  // only while one is connected, once a frame.
  let padRaf = 0, padHeld = '', padNext = 0;
  function padLoop(t) {
    const p = [...navigator.getGamepads()].find(Boolean);
    if (!p) { padRaf = 0; return; }
    padRaf = requestAnimationFrame(padLoop);
    const b = (i) => !!(p.buttons[i] && p.buttons[i].pressed), ax = p.axes || [];
    const k = b(14) || ax[0] < -0.5 ? 'L' : b(15) || ax[0] > 0.5 ? 'R' : b(12) || ax[1] < -0.5 ? 'U' : b(13) || ax[1] > 0.5 ? 'D' : b(0) ? 'A' : b(1) ? 'B' : '';
    if (!k) { padHeld = ''; return; }
    if (k === padHeld && t < padNext) return;
    const again = k === padHeld; padNext = t + (again ? 110 : 320); padHeld = k;
    if (!lib || anyDialog()) return;
    if (k === 'A') { if (!again && ui.cursor) { ui.keys = true; openGame(ui.open === ui.cursor ? null : ui.cursor); } }
    else if (k === 'B') { if (!again && ui.open) openGame(null); }
    else moveCursor(k === 'L' ? -1 : k === 'R' ? 1 : 0, k === 'U' ? -1 : k === 'D' ? 1 : 0);
  }
  window.addEventListener('gamepadconnected', () => { if (!padRaf) padRaf = requestAnimationFrame(padLoop); });

  async function start() {
    started = true;
    if (!H.native) { $('main').innerHTML = '<div class="waiting"><h2>GBAdhoc XMB</h2><p>This page is the inside of GBAdhoc-XMB.exe. Run the app to use it.</p></div>'; ui.scanning = false; return; }
    hello = await H.call('hello');
    // the faces the icon painter draws with: asked for now, not waited for (the painter waits itself)
    ['800 19px "Shippori Mincho"', '700 27px "Shippori Mincho"', '800 8px Inter', '500 12px "JetBrains Mono"'].forEach(f => document.fonts.load(f).catch(() => {}));
    const st = hello.store || {};
    if (st.prefs) Object.assign(prefs, st.prefs);
    delete prefs.palette;   // a colour theme saved by an older version (Mono, Graphite, ...): Woodblock is the only one
    if (!Array.isArray(prefs.folders)) prefs.folders = [];
    if (st.queue && st.queue.ids && st.queue.ids.length) { queueState = st.queue; queueState.paused = true; }
    $('ver').textContent = 'GBAdhoc XMB ' + hello.version;
    onPrefs(); onlineLoop(); pollOnline().then(() => { if (onView.autoHost && !(onSt && onSt.running)) startHosting(); });
    // GBAdhoc Link starts by itself when the PSP shows up in USB (via PC) mode (default on)
    H.call('usbAuto', { on: !(prefs.usb && prefs.usb.auto === false) }).then(() => H.call('usbStatus')).then(s => { usbSt = s; if (O.usbPresent(s)) usbSeenAt = Date.now(); render(); }).catch(() => {});
    refreshUsbPlan();
    setTheme(prefs.theme || (hello.dark ? 'dark' : 'light'));
    X.netStatus().then(n => { netInfo = n; render(); });
    await scan();
    if (queueState && queueHere() && !X.games.some(g => g.id === queueState.ids[queueState.at])) { queueState = null; saveQueue(); render(); }
    runDemo();
  }

  // demo deep links (screenshots and tests): ?demo=insp:<title words> | picker:.. | make:.. | queue | settings | art | light
  function runDemo() {
    const md = /[?&]mode=(dark|light)/.exec(location.search);
    if (md) { setTheme(md[1]); render(); }
    const demo = /[?&]demo=([a-z]+)(?::([^&]+))?/.exec(location.search);
    if (!demo) return;
    const want = decodeURIComponent(demo[2] || '').toLowerCase();
    const g = X.games.find(x => want && (X.state[x.id].title + ' ' + x.file).toLowerCase().includes(want)) || X.games[0];
    if (demo[1] === 'light') setTheme('light');
    if (demo[1] === 'settings') { ui.view = 'settings'; refreshSettings(); }
    if (demo[1] === 'online' || demo[1] === 'usb') { ui.view = 'online'; pollOnline(); }
    if (demo[1] === 'art') { ui.view = 'art'; refreshNet(); }
    if (demo[1] === 'xmb') ui.view = 'xmb';
    if (demo[1] === 'attn') ui.view = 'attn';
    if (g && ['insp', 'picker', 'make', 'light', 'fetch'].includes(demo[1])) ui.open = g.id;
    render();
    if (!g) return;
    if (demo[1] === 'picker') pickerSheet(g, 'icon');
    if (demo[1] === 'make') makeFlow(g);
    if (demo[1] === 'fetch') fetchFlow(g);
    if (demo[1] === 'queue') runQueue(X.games.filter(x => x.recognised && !x.entry && !x.orphan), 'make', 0, false);
  }

  window.DESK = { ui, render, go, openGame, moveCursor, transit, setTheme, get lib() { return lib; }, startHosting, stopHosting, netCheck, pollOnline, get online() { return onSt; },
    get usb() { return usbSt; }, set usb(v) { usbSt = v; paintUsb(); renderRail(); statusbar(); }, get usbPlan() { return usbPlan; }, set usbPlan(v) { usbPlan = v; paintUsb(); }, usbAction, refreshUsbPlan, paintUsb, get onlineCheck() { return onCheck; }, onView, scan, runQueue, resumeQueue, makeFlow, fetchFlow, pickerSheet, get running() { return running; }, get queueState() { return queueState; } };
  start().catch(e => { ui.scanning = false; toast(e.message, 'bad'); render(); });
})();
