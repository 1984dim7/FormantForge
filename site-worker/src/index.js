// formantforge Worker: serves the static site and issues license keys.
//   GET /api/license?session_id=cs_...  ->  { key, email, download }
//   POST /api/e, GET /api/stats, page /stats  ->  site analytics (stats.js)
// Stripe's Payment Link sends buyers to /thanks?session_id={CHECKOUT_SESSION_ID}.
// Secrets: STRIPE_SECRET_KEY (restricted, Checkout Sessions: read), LICENSE_PRIVATE_JWK.
// Vars:    STRIPE_PRODUCT_ID (optional check), DOWNLOAD_URL.
import { importSigningKey, signLicense } from './license.js';
import { preflight, recordEvent, stats } from './stats.js';

const OFFICIAL_SITE = 'https://dim7.jp/FormantForge';

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), {
    status,
    headers: { 'content-type': 'application/json', 'cache-control': 'no-store' },
  });

async function issueLicense(url, env) {
  const id = url.searchParams.get('session_id') || '';
  if (!/^cs_(live|test)_[A-Za-z0-9]+$/.test(id)) return json({ error: 'Missing or invalid order reference.' }, 400);
  if (!env.STRIPE_SECRET_KEY || !env.LICENSE_PRIVATE_JWK) return json({ error: 'License service is not configured yet.' }, 503);

  const r = await fetch(
    `https://api.stripe.com/v1/checkout/sessions/${id}?expand[]=line_items`,
    { headers: { authorization: `Bearer ${env.STRIPE_SECRET_KEY}` } },
  );
  if (r.status === 404) return json({ error: 'Order not found.' }, 404);
  if (!r.ok) return json({ error: 'Could not reach the payment service. Reload this page in a minute.' }, 502);
  const s = await r.json();

  if (s.status !== 'complete' || s.payment_status !== 'paid') {
    return json({ error: 'This payment is not complete yet. Reload this page in a minute.' }, 409);
  }
  if (env.STRIPE_PRODUCT_ID) {
    const items = (s.line_items && s.line_items.data) || [];
    const match = items.some((li) => li.price && (li.price.product === env.STRIPE_PRODUCT_ID));
    if (!match) return json({ error: 'This order is not for FormantForge Desktop.' }, 403);
  }

  const email = (s.customer_details && s.customer_details.email) || s.customer_email || '';
  // Same order -> same payload, so reloading the page shows an equivalent key.
  const payload = { v: 1, p: 'ffdesk', e: email, o: s.id.slice(-12), t: s.created };
  const key = await signLicense(await importSigningKey(env.LICENSE_PRIVATE_JWK), payload);
  return json({ key, email, download: env.DOWNLOAD_URL || '' });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === '/api/license' && request.method === 'GET') return issueLicense(url, env);
    if (url.pathname === '/api/e' && request.method === 'POST') return recordEvent(request, env);
    if (url.pathname === '/api/e' && request.method === 'OPTIONS') return preflight(request);
    if (url.pathname === '/api/stats' && request.method === 'GET') return stats(request, env);
    if (url.pathname.startsWith('/api/')) return json({ error: 'Not found' }, 404);
    // The official site is https://dim7.jp/FormantForge/ (GitHub Pages). This host keeps /thanks, /api and the
    // policy pages Stripe reviewed; its home page and trial demo send visitors there.
    if (url.pathname === '/' || url.pathname === '/index.html' || url.pathname === '/demo' || url.pathname.startsWith('/demo/')) {
      const path = url.pathname === '/index.html' ? '/' : url.pathname;
      return Response.redirect(`${OFFICIAL_SITE}${path}${url.search}`, 302);
    }
    return env.ASSETS.fetch(request);
  },
};
