// Cookie-free events from the public trial demo (dim7.jp/FormantForge/demo/), counted by the license
// Worker (site-worker/src/stats.js). Only the VITE_EDITION=trial build sends anything: the plugin's
// own web UI, the friends edition and dev builds never do.
const ENDPOINT = 'https://formantforge.ormant-orge.workers.dev/api/e';

export type SiteEvent = 'demo_open' | 'demo_buy_click';

export function trackSiteEvent(type: SiteEvent, label = ''): void {
  const env = (import.meta as unknown as { env?: Record<string, string | undefined> }).env;
  if (env?.VITE_EDITION !== 'trial' || typeof window === 'undefined') return;
  if (/^(localhost|127\.0\.0\.1|\[::1\])$/.test(location.hostname)) return;
  const nav = navigator as Navigator & { globalPrivacyControl?: boolean };
  if (nav.globalPrivacyControl === true || nav.doNotTrack === '1') return;
  let ref = '';
  try {
    const h = document.referrer ? new URL(document.referrer).hostname : '';
    if (h !== location.hostname) ref = h;
  } catch { /* no referrer */ }
  const q = new URLSearchParams(location.search);
  const body = JSON.stringify({ t: type, p: location.pathname, l: label, r: ref, u: q.get('utm_source') || q.get('ref') || '' });
  try {
    if (!navigator.sendBeacon?.(ENDPOINT, body)) {
      void fetch(ENDPOINT, { method: 'POST', body, keepalive: true, mode: 'no-cors' }).catch(() => undefined);
    }
  } catch { /* never let analytics break the demo */ }
}
