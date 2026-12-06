// Exercises the site analytics in site-worker (POST /api/e, GET /api/stats) against an in-memory SQLite
// standing in for D1 and a stubbed Stripe list API. No network, no real keys.
import { readFileSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import worker from '../../../site-worker/src/index.js';

const sqlite = new DatabaseSync(':memory:');
sqlite.exec(readFileSync(new URL('../../../site-worker/migrations/0001_events.sql', import.meta.url), 'utf8'));
const DB = { // the slice of the D1 API that stats.js uses
  prepare: (sql) => ({
    bind: (...args) => ({
      run: async () => sqlite.prepare(sql).run(...args),
      all: async () => ({ results: sqlite.prepare(sql).all(...args).map((r) => ({ ...r })) }),
    }),
  }),
};
const env = { DB, STATS_TOKEN: 'tok-123', STRIPE_SECRET_KEY: 'rk_test_stub', ASSETS: { fetch: () => new Response('asset') } };

const nowSec = Math.floor(Date.now() / 1000);
const stripeSessions = [
  { id: 'cs_1', created: nowSec - 60, status: 'complete', payment_status: 'paid', amount_total: 2900, currency: 'usd' },
  { id: 'cs_2', created: nowSec - 120, status: 'expired', payment_status: 'unpaid', amount_total: 2900, currency: 'usd' },
  { id: 'cs_3', created: nowSec - 180, status: 'expired', payment_status: 'unpaid', amount_total: 2900, currency: 'usd' },
  { id: 'cs_4', created: nowSec - 30, status: 'open', payment_status: 'unpaid', amount_total: 2900, currency: 'usd' },
];
globalThis.fetch = async (url, init) => {
  if (!init.headers.authorization.startsWith('Bearer rk_')) throw new Error('no auth');
  const u = new URL(url);
  if (u.pathname !== '/v1/checkout/sessions') return new Response('{}', { status: 404 });
  // Two pages, to cover starting_after.
  const after = u.searchParams.get('starting_after');
  const data = after ? stripeSessions.slice(2) : stripeSessions.slice(0, 2);
  return new Response(JSON.stringify({ data, has_more: !after }));
};

const UA_A = 'Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) Mobile Safari';
const UA_B = 'Mozilla/5.0 (Macintosh; Intel Mac OS X 14_0) Safari';
const send = (ev, ua, ip, origin = 'https://dim7.jp') => worker.fetch(new Request('https://x/api/e', {
  method: 'POST', body: typeof ev === 'string' ? ev : JSON.stringify(ev),
  headers: { 'user-agent': ua, 'cf-connecting-ip': ip, origin, 'content-type': 'text/plain' },
}), env);

let fail = 0;
const check = (name, ok, detail = '') => { fail |= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${detail ? ': ' + detail : ''}`); };

let r = await send({ t: 'view', p: '/FormantForge/', r: 'l.instagram.com', u: 'instagram' }, UA_A, '1.1.1.1');
check('event accepted with CORS for dim7.jp', r.status === 204 && r.headers.get('access-control-allow-origin') === 'https://dim7.jp');
await send({ t: 'view', p: '/FormantForge/', r: 'l.instagram.com', u: 'instagram' }, UA_A, '1.1.1.1'); // reload, same visitor
await send({ t: 'view', p: '/FormantForge/', r: 'www.google.com' }, UA_B, '2.2.2.2');
await send({ t: 'pricing_seen' }, UA_A, '1.1.1.1');
await send({ t: 'buy_click', l: 'pricing' }, UA_A, '1.1.1.1');
await send({ t: 'demo_open' }, UA_B, '2.2.2.2');
await send({ t: 'thanks_view' }, UA_A, '1.1.1.1');
// Must be ignored:
await send({ t: 'view' }, 'Googlebot/2.1 (+http://www.google.com/bot.html)', '3.3.3.3');
await send({ t: 'drop_table' }, UA_B, '4.4.4.4');
await send('not json', UA_B, '4.4.4.4');
await send(JSON.stringify({ t: 'view', p: 'x'.repeat(4000) }), UA_B, '4.4.4.4');
r = await send({ t: 'view' }, UA_B, '5.5.5.5', 'https://evil.example');
check('foreign origin gets no CORS header', !r.headers.get('access-control-allow-origin'));
await worker.fetch(new Request('https://x/api/e', { method: 'POST', body: '{"t":"view"}', headers: { 'user-agent': UA_B } }), env); // no Origin (curl)
const rows = sqlite.prepare('SELECT COUNT(*) AS n FROM events').get().n;
check('bots, foreign or missing origins, unknown types, bad and oversized bodies are dropped', rows === 7, `${rows} rows`);
const ips = sqlite.prepare("SELECT COUNT(*) AS n FROM events WHERE vid LIKE '%1.1.1.1%' OR path LIKE '%1.1.1.1%'").get().n;
check('no raw IP stored', ips === 0);

r = await worker.fetch(new Request('https://x/api/stats?days=7'), env);
check('stats without token -> 401', r.status === 401);
r = await worker.fetch(new Request('https://x/api/stats?days=7', { headers: { authorization: 'Bearer wrong-1' } }), env);
check('stats with wrong token -> 401', r.status === 401);
r = await worker.fetch(new Request('https://x/api/stats?days=7', { headers: { authorization: 'Bearer tok-123' } }), env);
const s = await r.json();
check('stats with token -> 200', r.status === 200, JSON.stringify(s.totals));
check('visitors are unique per day', s.totals.view.v === 2 && s.totals.view.n === 3, `v=${s.totals.view.v} n=${s.totals.view.n}`);
check('referrer host normalised', s.referrers.some((x) => x.k === 'google.com'));
check('utm counted', s.campaigns[0] && s.campaigns[0].k === 'instagram' && s.campaigns[0].v === 1);
check('device split', s.devices.length === 2);
const c = s.checkout;
check('Stripe: started / paid / abandoned / open', c.started === 4 && c.paid === 1 && c.abandoned === 2 && c.open === 1, JSON.stringify(c));
check('Stripe: revenue', c.revenue.USD === 29);

const noDb = { ...env, DB: undefined };
r = await send({ t: 'view' }, UA_A, '1.1.1.1');
r = await worker.fetch(new Request('https://x/api/e', { method: 'POST', body: '{"t":"view"}', headers: { 'user-agent': UA_A, origin: 'https://dim7.jp' } }), noDb);
check('no database bound: events still answer 204', r.status === 204);
r = await worker.fetch(new Request('https://x/stats'), env);
check('/stats page is served from static assets', (await r.text()) === 'asset');
process.exit(fail);
