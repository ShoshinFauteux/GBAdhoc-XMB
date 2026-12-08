// usb_ui.js -- the Online tab's "PSP over USB" section (desktop/ui/online.js usb*) on fixtures,
// in node:   node desktop/tests/usblink/usb_ui.js
// Every state usblink.c can report must say the right thing in plain words, offer the one
// action that helps, show the live readout only when the PSP is on the cable, and never let a
// number change redraw the section (usbKey).  The fixtures are also what the screenshots use
// (shots.js), so they are exported.
'use strict';
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const base = { running: true, auto: true, state: 'waiting', speed: '', rttUs: 0, rttBestUs: 0, lan: '', sockets: 0,
  upBytes: 0, downBytes: 0, upKBs: 0, downKBs: 0, dgUp: 0, dgDown: 0, dgFail: 0, bad: 0, pspBuild: '', why: '', err: '',
  sinceS: 12, linkedS: 0, pid: '054C:01CF', dev: { link: 0, linkDriver: '', linkProblem: 0, storage: 0, other: 0 }, log: [] };
const U = (o) => JSON.parse(JSON.stringify(Object.assign({}, base, o, { dev: Object.assign({}, base.dev, o.dev || {}) })));
const LOG = [{ t: '21:40:02', text: 'GBAdhoc Link 1.0, PSP USB id 054C:01CF, this PC\'s network address 192.0.2.20' },
  { t: '21:40:09', text: 'PSP connected (high speed)' }, { t: '21:40:11', text: 'PSP session 5ec636d (proto 1)' }];
const FIX = {
  off: U({ running: false, auto: false, state: 'off', sinceS: 0 }),
  autoIdle: U({ running: false, auto: true, state: 'off', sinceS: 0 }),
  waiting: U({}),
  stick: U({ dev: { storage: 1 } }),
  nodriver: U({ state: 'nodriver', why: 'no WinUSB driver for the PSP yet (see INSTALL.txt)', dev: { link: 1, linkDriver: '', linkProblem: 28 } }),
  otherdrv: U({ state: 'nodriver', why: 'cannot open the PSP: LIBUSB_ERROR_NOT_SUPPORTED', dev: { link: 1, linkDriver: 'libusb0' } }),
  busy: U({ state: 'nodriver', why: 'the PSP is in use by another program: LIBUSB_ERROR_BUSY', dev: { link: 1, linkDriver: 'WinUSB' } }),
  cable: U({ state: 'cable', speed: 'high', lan: '192.0.2.20', upBytes: 1880, downBytes: 960, dev: { link: 1, linkDriver: 'WinUSB' }, log: LOG.slice(0, 2) }),
  linked: U({ state: 'linked', speed: 'high', rttUs: 640, rttBestUs: 410, lan: '192.0.2.20', sockets: 2, upBytes: 1268000, downBytes: 1190500,
    upKBs: 3.1, downKBs: 2.9, dgUp: 1820, dgDown: 1794, pspBuild: '5ec636d', linkedS: 754, dev: { link: 1, linkDriver: 'WinUSB' }, log: LOG }),
  err: U({ running: false, state: 'off', err: 'GBAdhoc Link could not start (USB library or threads).' }),
  // stopped by the person with the PSP still plugged in: it stays stopped (no auto start)
  held: U({ running: false, auto: true, held: true, state: 'off', sinceS: 0, dev: { link: 1, linkDriver: 'WinUSB' } }),
  // WinUSB on the PSP, yet the link cannot open it: no "Install driver" (it is installed)
  cantopen: U({ state: 'nodriver', why: 'cannot open the PSP: LIBUSB_ERROR_ACCESS', dev: { link: 1, linkDriver: 'WinUSB' } })
};
const PLAN_NONE = { supported: true, windowsOk: true, dryRun: false, device: { present: false, driver: '', problem: 0 }, packages: [], certs: 0, hardwareId: 'USB\\VID_054C&PID_01CF' };
const PLAN_OK = Object.assign({}, PLAN_NONE, { packages: ['oem42.inf'], certs: 2 });
module.exports = { FIX, PLAN_NONE, PLAN_OK };

if (require.main === module) {
  const ctx = {};
  vm.createContext(ctx);
  vm.runInContext(fs.readFileSync(path.join(__dirname, '../../ui/online.js'), 'utf8'), ctx);
  const O = ctx.ONLINE;
  let fails = 0, n = 0;
  const check = (name, ok, got) => { n++; if (!ok) { fails++; console.log('  FAIL ' + name + (got !== undefined ? '  (got ' + JSON.stringify(got) + ')' : '')); } else console.log('  ok   ' + name); };
  //            fixture     plan       key         title                                  action     readout
  const cases = [['off', PLAN_NONE, 'off', /^USB link off$/, 'start', false],
    ['autoIdle', PLAN_OK, 'waiting', /^Waiting for your PSP$/, 'start', false],
    ['waiting', PLAN_OK, 'waiting', /^Waiting for your PSP$/, 'stop', false],
    ['stick', PLAN_OK, 'stick', /memory-stick USB mode/, 'stop', false],
    ['nodriver', PLAN_NONE, 'nodriver', /needs its USB driver/, 'install', false],
    ['otherdrv', PLAN_NONE, 'otherdrv', /another USB driver \(libusb0\)/, 'install', false],
    ['busy', PLAN_OK, 'busy', /Another program has your PSP/, 'stop', false],
    ['cable', PLAN_OK, 'cable', /^PSP connected via USB$/, 'stop', true],
    ['linked', PLAN_OK, 'linked', /^In a session$/, 'stop', true],
    ['err', PLAN_OK, 'err', /could not start/, 'start', false],
    ['held', PLAN_OK, 'held', /^USB link stopped$/, 'start', false],
    ['cantopen', PLAN_OK, 'cantopen', /cannot open your PSP/, 'stop', false]];
  for (const [name, plan, key, title, act, readout] of cases) {
    const us = FIX[name], d = O.usbDescribe(us, { plan });
    check(`${name}: state ${key}`, d.key === key, d.key);
    check(`${name}: title`, title.test(d.title), d.title);
    check(`${name}: action ${act}`, d.act === act, d.act);
    const h = O.usbHTML(us, { plan });
    check(`${name}: readout ${readout ? 'shown' : 'hidden'}`, h.includes('class="uread') === readout);
    check(`${name}: the button is there`, h.includes(`data-usb="${act}"`));
    // (when the state row already offers Install driver…, the Driver row only says why)
    check(`${name}: the driver row`, /<b>Driver<\/b>/.test(h) && (act === 'install'
      ? (h.match(/data-usb="install"/g) || []).length === 1 : h.includes(O.usbDriverOk(us, plan) ? 'Uninstall…' : 'Install…')));
    check(`${name}: no "undefined" or "NaN"`, !/undefined|NaN/.test(h), (h.match(/.{30}(undefined|NaN).{10}/) || [])[0]);
  }
  // the three statuses the owner named, word for word
  check('status: Waiting for your PSP', O.usbDescribe(FIX.waiting, { plan: PLAN_OK }).title === 'Waiting for your PSP');
  check('status: PSP connected via USB', O.usbDescribe(FIX.cable, { plan: PLAN_OK }).title === 'PSP connected via USB');
  check('status: In a session', O.usbDescribe(FIX.linked, { plan: PLAN_OK }).title === 'In a session');
  // the readout's words
  const f = O.usbFields(FIX.linked);
  check('readout: cable round trip 0.6 ms', f.rtt === '0.6', f.rtt);
  check('readout: best and speed', f.rttsub === 'best 0.4 ms · high speed', f.rttsub);
  check('readout: kB/s each way', f.up === '3.1' && f.down === '2.9', [f.up, f.down]);
  check('readout: datagram counts', f.dgup === '1,820' && f.dgdown === '1,794', [f.dgup, f.dgdown]);
  check('readout: bytes in all', f.upsub === '1.3 MB in all', f.upsub);
  check('readout: sockets', f.dgsub === '2 sockets', f.dgsub);
  check('readout: session time on the pill', f.since === '12 min 34 s', f.since);
  check('readout: a slow cable in whole ms', O.usbFields(Object.assign({}, FIX.linked, { rttUs: 23400 })).rtt === '23');
  check('readout: nothing while waiting', O.usbFields(FIX.waiting).rtt === '—' && O.usbFields(FIX.waiting).up === '—');
  // a number never changes the shape; a state does
  const k1 = O.usbKey(FIX.linked, { plan: PLAN_OK }), k2 = O.usbKey(Object.assign({}, FIX.linked, { rttUs: 900, upKBs: 9, dgUp: 5000, linkedS: 800 }), { plan: PLAN_OK });
  check('key: numbers do not redraw', k1 === k2);
  check('key: a state does', k1 !== O.usbKey(FIX.cable, { plan: PLAN_OK }));
  check('key: the driver plan does', O.usbKey(FIX.waiting, { plan: PLAN_OK }) !== O.usbKey(FIX.waiting, { plan: PLAN_NONE }));
  // relay hosting on the same PC: the LAN invite is the way in
  const hh = O.usbHTML(FIX.linked, { plan: PLAN_OK, hosting: true });
  check('hosting: the USB PSP is told to use the LAN invite', /also hosts a room/.test(hh) && /LAN invite/.test(hh));
  check('not hosting: no such note', !/also hosts a room/.test(O.usbHTML(FIX.linked, { plan: PLAN_OK, hosting: false })));
  // escaping: a driver name or a log line from the system never becomes markup
  const evil = Object.assign({}, FIX.otherdrv, { dev: { link: 1, linkDriver: '<img src=x onerror=alert(1)>' }, log: [{ t: '<b>', text: '<script>x</script>' }] });
  const he = O.usbHTML(evil, { plan: PLAN_NONE, logOpen: true });
  check('escaping: driver name and log', !/<img src=x|<script>/.test(he) && he.includes('&lt;img src=x') && he.includes('<span class="mono">&lt;b></span>'));
  check('steps on the PSP while waiting', /USB \(via PC\)/.test(O.usbHTML(FIX.waiting, { plan: PLAN_OK })) && /class="uhow"/.test(O.usbHTML(FIX.waiting, { plan: PLAN_OK })));
  // the PSP in USB (via PC) mode: Windows' device list, or the link already holding it
  check('present: listed by Windows', O.usbPresent(FIX.nodriver));
  check('present: on the cable though not (yet) listed', O.usbPresent(Object.assign({}, FIX.cable, { dev: { link: 0 } })));
  check('not present: waiting, or the memory-stick mode', !O.usbPresent(FIX.waiting) && !O.usbPresent(FIX.stick) && !O.usbPresent(null));
  // Windows 7 and older: USB mode is not supported, said plainly, no install offered
  const PLAN_OLD = Object.assign({}, PLAN_NONE, { windowsOk: false });
  const dOld = O.usbDescribe(FIX.nodriver, { plan: PLAN_OLD }), hOld = O.usbHTML(FIX.nodriver, { plan: PLAN_OLD });
  check('old Windows: needs Windows 8 or later', dOld.key === 'oldwin' && /Windows 8 or later/.test(dOld.title) && /Windows 7 and older/.test(dOld.text), dOld);
  check('old Windows: no install button anywhere', !/data-usb="install"/.test(hOld));
  check('Windows 8+: the driver row says so', /Windows 8 or later/.test(O.usbHTML(FIX.waiting, { plan: PLAN_NONE })));
  check('driver: a link holding the PSP has one, whatever the plan says', O.usbDriverOk(Object.assign({}, FIX.linked, { dev: { link: 0, linkDriver: '' } }), PLAN_NONE));
  check('driver: none while only waiting with no package', !O.usbDriverOk(FIX.waiting, PLAN_NONE));
  // the section sits in the Online tab's live part
  check('the Online tab has the USB slot', O.statusHTML(null, { usbHTML: '<i id=probe></i>' }).includes('<div id="on-usb"><i id=probe></i></div>'));
  console.log(fails ? `${fails} of ${n} FAILED` : `all ${n} passed`);
  process.exit(fails ? 1 : 0);
}
