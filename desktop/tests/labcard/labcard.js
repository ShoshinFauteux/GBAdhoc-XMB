/* labcard.js -- driven by test_labcard.sh (fake volumes only): the owner's 2026-12-06 reports.
   Volumes: LAB (a Lab console's card: GBALAB/ at its top, listed FIRST, as the rig cards' E:/F:
   came before the Go's G:/H:), A (the PSP to work on; its GB and GBC ROMs also sit at the top of
   roms/), B (another PSP, "unplugged" at first: its PSP/ folder is renamed away).
     1. the Lab card is never a device: not shown, not picked, named "Lab console (ignored)"
     2. a ROM in two folders is one game (GB/GBC listed twice before)
     3. an art queue on A, its host lookups replaced here: item 1 never answers (skipped after
        ?itemms), item 2 is published to A, item 3 is where the test script unplugs A and plugs
        B in; the queue must NOT move to B (no art written there, the storage shown stays A
        while it runs) and pauses as "PSP disconnected". */
(function () {
  'use strict';
  const q = new URLSearchParams(location.search);
  if (q.get('test') !== 'labcard') return;
  const out = { test: 'labcard', checks: [], fail: 0 };
  const check = (name, ok, got) => { out.checks.push({ name, ok: !!ok, got: got === undefined ? null : got }); if (!ok) out.fail++; };
  const wait = (f, ms) => new Promise((res, rej) => { const t0 = Date.now(); const iv = setInterval(() => { let v = false; try { v = f(); } catch (e) { /* not yet */ } if (v) { clearInterval(iv); res(v); } else if (Date.now() - t0 > (ms || 30000)) { clearInterval(iv); rej(new Error('timeout')); } }, 100); });
  const sleep = (ms) => new Promise(r => setTimeout(r, ms));
  const txt = (sel) => { const e = document.querySelector(sel); return e ? e.textContent.replace(/\s+/g, ' ').trim() : ''; };

  async function main() {
    await wait(() => window.DESK && window.XMB && window.XMB.games.length && !window.DESK.ui.scanning, 40000);
    const X = window.XMB, D = window.DESK, H = window.HOST;
    // 1. the Lab card
    check('the Lab card is not a device', !X.devices.some(d => /\/LAB\/?$/.test(d.root)) && X.devices.length === 1, X.devices.map(d => d.root));
    check('the Lab card is named, ignored', X.labs.length === 1 && /Lab console \(ignored\)/.test(txt('#dev')), [X.labs, txt('#dev')]);
    check('the PSP shown is A, not the Lab card listed before it', /\/A\/?$/.test(X.storage.root), X.storage.root);
    // 2. duplicates
    const titles = X.games.filter(g => !g.orphan).map(g => X.state[g.id].title);
    const dups = titles.filter((t, i) => titles.indexOf(t) !== i);
    check('no title listed twice (GB/GBC copies at the top of roms/)', dups.length === 0, dups);
    check('nine games, as the PSP has', titles.length === 9, titles.length);
    const tetris = X.games.find(g => /Tetris/.test(g.file));
    check('the copy kept is GBAdhoc\'s roms/GB one', tetris && /\/roms\/GB\//.test(tetris.path), tetris && tetris.path);
    // 3. the art queue
    const png = q.get('png');
    let n = 0;
    const realCall = H.call;
    H.call = function (cmd, args, onp) {
      if (cmd !== 'fetch') return realCall.apply(this, arguments);
      n++;
      const found = { status: 'ok', steps: [], hero: null, box: [{ region: 'USA', conf: 0.99, below: false, url: '', path: png, name: 'test.png' }] };
      if (n === 1) return new Promise(() => {});                 // never answers
      if (n === 3) return realCall.call(H, 'testNote', { file: q.get('note') })   // the script swaps A for B now
        .then(() => wait(() => X.devices.some(d => /\/B\/?$/.test(d.root)), 20000).catch(() => null)).then(() => found);
      return Promise.resolve(found);
    };
    // two with no box art yet first (1: never answers, 2: published to A), then three more (3: the swap)
    const rec = X.games.filter(g => !g.orphan && g.recognised);
    const list = rec.filter(g => !g.ownBoxart).slice(0, 2).concat(rec.filter(g => g.ownBoxart)).slice(0, 5);
    out.queue = list.map(g => g.file);
    const roots = [];
    const iv = setInterval(() => { if (D.running) roots.push(X.storage.root); }, 200);
    D.runQueue(list, 'art', 0, false);
    await wait(() => !D.running, 60000).catch(() => null);
    clearInterval(iv);
    H.call = realCall;
    const rows = [...document.querySelectorAll('#drawer .qr .st')].map(e => e.textContent);
    out.rows = rows;
    check('item 1 never answered: skipped with a note', /No answer in .* skipped/.test(rows[0] || ''), rows[0]);
    check('item 2 went on and finished', /box art/.test(rows[1] || ''), rows[1]);
    check('the storage shown stayed A while the queue ran', roots.length > 0 && roots.every(r => /\/A\/?$/.test(r)), [...new Set(roots)]);
    check('the queue paused on A going away (never moved to B)', /PSP disconnected/.test(rows.join('|')) && D.queueState && D.queueState.paused, [rows, D.queueState]);
    check('the drawer says it stopped at an unplug', /disconnected/.test(txt('#drawer .dh h3')), txt('#drawer .dh h3'));
    H.call('testResult', out);
  }
  window.addEventListener('load', () => { main().catch(e => { check('no exception', false, String(e && e.stack || e)); window.HOST.call('testResult', out); }); });
})();
