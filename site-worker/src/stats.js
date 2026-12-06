// Site analytics without cookies: the pages send small events, the Worker keeps them in D1,
// and /stats (token-protected) adds the checkout outcome from Stripe.
//   POST /api/e      body {t, p, l, r, u}  ->  204   (navigator.sendBeacon, text/plain, no preflight)
//   GET  /api/stats?days=30  Authorization: Bearer <STATS_TOKEN>  ->  JSON
// Bindings: DB (D1, schema in site-worker/migrations). Secrets: STATS_TOKEN, STRIPE_SECRET_KEY.
// A visitor is a hash of (day, IP, user agent, secret): it changes every day and cannot be turned back
// into an IP, so "visitors" means unique visitors per day.

export const EVENT_TYPES = new Set([
  'view',            // landing page opened
  'pricing_seen',    // pricing section scrolled into view
  'demo_click',      // a "Try in browser" link on the landing page
  'buy_click',       // a Buy button on the landing page (label: hero | pricing)
  'demo_open',       // trial demo loaded
  'demo_buy_click',  // Buy button inside the trial demo
  'thanks_view',     // Stripe sent the buyer back to /thanks
]);

const ALLOWED_ORIGINS = ['https://dim7.jp', 'https://formantforge.ormant-orge.workers.dev'];
const BOT_UA = /bot|crawl|spider|slurp|headless|preview|facebookexternalhit|lighthouse|monitor|curl|wget|python|node-fetch/i;
const KEEP_DAYS = 400;

const clip = (v, n) => (typeof v === 'string' ? v.slice(0, n) : '');
const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');

/** Day in Japan time, YYYY-MM-DD. */
export function jstDay(ms) {
  return new Date(ms + 9 * 3600e3).toISOString().slice(0, 10);
}

function corsHeaders(request) {
  const origin = request.headers.get('origin') || '';
  const h = { 'cache-control': 'no-store', vary: 'origin' };
  if (ALLOWED_ORIGINS.includes(origin)) h['access-control-allow-origin'] = origin;
  return h;
}

export function preflight(request) {
  return new Response(null, {
    status: 204,
    headers: { ...corsHeaders(request), 'access-control-allow-methods': 'POST', 'access-control-allow-headers': 'content-type', 'access-control-max-age': '86400' },
  });
}

export async function recordEvent(request, env, now = Date.now()) {
  const done = () => new Response(null, { status: 204, headers: corsHeaders(request) });
  const ua = request.headers.get('user-agent') || '';
  // The secret keeps the daily visitor code from being reversed; without one, record nothing.
  const salt = env.STATS_SALT || env.STATS_TOKEN;
  const fromSite = ALLOWED_ORIGINS.includes(request.headers.get('origin') || '');
  if (!env.DB || !salt || !fromSite || !ua || BOT_UA.test(ua)) return done();
  const text = await request.text();
  if (text.length > 2048) return done();
  let e;
  try { e = JSON.parse(text); } catch { return done(); }
  if (!e || !EVENT_TYPES.has(e.t)) return done();

  const ip = request.headers.get('cf-connecting-ip') || '';
  const day = jstDay(now);
  const vid = hex(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(`${salt}|${day}|${ip}|${ua}`))).slice(0, 16);
  const device = /iPhone|Android.+Mobile|Mobile Safari/i.test(ua) ? 'mobile' : /iPad|Android|Tablet/i.test(ua) ? 'tablet' : 'desktop';
  const country = (request.cf && request.cf.country) || '';
  const ref = clip(e.r, 80).toLowerCase().replace(/^www\./, '');

  await env.DB.prepare(
    'INSERT INTO events (ts, day, type, path, label, ref, utm, country, device, vid) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)',
  ).bind(now, day, e.t, clip(e.p, 120), clip(e.l, 40), ref, clip(e.u, 60), country, device, vid).run();
  return done();
}

function authorized(request, env) {
  const got = (request.headers.get('authorization') || '').replace(/^Bearer\s+/i, '');
  if (!env.STATS_TOKEN || got.length !== env.STATS_TOKEN.length) return false;
  let diff = 0;
  for (let i = 0; i < got.length; i++) diff |= got.charCodeAt(i) ^ env.STATS_TOKEN.charCodeAt(i);
  return diff === 0;
}

/** Every Checkout Session created since `sinceSec` (Stripe ends an unpaid one after 24 h as "expired"). */
async function stripeSessions(env, sinceSec) {
  const out = [];
  let after = '';
  for (let page = 0; page < 20; page++) {
    const q = new URLSearchParams({ limit: '100', 'created[gte]': String(sinceSec) });
    if (after) q.set('starting_after', after);
    const r = await fetch(`https://api.stripe.com/v1/checkout/sessions?${q}`, { headers: { authorization: `Bearer ${env.STRIPE_SECRET_KEY}` } });
    if (!r.ok) throw new Error(`Stripe ${r.status}`);
    const body = await r.json();
    for (const s of body.data || []) {
      if (env.STRIPE_PAYMENT_LINK_ID && s.payment_link !== env.STRIPE_PAYMENT_LINK_ID) continue;
      out.push(s);
    }
    if (!body.has_more || !body.data.length) break;
    after = body.data[body.data.length - 1].id;
  }
  return out;
}

export async function stats(request, env, now = Date.now()) {
  const json = (body, status = 200) => new Response(JSON.stringify(body), { status, headers: { 'content-type': 'application/json', 'cache-control': 'no-store' } });
  if (!authorized(request, env)) return json({ error: 'Wrong or missing token.' }, 401);
  if (!env.DB) return json({ error: 'No database bound (see LAUNCH_PLAYBOOK.md, section Analytics).' }, 503);

  const url = new URL(request.url);
  const days = Math.min(365, Math.max(1, parseInt(url.searchParams.get('days') || '30', 10) || 30));
  const fromDay = jstDay(now - (days - 1) * 86400e3);
  await env.DB.prepare('DELETE FROM events WHERE ts < ?').bind(now - KEEP_DAYS * 86400e3).run();

  const all = (sql, ...args) => env.DB.prepare(sql).bind(...args).all().then((r) => r.results || []);
  const [daily, totals, referrers, campaigns, countries, devices, buyLabels] = await Promise.all([
    all(`SELECT day, type, COUNT(*) AS n, COUNT(DISTINCT vid) AS v FROM events WHERE day >= ? GROUP BY day, type ORDER BY day`, fromDay),
    all(`SELECT type, COUNT(*) AS n, COUNT(DISTINCT day || vid) AS v FROM events WHERE day >= ? GROUP BY type`, fromDay),
    all(`SELECT ref AS k, COUNT(DISTINCT day || vid) AS v FROM events WHERE day >= ? AND type = 'view' AND ref != '' GROUP BY ref ORDER BY v DESC LIMIT 15`, fromDay),
    all(`SELECT utm AS k, COUNT(DISTINCT day || vid) AS v FROM events WHERE day >= ? AND type = 'view' AND utm != '' GROUP BY utm ORDER BY v DESC LIMIT 15`, fromDay),
    all(`SELECT country AS k, COUNT(DISTINCT day || vid) AS v FROM events WHERE day >= ? AND type = 'view' GROUP BY country ORDER BY v DESC LIMIT 15`, fromDay),
    all(`SELECT device AS k, COUNT(DISTINCT day || vid) AS v FROM events WHERE day >= ? AND type = 'view' GROUP BY device ORDER BY v DESC`, fromDay),
    all(`SELECT label AS k, COUNT(*) AS v FROM events WHERE day >= ? AND type IN ('buy_click', 'demo_buy_click') GROUP BY type, label ORDER BY v DESC`, fromDay),
  ]);

  const byDay = {};
  for (const r of daily) (byDay[r.day] ||= { day: r.day })[r.type] = { n: r.n, v: r.v };

  let checkout = null;
  if (env.STRIPE_SECRET_KEY) {
    try {
      const sinceSec = Math.floor(Date.parse(`${fromDay}T00:00:00+09:00`) / 1000);
      const sessions = await stripeSessions(env, sinceSec);
      checkout = { started: sessions.length, paid: 0, abandoned: 0, open: 0, revenue: {}, daily: {} };
      for (const s of sessions) {
        const d = jstDay(s.created * 1000);
        const day = (checkout.daily[d] ||= { started: 0, paid: 0, abandoned: 0 });
        day.started++;
        if (s.status === 'complete' && s.payment_status !== 'unpaid') {
          checkout.paid++; day.paid++;
          const cur = (s.currency || 'usd').toUpperCase();
          checkout.revenue[cur] = (checkout.revenue[cur] || 0) + (s.amount_total || 0) / 100;
        } else if (s.status === 'expired') { checkout.abandoned++; day.abandoned++; } else checkout.open++;
      }
    } catch (err) {
      checkout = { error: String(err.message || err) };
    }
  }

  return json({
    from: fromDay, to: jstDay(now), days,
    totals: Object.fromEntries(totals.map((r) => [r.type, { n: r.n, v: r.v }])),
    daily: Object.values(byDay),
    referrers, campaigns, countries, devices, buyLabels, checkout,
  });
}
