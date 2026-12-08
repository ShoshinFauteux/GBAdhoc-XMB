/* e2e.js -- driven by test_app.sh: the real app (host + UI) on a fake PSP.
   Loaded with --script before the page; runs the test named by ?test= and sends
   the outcome to the host (testResult), which writes it to --result and quits. */
(function () {
  'use strict';
  const T = /[?&]test=([a-z]+)/.exec(location.search);
  if (!T) return;
  const out = { test: T[1], checks: [], fail: 0 };
  const check = (name, ok, got) => { out.checks.push({ name, ok: !!ok, got: got === undefined ? null : got }); if (!ok) out.fail++; };
  const wait = (f, ms) => new Promise((res, rej) => { const t0 = Date.now(); const iv = setInterval(() => { let v = false; try { v = f(); } catch (e) { /* not yet */ } if (v) { clearInterval(iv); res(v); } else if (Date.now() - t0 > (ms || 30000)) { clearInterval(iv); rej(new Error('timeout')); } }, 100); });
  // the window is off every monitor in a test run (XMB_TEST_OFFSCREEN): the page must still be
  // a shown one, with full-rate timers, or the run is not the app's real behaviour
  let hidden = document.visibilityState === 'hidden' ? 'at load' : '';
  document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden' && !hidden) hidden = 'during the test'; });
  const done = () => { check('the page was never hidden', !hidden, hidden); return window.HOST.call('testResult', out); };
  const byFile = (f) => window.XMB.games.find(g => g.file === f);
  const summary = () => window.XMB.games.map(g => ({ file: g.file, title: window.XMB.state[g.id].title, status: window.XMB.status(g).key, recognised: g.recognised, how: g.how, hack: !!g.hack, nointro: g.nointro, entry: g.entry ? g.entry.folder : null, rom: g.launchRom }));

  async function main() {
    const X = window.XMB, D = window.DESK;
    const games = X.games.filter(g => !g.orphan);
    check('nine ROMs found', games.length === 9, games.length);
    check('eight recognised', games.filter(g => g.recognised).length === 8, games.filter(g => g.recognised).length);
    check('the unknown ROM is not recognised', byFile('mygame_final2 (1).gba') && !byFile('mygame_final2 (1).gba').recognised);
    check('Emerald is in the XMB', X.status(byFile('Pokemon - Emerald Version (USA, Europe).gba')).key === 'inxmb');
    check('Mario Kart entry: ROM moved', X.status(byFile('Mario Kart - Super Circuit (USA).gba')).key === 'moved');
    check('MonoMyth is a hack', byFile('Pokemon MonoMyth v1.2.gba').hack, byFile('Pokemon MonoMyth v1.2.gba').base);
    check('FE Morrow is a hack of Sacred Stones', /Sacred Stones/.test(byFile("Fire Emblem - The Morrow's Golden Country.gba").base), byFile("Fire Emblem - The Morrow's Golden Country.gba").base);
    check('Crystal is GBC', byFile('Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc').system === 'GBC');
    check('Emerald title', X.state[byFile('Pokemon - Emerald Version (USA, Europe).gba').id].title === 'Pokemon Emerald');
    check('Crystal title', X.state[byFile('Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc').id].title === 'Pokemon Crystal');
    check('Emerald has its save', byFile('Pokemon - Emerald Version (USA, Europe).gba').save);
    check('subfolder ROM path', byFile('Mario Kart - Super Circuit (USA).gba').launchRom === 'racing/Mario Kart - Super Circuit (USA).gba');
    // GBAdhoc 4.6 folders: roms/GBA, roms/GB, roms/GBC; saves/ and states/ are not ROMs
    check('roms/GBA ROM path', byFile('Kirby & The Amazing Mirror (USA).gba').launchRom === 'GBA/Kirby & The Amazing Mirror (USA).gba', byFile('Kirby & The Amazing Mirror (USA).gba').launchRom);
    check('roms/GBC ROM path', byFile('Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc').launchRom === 'GBC/Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc');
    check('roms/GB ROM path', byFile('Tetris (World) (Rev 1).gb').launchRom === 'GB/Tetris (World) (Rev 1).gb');
    check('nothing from saves/ or states/', !X.games.some(g => /Decoy|Not a game/.test(g.file)), X.games.map(g => g.file));
    check("a save in GBAdhoc's saves/ folder (saves/GBA, saves/GB)", byFile('Kirby & The Amazing Mirror (USA).gba').save && byFile('Tetris (World) (Rev 1).gb').save);
    check('saves/ mirrors roms/: saves/racing/, saves/hacks/', byFile('Mario Kart - Super Circuit (USA).gba').save && byFile('Pokemon MonoMyth v1.2.gba').save);
    check("a save under another folder than the ROM's is not its save", !byFile('Golden Sun (USA, Europe).gba').save);
    check('own box art for a roms/GBA ROM', !!byFile('Kirby & The Amazing Mirror (USA).gba').ownBoxart);
    // make all: the 3rd write is "unplugged" (XMB_FAULT=eboot@3); the queue must stop there and resume there
    const todo = X.games.filter(g => g.recognised && !g.entry && !g.orphan);
    check('six to make', todo.length === 6, todo.length);
    D.runQueue(todo, 'make', 0, false);
    await wait(() => !D.running, 60000);
    const q = D.queueState;
    check('queue paused by the unplug', q && q.paused, q);
    check('paused at the third game', q && q.at === 2, q && q.at);
    check('two made before it', X.games.filter(g => g.entry).length === 4, X.games.filter(g => g.entry).length);
    D.resumeQueue();
    await wait(() => !D.running && !D.queueState, 60000);
    // (Resume reads the PSP again: the games are new objects, found by their ids)
    const after = todo.map(t => X.games.find(g => g.id === t.id));
    check('all six made after resume', after.every(g => g && !!g.entry), todo.filter((t, i) => !after[i] || !after[i].entry).map(g => g.file));
    // fix the moved ROM's entry
    const mk = byFile('Mario Kart - Super Circuit (USA).gba');
    const ok = await X.repairEntry(mk);
    check('Mario Kart entry updated', ok);
    // remove one
    const tet = byFile('Tetris (World) (Rev 1).gb');
    await X.removeEntry(tet);
    check('Tetris entry removed', !tet.entry);
    await D.scan();
    check('after rescan: Mario Kart no longer moved', X.status(byFile('Mario Kart - Super Circuit (USA).gba')).key === 'inxmb');
    check('after rescan: Tetris not in XMB', !byFile('Tetris (World) (Rev 1).gb').entry);
    check('after rescan: 7 entries', X.games.filter(g => g.entry).length === 7, X.games.filter(g => g.entry).length);
    out.games = summary();
  }

  async function scanonly() {
    out.games = summary();
    out.recovered = window.XMB.storage.recovered;
  }

  async function makeone() {
    // write one entry; the host may be told to fail it (XMB_FAULT)
    const X = window.XMB;
    const g = byFile('Kirby & The Amazing Mirror (USA).gba');
    const r = await X.makeEntry(g, null, {});
    out.code = r.code || 'ok';
    out.steps = r.steps.map(s => s.msg);
  }

  async function nopsp() {
    const X = window.XMB;
    check('no PSP: disconnected', X.scenario.pspDisconnected);
    check('no PSP: waiting screen', !!document.querySelector('.waiting'));
    // test_app.sh saved settings from an older version for this case: the Mono theme, light window
    const D = window.DESK, root = document.documentElement, win = document.getElementById('win');
    check('saved Mono theme: the app is Woodblock', root.dataset.theme === 'woodblock', root.dataset.theme);
    check('saved Mono theme: forgotten, the light window kept', !('palette' in X.prefs) && X.prefs.theme === 'light' && win.dataset.theme === 'light', JSON.stringify(X.prefs));
    const cs = getComputedStyle(win);
    check('Woodblock by day: paper ground, ink text, the paper title card',
      cs.getPropertyValue('--bg').trim() === '#ebe2cb' && cs.getPropertyValue('--text').trim() === '#25213b' && cs.getPropertyValue('--cbg').trim() === '#efe7d2',
      [cs.getPropertyValue('--bg'), cs.getPropertyValue('--text'), cs.getPropertyValue('--cbg')].join(' '));
    D.setTheme('dark');
    check('Woodblock by night: the dark ground, moon cream, the dark title card',
      cs.getPropertyValue('--bg').trim() === '#0e0e13' && cs.getPropertyValue('--accent').trim() === '#efe6cf' && cs.getPropertyValue('--cbg').trim() === '#1b1a26',
      [cs.getPropertyValue('--bg'), cs.getPropertyValue('--accent'), cs.getPropertyValue('--cbg')].join(' '));
    D.setTheme('light');
    D.ui.view = 'settings'; D.render();
    const page = document.querySelector('#main .page');
    check('Settings: no theme to choose', !!page && /Downloaded art cache/.test(page.textContent) && !document.querySelector('#palette, .themes, [data-p=mono], [data-p=graphite]') && !/Mono|Graphite|Theme/.test(page.textContent), page ? page.textContent.slice(0, 80) : 'no page');
    check('Dark and Light are the only choice', [...document.querySelectorAll('#theme button')].map(b => b.dataset.t).join() === 'dark,light');
  }

  async function full() {
    const X = window.XMB;
    check('stick full detected', X.scenario.stickFull);
    check('full banner', /is full/.test(document.getElementById('banners').textContent));
    check('make disabled', document.getElementById('makeall').disabled);
    const r = await X.makeEntry(byFile('Golden Sun (USA, Europe).gba'), null, {});
    check('make refused: nospace', r.code === 'nospace', r.code);
  }

  async function exists() {
    // a non-entry folder with the entry's name is never replaced: the entry takes the next
    // free name (_2), as the PSP app does
    const X = window.XMB;
    const g = byFile('Golden Sun (USA, Europe).gba');   // test_app.sh put another program in XMB_Golden_Sun
    const r = await X.makeEntry(g, null, {});
    check('Golden Sun made beside the other program, as XMB_Golden_Sun_2', r.ok && g.entry && g.entry.folder === 'XMB_Golden_Sun_2', g.entry ? g.entry.folder : r.code);
  }

  async function unplug() {
    // test_app.sh pulls the fake PSP (renames its PSP folder) after the first entry
    // and puts it back a few seconds later
    const X = window.XMB, D = window.DESK;
    const todo = X.games.filter(g => g.recognised && !g.entry && !g.orphan);
    D.runQueue(todo, 'make', 0, false);
    await wait(() => D.queueState && D.queueState.paused && !D.running, 90000);
    out.pausedAt = D.queueState.at;
    check('the queue stopped at the unplug', D.queueState.at >= 1 && D.queueState.at < todo.length, D.queueState.at);
    check('the banner says so', /disconnected/i.test(document.getElementById('drawer').textContent + document.getElementById('banners').textContent));
    await wait(() => !X.scenario.pspDisconnected && !D.ui.scanning, 90000);
    check('the PSP was picked up again', true);
    await D.resumeQueue();
    await wait(() => !D.running && !D.queueState, 90000);
    const ids = new Set(todo.map(g => g.id));
    const now = X.games.filter(g => ids.has(g.id));
    check('every game made after the resume', now.length === todo.length && now.every(g => !!g.entry), now.filter(g => !g.entry).map(g => g.file));
  }

  async function resumescan() {
    // test_app.sh pulls the fake PSP after the first entry; while it is away "the PSP app"
    // makes Tetris's entry (folder Tetris), then the PSP is put back.  The page sees it come
    // back through a devices call of its own, as the drawer's 2 s poll often does first, so
    // the host sends no event and nothing has rescanned when Resume is pressed
    const X = window.XMB, D = window.DESK, H = window.HOST;
    const todo = X.games.filter(g => g.recognised && !g.entry && !g.orphan);
    check('Tetris is in the queue', todo.some(g => g.file === 'Tetris (World) (Rev 1).gb'));
    D.runQueue(todo, 'make', 0, false);
    await wait(() => D.queueState && D.queueState.paused && !D.running, 90000);
    check('the queue stopped at the unplug', D.queueState.at >= 1 && D.queueState.at < todo.length, D.queueState.at);
    let back = false;
    const t0 = Date.now();
    while (!back && Date.now() - t0 < 90000) {
      back = (await H.call('devices')).some(d => !d.lab);
      if (!back) await new Promise(r => setTimeout(r, 100));
    }
    check('the PSP is back', back);
    await D.resumeQueue();
    await wait(() => !D.running && !D.queueState, 90000);
    const tet = byFile('Tetris (World) (Rev 1).gb');
    check("Tetris: the PSP app's entry is its entry, no second one", tet && tet.entry && tet.entry.folder === 'Tetris', tet && tet.entry && tet.entry.folder);
    check('one row for Tetris', X.games.filter(g => g.file === 'Tetris (World) (Rev 1).gb').length === 1);
    const ids = new Set(todo.map(g => g.id));
    check('every game has an entry after the resume', X.games.filter(g => ids.has(g.id)).every(g => !!g.entry), X.games.filter(g => ids.has(g.id) && !g.entry).map(g => g.file));
  }

  async function twinentry() {
    // test_app.sh: a second entry for Emerald (Pokemon_Emerald, as the PSP app names it) beside
    // XMB_Pokemon_Emerald: its ROM is there, so it is a second entry, not a missing ROM
    const X = window.XMB;
    const em = X.games.filter(g => g.file === 'Pokemon - Emerald Version (USA, Europe).gba');
    const o = em.find(g => g.orphan), real = em.find(g => !g.orphan);
    check('Emerald: its game and one more entry', em.length === 2 && !!o && !!real, em.map(g => !!g.orphan));
    check('the second entry names the other', !!o && !!real && !!real.entry && o.twin === real.entry.folder, o && o.twin);
    check("it is called a second entry, not 'ROM missing'", !!o && X.status(o).label === 'Second entry', o && X.status(o).label);
    out.games = summary();
  }

  // ---- Categories Lite (GitHub issue #1): GBAdhoc and entries in category folders ----
  const param = (k) => decodeURIComponent((new RegExp('[?&]' + k + '=([^&]*)').exec(location.search) || [0, ''])[1]);
  const entryFolder = (f) => { const g = byFile(f); return g && g.entry ? g.entry.folder : null; };

  async function category() {
    // test_app.sh: make_fakepsp.py --category CAT --app-category CAT_Tools; Emerald's entry made
    // in CAT, Mario Kart's (ROM moved) at the top of PSP/GAME
    const X = window.XMB, D = window.DESK, cat = param('cat');
    check('GBAdhoc found in the category', X.storage.gbadhoc === 'PSP/GAME/' + cat + '/GBAdhoc', X.storage.gbadhoc);
    check('nine ROMs found', X.games.filter(g => !g.orphan).length === 9, X.games.filter(g => !g.orphan).length);
    check('Emerald: its entry in the category', entryFolder('Pokemon - Emerald Version (USA, Europe).gba') === cat + '/XMB_Pokemon_Emerald', entryFolder('Pokemon - Emerald Version (USA, Europe).gba'));
    check('Emerald is in the XMB', X.status(byFile('Pokemon - Emerald Version (USA, Europe).gba')).key === 'inxmb');
    check('Mario Kart: its entry at the top, ROM moved', entryFolder('Mario Kart - Super Circuit (USA).gba') === 'XMB_Mario_Kart_Super_Circuit' && X.status(byFile('Mario Kart - Super Circuit (USA).gba')).key === 'moved');
    check("the app's custom pictures, from its category folder", X.customs.length === 2, X.customs.map(c => c.path));
    check('nothing found inside a game folder (SOMEAPP/XMB_Decoy)', !X.games.some(g => g.entry && /^SOMEAPP\//i.test(g.entry.folder)) &&
      !X.games.find(g => g.file === 'Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc').entry, X.games.filter(g => g.entry).map(g => g.entry.folder));
    check('Golden Sun uses its custom icon', X.state[byFile('Golden Sun (USA, Europe).gba').id].icon.kind === 'custom');
    // a new entry: beside GBAdhoc, in its category, <category>/<name> in 30 characters
    const k = byFile('Kirby & The Amazing Mirror (USA).gba');
    const r = await X.makeEntry(k, null, {});
    check('Kirby made', r.ok, r.code);
    out.kirby = k.entry ? k.entry.folder : null;
    check('Kirby: in the category', !!out.kirby && out.kirby.startsWith(cat + '/'), out.kirby);
    const leaf = (out.kirby || '').split('/').pop();
    check('Kirby: <category>/<name> in 30 characters (8 at least)', leaf.length >= 8 && leaf.length <= Math.max(8, 30 - new TextEncoder().encode(cat).length), out.kirby);
    // updates stay where the entry is
    check('Emerald updated', await X.repairEntry(byFile('Pokemon - Emerald Version (USA, Europe).gba')));
    check('Mario Kart updated', await X.repairEntry(byFile('Mario Kart - Super Circuit (USA).gba')));
    await D.scan();
    check('after rescan: Emerald still in its category', entryFolder('Pokemon - Emerald Version (USA, Europe).gba') === cat + '/XMB_Pokemon_Emerald');
    check('after rescan: Mario Kart still at the top, not moved', entryFolder('Mario Kart - Super Circuit (USA).gba') === 'XMB_Mario_Kart_Super_Circuit' && X.status(byFile('Mario Kart - Super Circuit (USA).gba')).key === 'inxmb');
    check('after rescan: Kirby found', entryFolder('Kirby & The Amazing Mirror (USA).gba') === out.kirby);
    // removed from a category
    await X.removeEntry(byFile('Pokemon - Emerald Version (USA, Europe).gba'));
    await D.scan();
    check('after rescan: Emerald removed', !byFile('Pokemon - Emerald Version (USA, Europe).gba').entry);
    check('after rescan: 2 entries', X.games.filter(g => g.entry).length === 2, X.games.filter(g => g.entry).length);
    out.games = summary();
  }

  async function gbmoved() {
    // test_app.sh made Emerald's and Mario Kart's entries, then moved GBAdhoc into CAT_Emulators
    const X = window.XMB, D = window.DESK;
    const em = () => byFile('Pokemon - Emerald Version (USA, Europe).gba');
    check('GBAdhoc found where it is now', X.storage.gbadhoc === 'PSP/GAME/CAT_Emulators/GBAdhoc', X.storage.gbadhoc);
    check('nine ROMs found', X.games.filter(g => !g.orphan).length === 9, X.games.filter(g => !g.orphan).length);
    check('Emerald: GBAdhoc moved', em().entry && em().entry.gbMoved && X.status(em()).key === 'moved' && X.status(em()).label === 'GBAdhoc moved', X.status(em()));
    check('Emerald: its ROM is fine', em().entry && !em().entry.romMoved);
    check('Emerald: launch.ini still names the old place', em().entry && em().entry.gbWas === 'PSP/GAME/GBAdhoc', em().entry && em().entry.gbWas);
    check('Emerald updated', await X.repairEntry(em()));
    const k = byFile('Kirby & The Amazing Mirror (USA).gba');
    const r = await X.makeEntry(k, null, {});
    out.kirby = k.entry ? k.entry.folder : null;
    check('a new entry goes beside GBAdhoc', r.ok && out.kirby === 'CAT_Emulators/XMB_Kirby_The_Ama', out.kirby);
    await D.scan();
    check('after rescan: Emerald in the XMB, at the top still', X.status(em()).key === 'inxmb' && em().entry.folder === 'XMB_Pokemon_Emerald', X.status(em()));
    out.games = summary();
  }

  async function collide() {
    // test_app.sh made PSP/GAME/XMB_Golden_Sun a category (another homebrew and Tetris's entry in it)
    const X = window.XMB, D = window.DESK;
    const tet = () => byFile('Tetris (World) (Rev 1).gb');
    check('Tetris: its entry in the category XMB_Golden_Sun', tet().entry && tet().entry.folder === 'XMB_Golden_Sun/XMB_Tetris', tet().entry && tet().entry.folder);
    check('Golden Sun has no entry', !byFile('Golden Sun (USA, Europe).gba').entry);
    const gs = byFile('Golden Sun (USA, Europe).gba');
    const r = await X.makeEntry(gs, null, {});
    check('Golden Sun: the category is never written into (XMB_Golden_Sun_2)', r.ok && gs.entry && gs.entry.folder === 'XMB_Golden_Sun_2', gs.entry ? gs.entry.folder : r.code);
    await X.removeEntry(tet());
    await D.scan();
    check('after rescan: Tetris removed from the category', !tet().entry);
    out.games = summary();
  }

  async function gotwo() {
    // a PSP Go: GBAdhoc in CAT_Emu on the internal storage (this device), Emerald's entry in
    // CAT_GBA on the Memory Stick (the other one), and Tetris's at the top there, made when
    // GBAdhoc was in PSP/GAME/GBAdhoc (it moved)
    const X = window.XMB, D = window.DESK;
    const em = () => byFile('Pokemon - Emerald Version (USA, Europe).gba');
    const tet = () => byFile('Tetris (World) (Rev 1).gb');
    const ms = () => (X.devices.find(d => d.kind === 'ms0') || {}).id;
    check('internal storage, GBAdhoc in CAT_Emu', X.storage.kind === 'ef0' && X.storage.gbadhoc === 'PSP/GAME/CAT_Emu/GBAdhoc', X.storage.kind + ' ' + X.storage.gbadhoc);
    check("Emerald: its entry on the Memory Stick's CAT_GBA", em().entry && em().entry.folder === 'CAT_GBA/XMB_Pokemon_Emerald' && em().entry.dev === ms() && ms() !== X.storage.id, em().entry);
    check('Emerald is in the XMB (GBAdhoc found on the other storage)', X.status(em()).key === 'inxmb', X.status(em()));
    check("Tetris: its entry on the Memory Stick, GBAdhoc moved", tet().entry && tet().entry.dev === ms() && tet().entry.gbMoved && X.status(tet()).label === 'GBAdhoc moved', tet().entry);
    // Update entry . fix path: launch.ini rewritten where the entry is, not copied beside GBAdhoc
    check('Tetris updated', await X.repairEntry(tet()));
    check('Tetris: still on the Memory Stick, same folder', tet().entry && tet().entry.dev === ms() && tet().entry.folder === 'XMB_Tetris', tet().entry);
    const ru = await X.makeEntry(em(), null, { replace: true });
    check('Emerald updated', ru.ok, ru.steps.map(s => s.msg));
    check('Emerald: still in CAT_GBA on the Memory Stick', em().entry && em().entry.dev === ms() && em().entry.folder === 'CAT_GBA/XMB_Pokemon_Emerald', em().entry);
    const k = byFile('Kirby & The Amazing Mirror (USA).gba');
    const r = await X.makeEntry(k, null, {});
    out.kirby = k.entry ? k.entry.folder : null;
    check('Kirby made beside GBAdhoc', r.ok && out.kirby === 'CAT_Emu/XMB_Kirby_The_Amazing_M' && k.entry.dev === X.storage.id, out.kirby);
    await D.scan();
    check('after rescan: no entry without its ROM (no copy left behind)', X.games.filter(g => g.orphan).length === 0, X.games.filter(g => g.orphan).map(g => g.folder + '@' + g.entry.dev));
    check('after rescan: Tetris in the XMB, on the Memory Stick', X.status(tet()).key === 'inxmb' && tet().entry.dev === ms() && !tet().entry.gbMoved, tet().entry);
    check('after rescan: Emerald in the XMB, on the Memory Stick', X.status(em()).key === 'inxmb' && em().entry.dev === ms(), em().entry);
    await X.removeEntry(em());
    await D.scan();
    check("after rescan: Emerald's entry removed from the Memory Stick", !em().entry);
    check('after rescan: Kirby in the XMB', X.status(byFile('Kirby & The Amazing Mirror (USA).gba')).key === 'inxmb');
    out.games = summary();
  }

  async function dedupe() {
    // test_app.sh: GBAdhoc in a category of 20 bytes ("CAT_Game Boy Advance": entry names cut to
    // 10), four Need for Speed games in roms/lib (all asking for XMB_Need_f), Pokemon MonoMyth and
    // Crystal (both XMB_Pokemo); Tetris's name and its _2.._99 all taken by other folders.  A new
    // entry never replaces another game's (verifier r2, F1): the Make button and "Make all"
    const X = window.XMB, D = window.DESK, cat = param('cat');
    const sleep = (ms) => new Promise(res => setTimeout(res, ms));
    const nfs = X.games.filter(g => /^Need for Speed/.test(g.file) && !g.orphan);
    check('four Need for Speed games', nfs.length === 4, nfs.map(g => g.file));
    const asked = nfs.map(g => X.folderFor(X.state[g.id].title));
    check('all four ask for one folder name', asked.every(f => f === cat + '/XMB_Need_f'), asked);
    for (const g of nfs.slice(0, 2)) {
      // the Inspector's Make button; its hint names the folder the entry gets
      const planned = X.folderPlanned(X.state[g.id].title, g);
      D.makeFlow(g, false);
      await sleep(300);
      await wait(() => !D.running, 60000);
      check('Make button: ' + X.state[g.id].title + ' in ' + planned, g.entry && g.entry.folder === planned, g.entry && g.entry.folder);
    }
    check('the second one is _2', nfs[1].entry && nfs[1].entry.folder === cat + '/XMB_Need_2', nfs[1].entry && nfs[1].entry.folder);
    const todo = X.games.filter(g => !g.entry && !g.orphan);
    out.todo = todo.map(g => X.state[g.id].title);
    D.runQueue(todo, 'make', 0, false);
    await sleep(300);
    await wait(() => !D.running && !D.queueState, 180000);
    const tet = byFile('Tetris (World) (Rev 1).gb');
    const row = [...document.querySelectorAll('#drawer .qr')].find(q => q.querySelector('.t').textContent === X.state[tet.id].title);
    check('Make all: Tetris refused, every name taken, and said so', !tet.entry && !!row && /\bbad\b/.test(row.className) && /folder name/.test(row.textContent), row && row.textContent);
    await D.scan();
    const mine = X.games.filter(g => !g.orphan);
    const missing = mine.filter(g => !g.entry && g.file !== tet.file).map(g => g.file);   // the scan made new game objects
    check('after rescan: every game but Tetris has its own entry, Tetris none', missing.length === 0 && !byFile(tet.file).entry, missing);
    const folders = mine.filter(g => g.entry).map(g => g.entry.folder.toLowerCase());
    check('after rescan: no two games share a folder', new Set(folders).size === folders.length, folders);
    const nf = nfs.map(g => byFile(g.file)).map(g => g.entry && g.entry.folder).sort();
    check('Need for Speed: XMB_Need_f, _2, _3, _4', JSON.stringify(nf) === JSON.stringify(['', '_2', '_3', '_4'].map(s => cat + '/XMB_Need' + (s || '_f')).sort()), nf);
    const pk = ['hacks/Pokemon MonoMyth v1.2.gba', 'GBC/Pokemon - Crystal Version (USA, Europe) (Rev 1).gbc'].map(r => X.games.find(g => g.launchRom === r)).map(g => g && g.entry && g.entry.folder).sort();
    check('MonoMyth and Crystal: XMB_Pokemo and XMB_Poke_2', JSON.stringify(pk) === JSON.stringify([cat + '/XMB_Poke_2', cat + '/XMB_Pokemo'].sort()), pk);
    out.games = summary();
  }

  async function gotwoboth() {
    // a PSP Go with GBAdhoc on both storages: the Memory Stick (shown) has its own in CAT_Emu,
    // and Tetris's entry there names PSP/GAME/GBAdhoc, which only the internal storage has.  The
    // launcher (the entry's storage, then the other) starts that one (verifier r2, N3)
    const X = window.XMB;
    const tet = byFile('Tetris (World) (Rev 1).gb');
    check('the Memory Stick shown, its GBAdhoc in CAT_Emu', X.storage.kind === 'ms0' && X.storage.gbadhoc === 'PSP/GAME/CAT_Emu/GBAdhoc', X.storage.kind + ' ' + X.storage.gbadhoc);
    check('Tetris: its entry on the Memory Stick', tet && tet.entry && tet.entry.dev === X.storage.id && tet.entry.folder === 'XMB_Tetris', tet && tet.entry);
    check("Tetris: in the XMB, not 'GBAdhoc moved' (found on the internal storage)", tet && tet.entry && !tet.entry.gbMoved && X.status(tet).key === 'inxmb', tet && X.status(tet));
    out.games = summary();
  }

  async function updateone() {
    // update one entry where it is, Tetris's or the game named by &rom= (the start of its
    // file name); the host may be told to fail it (XMB_FAULT)
    const X = window.XMB, want = param('rom') || 'Tetris';
    const g = X.games.find(x => x.entry && !x.orphan && x.file.startsWith(want));
    check(want + ' has an entry', !!g);
    if (!g) return;
    const r = await X.makeEntry(g, null, { replace: true });
    out.code = r.code || 'ok';
    out.dev = g.entry && g.entry.dev;
    out.steps = r.steps.map(s => s.msg);
  }

  // ---- the Online tab (tests/online/test_online.sh): the real app hosts the relay on
  // loopback, the router is fake_igd.py, and the shell starts two simulated consoles
  const txt = (sel) => { const e = document.querySelector(sel); return e ? e.textContent : ''; };
  const click = (sel) => document.querySelector(sel).click();
  async function hostAndWait(verdict) {
    const D = window.DESK;
    D.onView.port = Number((/[?&]port=(\d+)/.exec(location.search) || [0, 37440])[1]);
    D.ui.view = 'online'; D.render();
    check('Online tab: title', txt('.tools h1') === 'Online play', txt('.tools h1'));
    check('Online tab: not hosting at first', txt('#on-pill') === 'Not hosting' && txt('#on-host') === 'Host online room', txt('#on-pill'));
    check('Online tab: the no-game-files note', /No game files pass through this PC/.test(txt('#on-nofiles')));
    check('Online tab: firewall explained', /never changes firewall settings/.test(txt('.opage')));
    click('#on-host');
    await wait(() => D.online && D.online.running, 10000);
    await new Promise(r => setTimeout(r, 300));
    check('hosting after Host', txt('#on-pill') === 'Hosting' && txt('#on-host') === 'Stop hosting', txt('#on-pill'));
    check('the rail says Live', /Live/.test(txt('#nav-online')));
    check('the status bar says hosting', /Hosting online/.test(txt('#statusbar')));
    await wait(() => D.online.verdict === verdict, 15000).catch(() => null);
    check('verdict ' + verdict, D.online.verdict === verdict, D.online.verdict);
    await new Promise(r => setTimeout(r, 1200));
    out.upnp = D.online.upnp; out.verdict = D.online.verdict; out.note = txt('.onote');
  }
  async function stopAndCheck() {
    const D = window.DESK;
    click('#on-host');
    await wait(() => D.online && !D.online.running, 20000);
    await new Promise(r => setTimeout(r, 300));
    check('stopped', txt('#on-pill') === 'Not hosting' && txt('#on-host') === 'Host online room', txt('#on-pill'));
    check('the rail no longer says Live', !/Live/.test(txt('#nav-online')));
  }
  async function online() {
    const D = window.DESK;
    await hostAndWait('open');
    check('note: ports open via UPnP', /UDP \d+-\d+ open via UPnP/.test(out.note), out.note);
    check('the public address is hidden', !/203\.0\.113\.7/.test(txt('#on-live')));
    click('[data-showpub]');
    check('Show reveals it', /203\.0\.113\.7/.test(txt('#on-live')));
    // test_online.sh starts two simulated consoles against this port now
    await wait(() => D.online.rooms.some(r => r.players.length === 2 && r.players.every(p => p.pingMs >= 0)), 45000).catch(() => null);
    const r = D.online.rooms.find(x => x.players.length === 2);
    check('a room with two players', !!r, D.online.rooms);
    await new Promise(res => setTimeout(res, 1100));
    const row = r && document.querySelector(`.oroom[data-code="${r.code}"]`);
    check('the room is drawn with its code', !!row && row.querySelector('.ocode').textContent === r.code);
    check('two player rows with a ping', !!row && row.querySelectorAll('tbody tr').length === 2 && /\d+ ms/.test(row.textContent), row && row.textContent);
    out.room = r;
    click('#on-logbox summary');
    check('the log lists the join', /joined room/.test(txt('#on-log')), txt('#on-log').slice(0, 400));
    if (/[?&]hold=1/.test(location.search)) await new Promise(res => setTimeout(res, 4000));
    click('#on-check');
    await wait(() => D.onlineCheck && !D.onView.checking, 20000);
    check('network check: router found', D.onlineCheck.upnp.state === 'found' && /Fake Router/.test(txt('#on-checkres')), D.onlineCheck.upnp);
    check('network check: verdict', /Can host for the internet/.test(txt('#on-checkres')), txt('#on-checkres'));
    out.check = D.onlineCheck;
    await stopAndCheck();
  }
  async function onlinecgnat() {
    await hostAndWait('cgnat');
    check('CGNAT explained', /carrier-grade NAT/.test(out.note), out.note);
    check('the shared relay suggested', /relay\.rayquaza\.ca/.test(out.note));
    await stopAndCheck();
  }
  async function onlinenoupnp() {
    await hostAndWait('lan-only');
    check('no router explained', /didn.t open a port/.test(out.note) && /No UPnP router answered/.test(out.note), out.note);
    check('the shared relay suggested', /relay\.rayquaza\.ca/.test(out.note));
    await stopAndCheck();
  }

  // Art into GBAdhoc's own folders as the .565 files it shows (xw_core.h): a picture of the
  // owner's as hero and as box art, a slot that is taken (kept, then replaced on request),
  // and the app showing a .565 (the host serves it as a PNG).  test_app.sh checks the files.
  async function publish() {
    const X = window.XMB, D = window.DESK;
    const size = (url) => new Promise(r => { const im = new Image(); im.onload = () => r(im.naturalWidth + 'x' + im.naturalHeight); im.onerror = () => r('unreadable'); im.src = url; });
    const gs = byFile('Golden Sun (USA, Europe).gba'), em = byFile('Pokemon - Emerald Version (USA, Europe).gba');
    const pic = X.customs.find(c => /\.bg\./.test(c.name)) || X.customs[0];
    check('a picture of the owner\'s to use', !!pic, X.customs.map(c => c.name));
    check('Golden Sun has no hero in GBAdhoc yet', !gs.ownHero, gs.ownHeroPath);
    let r = await X.publishArt(gs, 'bg', pic.path, false);
    check('hero: written as hero/<ROM stem>.565', r.written && /\/hero\/Golden Sun \(USA, Europe\)\.565$/.test(r.path), r);
    check('hero: the game has it as GBAdhoc\'s own', gs.ownHero === r.url && /\.565$/.test(gs.ownHeroPath));
    check('hero: the app shows the .565 (480x272)', await size(r.url) === '480x272', await size(r.url));
    r = await X.publishArt(gs, 'icon', pic.path, false);
    check('box art: written as boxart/<ROM stem>.565', r.written && /\/boxart\/Golden Sun \(USA, Europe\)\.565$/.test(r.path), r);
    const bs = (await size(r.url)).split('x').map(Number);
    check('box art: fitted inside 128x128', bs[0] <= 128 && bs[1] <= 128 && (bs[0] === 128 || bs[1] === 128), bs);
    r = await X.publishArt(gs, 'bg', pic.path, false);
    check('a second time: the slot is taken, nothing written', r.taken && !r.written, r);
    check('Emerald has the owner\'s own hero', /\.png$/.test(em.ownHeroPath), em.ownHeroPath);
    r = await X.publishArt(em, 'bg', pic.path, false);
    check('the owner\'s hero is kept', r.taken && !r.written && /\.png$/.test(em.ownHeroPath), r);
    r = await X.publishArt(em, 'bg', pic.path, true);
    check('replaced when asked', r.written && /\.565$/.test(em.ownHeroPath), r);
    r = await X.publishArt(gs, 'icon', gs.path, true);
    check('a file that is not a picture is refused', !r.written && !!r.error, r);
    await D.scan();
    check('after a rescan the .565 files are GBAdhoc\'s own art', /\.565$/.test(byFile('Golden Sun (USA, Europe).gba').ownHeroPath) && /\.565$/.test(byFile('Golden Sun (USA, Europe).gba').ownBoxartPath),
      [byFile('Golden Sun (USA, Europe).gba').ownHeroPath, byFile('Golden Sun (USA, Europe).gba').ownBoxartPath]);
    check('and an entry can be made from them', (await X.makeEntry(byFile('Golden Sun (USA, Europe).gba'), null, { replace: true })).ok);
  }

  // Two PSPs (audit H3).  test_app.sh pulls the one shown (A) once two new entries are on it,
  // and puts it back when this test asks (the file named by ?back=).  The queue belongs to A:
  // the other PSP is shown, told so, and nothing of the queue is written to it; back on A, it
  // resumes there.
  async function twopsp() {
    const X = window.XMB, D = window.DESK;
    const sleep = (ms) => new Promise(r => setTimeout(r, ms));
    const banner = () => document.getElementById('banners').textContent;
    // (an id is written only on the PSP being worked on, when it is scanned: not on every PSP
    // that is listed; the other one gets its own when it is shown, below)
    check('two PSPs; the one shown has its id, the other none yet', X.devices.length === 2 && !!X.storage.uid &&
      X.devices.filter(d => d.uid === X.storage.uid).length === 1 && X.devices.filter(d => !d.uid).length === 1, X.devices.map(d => d.uid));
    const A = { uid: X.storage.uid, root: X.storage.root };
    check('the rail lists both and marks the one shown', document.querySelectorAll('#dev .pick [data-dev]').length === 2 && document.querySelectorAll('#dev .pick .on').length === 1);
    const todo = X.games.filter(g => g.recognised && !g.entry && !g.orphan);
    const ids = todo.map(g => g.id);
    D.runQueue(todo, 'make', 0, false);
    await wait(() => D.queueState && D.queueState.paused && !D.running, 120000);
    check('the queue stopped when its PSP went', D.queueState.at >= 1 && D.queueState.at < todo.length, D.queueState.at);
    check('the queue is tied to that PSP', D.queueState.uid === A.uid, D.queueState);
    // "Look again": the other PSP is found and shown
    await wait(() => document.querySelector('#banners [data-act=retry]') || (X.storage.uid && X.storage.uid !== A.uid), 30000);
    if (document.querySelector('#banners [data-act=retry]')) document.querySelector('#banners [data-act=retry]').click();
    await wait(() => !X.scenario.pspDisconnected && !D.ui.scanning && X.storage.uid && X.storage.uid !== A.uid, 60000);
    const B = { uid: X.storage.uid, entries: X.games.filter(g => g.entry).length };
    check('the other PSP is shown', B.uid !== A.uid && X.storage.root !== A.root, X.storage.root);
    check('it is told the queue is another PSP\'s', /interrupted on another PSP/.test(banner()), banner().slice(0, 200));
    check('no Resume button for it', !document.querySelector('#banners [data-act=resume]'));
    await D.resumeQueue();
    await sleep(2500);
    check('Resume writes nothing to the other PSP', !D.running && X.games.filter(g => g.entry).length === B.entries, X.games.filter(g => g.entry).map(g => g.entry.folder));
    check('the queue is kept for its own PSP', !!D.queueState && D.queueState.paused && D.queueState.uid === A.uid);
    // the first PSP comes back (on any letter); the owner picks it in the rail
    const back = /[?&]back=([^&]+)/.exec(location.search);
    await window.HOST.call('log', { text: 'twopsp: put A back' }).catch(() => {});
    out.wantBack = back ? decodeURIComponent(back[1]) : '';
    await window.HOST.call('testNote', { file: out.wantBack }).catch(() => {});
    await wait(() => X.devices.length === 2, 60000).catch(() => {});
    await wait(() => document.querySelectorAll('#dev .pick [data-dev]').length === 2, 30000).catch(() => {});
    check('the rail lists both again', document.querySelectorAll('#dev .pick [data-dev]').length === 2,
      { dev: document.getElementById('dev').innerHTML.slice(0, 400), devices: X.devices.map(d => [d.id, d.uid, d.psp, d.install]), disc: X.scenario.pspDisconnected });
    const a = X.devices.find(d => d.uid === A.uid);
    check('the first PSP is back, known by its id', !!a, X.devices.map(d => d.uid));
    document.querySelector(`#dev .pick [data-dev="${a.id}"]`).click();
    await wait(() => X.storage.uid === A.uid && !D.ui.scanning, 60000);
    check('picked in the rail: it is shown, with its queue', /A queue was interrupted\./.test(banner()) && !!document.querySelector('#banners [data-act=resume]'), banner().slice(0, 200));
    await D.resumeQueue();
    await wait(() => !D.running && !D.queueState, 120000);
    check('the queue finished on its own PSP', X.games.filter(g => ids.includes(g.id)).every(g => !!g.entry), X.games.filter(g => ids.includes(g.id) && !g.entry).map(g => g.file));
  }

  const tests = { main, scanonly, makeone, updateone, nopsp, full, exists, unplug, resumescan, twinentry, category, gbmoved, collide, gotwo, dedupe, gotwoboth, online, onlinecgnat, onlinenoupnp, publish, twopsp };
  window.addEventListener('DOMContentLoaded', async () => {
    try {
      await wait(() => window.DESK && !window.DESK.ui.scanning && window.HOST, 60000);
      await new Promise(r => setTimeout(r, 300));
      await tests[out.test]();
    } catch (e) { check('no exception', false, String(e && e.stack || e)); }
    done();
  });
})();
