// Cookie-free page events for the FormantForge site (counted by the license Worker, site-worker/src/stats.js).
// Sends: event type, page path, button label, referring host, utm_source. No cookies, no IDs stored here.
(() => {
  const ENDPOINT = 'https://formantforge.ormant-orge.workers.dev/api/e';
  const local = /^(localhost|127\.0\.0\.1|\[::1\])$/.test(location.hostname);
  const optOut = navigator.globalPrivacyControl === true || navigator.doNotTrack === '1';
  const q = new URLSearchParams(location.search);
  let ref = '';
  try { const h = document.referrer ? new URL(document.referrer).hostname : ''; if (h !== location.hostname) ref = h; } catch {}
  const utm = q.get('utm_source') || q.get('ref') || '';

  function track(type, label) {
    if (local || optOut) return;
    const body = JSON.stringify({ t: type, p: location.pathname, l: label || '', r: ref, u: utm });
    try {
      if (!navigator.sendBeacon || !navigator.sendBeacon(ENDPOINT, body)) {
        fetch(ENDPOINT, { method: 'POST', body, keepalive: true, mode: 'no-cors' }).catch(() => {});
      }
    } catch {}
  }
  window.ffTrack = track;

  const page = document.documentElement.dataset.track;
  if (page) track(page);

  document.addEventListener('click', (ev) => {
    const a = ev.target instanceof Element ? ev.target.closest('a') : null;
    if (!a) return;
    const where = a.closest('header') ? 'nav' : a.closest('.hero') ? 'hero' : a.closest('footer') ? 'footer' : (a.closest('[id]') || {}).id || '';
    if (a.hasAttribute('data-buy')) track('buy_click', where);
    else if (/\/demo\/?/.test(a.getAttribute('href') || '')) track('demo_click', where);
  }, { capture: true });

  const pricing = document.getElementById('pricing');
  if (pricing && 'IntersectionObserver' in window) {
    const io = new IntersectionObserver((entries) => {
      if (entries.some((e) => e.isIntersecting)) { track('pricing_seen'); io.disconnect(); }
    }, { threshold: 0.4 });
    io.observe(pricing);
  }
})();
