// shots_inject.js -- screenshots of the Online tab's USB section in a given state, with the
// real page code: shots.sh prepends `window.__USBFIX = {FIX, PLAN_NONE, PLAN_OK}` (usb_ui.js)
// and passes it to GBAdhoc-XMB.exe --script.  ?usbfix=NAME&plan=ok|none[&dlg=install|uninstall]
// The host's own {event:"usb"} is muted so the fixture stays; nothing else is changed.
(function () {
  'use strict';
  const q = new URLSearchParams(location.search), fix = q.get('usbfix');
  if (!fix) return;
  let host;
  Object.defineProperty(window, 'HOST', {
    configurable: true,
    get() { return host; },
    set(v) { const on = v.on; v.on = (ev, fn) => { if (ev !== 'usb') on(ev, fn); }; host = v; }
  });
  const F = window.__USBFIX;
  let dlg = false;
  const t = setInterval(() => {
    if (!window.DESK) return;
    DESK.usbPlan = q.get('plan') === 'none' ? F.PLAN_NONE : F.PLAN_OK;
    DESK.usb = F.FIX[fix];
    if (q.get('dlg') && !dlg) { dlg = true; setTimeout(() => DESK.usbAction(q.get('dlg')), 400); }
    if (q.get('scroll')) { const s = document.querySelector('.main .page'); if (s) s.scrollTop = +q.get('scroll'); }
  }, 150);
  setTimeout(() => clearInterval(t), 60000);
})();
