/* e2e_usb.js -- driven by test_usblink.sh: GBAdhoc-XMB-fakeusb.exe (the real app, its "USB" a
   loopback cable to fakepsp.exe, a simulated PSP running the PSP's own usbnet_core.c and
   GBAdhoc's relay client).  Loaded with --script; runs ?test=NAME and hands the outcome to the
   host (testResult), which writes --result and quits.
     usblink     the link end to end: waiting -> PSP connected via USB -> In a session, the
                 readout moving, the session through this app's OWN hosted relay (127.0.0.1),
                 then the window closed: the app goes to the tray and the session goes on
     usbnodriver the PSP with no driver: the plain error, then the one-click install and the
                 uninstall, both as dry runs (XMB_TEST_OFFSCREEN: Windows is never asked)
     usbshot     hosting + a session, held for the --shot screenshot (no checks) */
(function () {
  'use strict';
  const q = new URLSearchParams(location.search), T = q.get('test');
  if (!T || !/^usb/.test(T)) return;
  const out = { test: T, checks: [], fail: 0, states: [] };
  const check = (name, ok, got) => { out.checks.push({ name, ok: !!ok, got: got === undefined ? null : got }); if (!ok) out.fail++; };
  const wait = (f, ms) => new Promise((res, rej) => { const t0 = Date.now(); const iv = setInterval(() => { let v = false; try { v = f(); } catch (e) { /* not yet */ } if (v) { clearInterval(iv); res(v); } else if (Date.now() - t0 > (ms || 30000)) { clearInterval(iv); rej(new Error('timeout')); } }, 100); });
  const sleep = (ms) => new Promise(r => setTimeout(r, ms));
  const txt = (sel) => { const e = document.querySelector(sel); return e ? e.textContent.replace(/\s+/g, ' ').trim() : ''; };
  const port = +(q.get('port') || 0);

  async function usblink(H, D) {
    // every state the host pushes, in order (the three the owner named must all appear)
    H.on('usb', (d) => { const k = d.running ? d.state : 'off'; if (out.states[out.states.length - 1] !== k) out.states.push(k); });
    D.go('online');
    await wait(() => D.usb && D.usbPlan && document.querySelector('.usbsec .ustate'), 10000);
    check('auto start is on by default', D.usb.auto === true, D.usb.auto);
    check('before the link: no PSP, nothing touched', !D.usb.running && !D.usb.dev.link, D.usb);
    // (a PSP in its memory-stick USB mode on this PC -- a Lab console's card window -- is real,
    // read from Windows' device list, and must be said instead)
    out.storageSeen = D.usb.dev.storage;
    if (D.usb.dev.storage) check('a PSP in memory-stick mode on this PC is told apart', /memory-stick USB mode/.test(txt('.usbsec .ustate')), txt('.usbsec .ustate b'));
    else check('the section says Waiting for your PSP', /Waiting for your PSP/.test(txt('.usbsec .ustate')), txt('.usbsec .ustate'));
    // host this app's own room on loopback: the USB PSP will create its room here
    const st = await H.call('onlineStart', { port, upnp: false, directory: false });
    check('hosting on 127.0.0.1', st.running, st);
    const s1 = await H.call('usbStart');
    check('the link starts', s1.running && (s1.state === 'waiting' || s1.state === 'cable'), s1.state);
    await H.call('testNote', { file: q.get('note') });       // test_usblink.sh: plug the PSP in now
    await wait(() => D.usb && D.usb.state === 'cable', 30000).catch(() => null);
    check('PSP connected via USB', D.usb.state === 'cable' && /PSP connected via USB/.test(txt('.usbsec .ustate')), [D.usb.state, txt('.usbsec .ustate b')]);
    check('the rail tells the PSP is in USB (via PC) mode', /PSP on USB \(via PC\)/.test(txt('#dev')), txt('#dev'));
    await wait(() => D.usb && D.usb.state === 'linked', 30000).catch(() => null);
    check('In a session', D.usb.state === 'linked' && /In a session/.test(txt('.usbsec .ustate')), [D.usb.state, txt('.usbsec .ustate b')]);
    await wait(() => D.usb.dgUp > 100 && D.usb.dgDown > 100 && D.usb.rttUs > 0 && D.usb.upKBs > 0, 30000).catch(() => null);
    const u = D.usb;
    out.live = { rttUs: u.rttUs, rttBestUs: u.rttBestUs, upKBs: u.upKBs, downKBs: u.downKBs, dgUp: u.dgUp, dgDown: u.dgDown, sockets: u.sockets, speed: u.speed, pspBuild: u.pspBuild, lan: u.lan };
    check('the cable round trip is measured', u.rttUs > 0 && u.rttUs < 200000, u.rttUs);
    check('kB/s each way', u.upKBs > 0 && u.downKBs > 0, [u.upKBs, u.downKBs]);
    check('datagrams both ways', u.dgUp > 100 && u.dgDown > 100, [u.dgUp, u.dgDown]);
    check('the PSP opened its sockets on this PC', u.sockets >= 1, u.sockets);
    check('the PSP named its build', u.pspBuild === 'fakepsp-1', u.pspBuild);
    check('no failed sends, no bad transfers', !u.dgFail && !u.bad, [u.dgFail, u.bad]);
    // the readout on the page is the host's numbers
    const shown = txt('[data-u=dgup]').replace(/,/g, '');
    check('the readout shows the datagrams', +shown > 100, shown);
    check('the readout shows the round trip', /^\d+(\.\d)?$/.test(txt('[data-u=rtt]')), txt('[data-u=rtt]'));
    check('the status bar says PSP online via USB', /PSP online via USB/.test(txt('#statusbar')), txt('#statusbar'));
    check('the rail says Live', /Live/.test(txt('#nav-online')), txt('#nav-online'));
    check('the hosting note tells the USB PSP about the LAN invite', /also hosts a room/.test(txt('.usbsec')));
    // the session went through this app's own relay: the USB PSP and the plain-UDP console
    await wait(() => D.online && D.online.rooms.some(r => r.players.length === 2), 30000).catch(() => null);
    const room = D.online.rooms.find(r => r.code === 'USBA');
    check("the USB PSP's room is on this PC's relay, with both players", !!room && room.players.length === 2, D.online.rooms);
    out.room = room || null;
    // the window closes: to the tray; the link and the session go on
    const before = D.usb.dgUp;
    await H.call('testClose');
    await sleep(800);
    const tray = await H.call('trayState');
    out.tray = tray;
    check('closing the window put the app in the tray', tray.inTray && !tray.visible, tray);
    await sleep(2500);
    const s2 = await H.call('usbStatus');
    check('the link survives the window closing', s2.running && s2.state === 'linked', s2.state);
    check('the PSP keeps sending while in the tray', s2.dgUp > before, [before, s2.dgUp]);
    // the PSP's session ends by itself (all its payloads acknowledged): it closes its sockets
    let s3 = s2;
    for (let i = 0; i < 120 && !(s3.sockets === 0 && s3.dgUp > 900); i++) { await sleep(500); s3 = await H.call('usbStatus'); }
    check('the session ran to its end in the tray, the PSP closed its sockets', s3.sockets === 0 && s3.dgUp > 900, [s3.sockets, s3.dgUp]);
    out.final = { dgUp: s3.dgUp, dgDown: s3.dgDown, upBytes: s3.upBytes, downBytes: s3.downBytes, rttBestUs: s3.rttBestUs };
    check('states seen: waiting, cable, linked', ['waiting', 'cable', 'linked'].every(k => out.states.includes(k)), out.states);
  }

  async function usbnodriver(H, D) {
    D.go('online');
    await wait(() => D.usb && D.usbPlan && document.querySelector('.usbsec .ustate'), 10000);
    check('the plan is a dry run in a test', D.usbPlan.dryRun === true, D.usbPlan);
    check('WinUSB is inside this build (libwdi)', D.usbPlan.supported === true, D.usbPlan);
    check('this PC is Windows 8 or later', D.usbPlan.windowsOk === true, D.usbPlan);
    await H.call('usbStart');
    await H.call('testNote', { file: q.get('note') });
    await wait(() => D.usb && D.usb.state === 'nodriver', 20000).catch(() => null);
    check('the plain error: the driver is missing', /needs its USB driver/.test(txt('.usbsec .ustate')), txt('.usbsec .ustate b'));
    check('one button: Install driver…', !!document.querySelector('.usbsec .ustate [data-usb=install]'));
    // install: the explanation comes first
    D.usbAction('install');
    await wait(() => document.querySelector('.ovl .dlg'), 5000);
    const dlg = txt('.ovl .dlg');
    check('the dialog explains before it asks', /One Windows prompt/.test(dlg) && /054C:01CF/.test(dlg) && /private key is destroyed/.test(dlg) && /Uninstall/.test(dlg), dlg);
    check('the dialog says it is a dry run', /dry run/i.test(dlg), dlg);
    document.querySelector('.ovl .btns .b.primary').click();
    await wait(() => /Dry run finished|not installed/.test(txt('.ovl .dlg h3')), 60000).catch(() => null);
    const res = txt('.ovl .dlg');
    out.install = res;
    check('install: the dry run ends where Windows would ask', /Dry run finished/.test(res) && /stopping before wdi_install_driver/.test(res), res);
    check('install: the .inf binds WinUSB to 054C:01CF only', /binds WinUSB to USB\\VID_054C&PID_01CF only/.test(res), res);
    document.querySelector('.ovl .btns .b').click();
    await sleep(400);
    D.usbAction('uninstall');
    await wait(() => document.querySelector('.ovl .dlg .btns .b.danger'), 5000);
    document.querySelector('.ovl .btns .b.danger').click();
    await wait(() => /Dry run finished|not removed/.test(txt('.ovl .dlg h3')), 60000).catch(() => null);
    out.uninstall = txt('.ovl .dlg');
    check('uninstall: dry run, nothing removed', /Dry run finished/.test(out.uninstall) && /Nothing was removed/.test(out.uninstall), out.uninstall);
    document.querySelector('.ovl .btns .b').click();
    // Stop: the section's own button
    await sleep(400);
    D.usbAction('stop');
    await wait(() => D.usb && !D.usb.running, 5000).catch(() => null);
    check('Stop stops the link', !D.usb.running && D.usb.state === 'off', [D.usb.running, D.usb.state]);
    await wait(() => document.querySelector('.usbsec [data-usb=start]'), 3000).catch(() => null);
    check('after Stop the section offers Start', !!document.querySelector('.usbsec [data-usb=start]'));
  }

  async function usbshot(H, D) {
    await H.call('onlineStart', { port, upnp: false, directory: false });
    await H.call('usbStart');
    D.go('online');
    await H.call('testNote', { file: q.get('note') });
  }

  async function main() {
    await wait(() => window.DESK && window.HOST && window.DESK.usb, 20000);
    const H = window.HOST, D = window.DESK;
    if (T === 'usbshot') return usbshot(H, D);
    try { await ({ usblink, usbnodriver })[T](H, D); } catch (e) { check('no exception', false, String(e && e.stack || e)); }
    H.call('testResult', out);
  }
  window.addEventListener('load', () => { main(); });
})();
