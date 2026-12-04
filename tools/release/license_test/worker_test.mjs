// Exercises site-worker/src/index.js with a stubbed Stripe API (no network, no real keys).
import worker from '../../../site-worker/src/index.js';
const kp = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
const env = {
  STRIPE_SECRET_KEY: 'rk_test_stub', LICENSE_PRIVATE_JWK: JSON.stringify(await crypto.subtle.exportKey('jwk', kp.privateKey)),
  STRIPE_PRODUCT_ID: 'prod_FF', DOWNLOAD_URL: 'https://example.com/ff.pkg', ASSETS: { fetch: () => new Response('asset') },
};
const sessions = {
  cs_test_paid: { id: 'cs_test_paid', status: 'complete', payment_status: 'paid', created: 1796000000, customer_details: { email: 'a@b.c' }, line_items: { data: [{ price: { product: 'prod_FF' } }] } },
  cs_test_open: { id: 'cs_test_open', status: 'open', payment_status: 'unpaid', created: 1, line_items: { data: [] } },
  cs_test_other: { id: 'cs_test_other', status: 'complete', payment_status: 'paid', created: 1, customer_details: { email: 'x@y.z' }, line_items: { data: [{ price: { product: 'prod_OTHER' } }] } },
};
globalThis.fetch = async (url, init) => {
  if (!init.headers.authorization.startsWith('Bearer ')) throw new Error('no auth');
  const id = new URL(url).pathname.split('/').pop();
  return sessions[id] ? new Response(JSON.stringify(sessions[id])) : new Response('{}', { status: 404 });
};
const call = async (q) => { const r = await worker.fetch(new Request('https://x/api/license' + q), env); return [r.status, await r.json()]; };
const cases = [['?session_id=cs_test_paid', 200], ['?session_id=cs_test_open', 409], ['?session_id=cs_test_other', 403], ['?session_id=cs_test_missing', 404], ['?session_id=../evil', 400], ['', 400]];
let fail = 0;
for (const [q, want] of cases) { const [s, b] = await call(q); const ok = s === want; fail |= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${q || '(none)'} -> ${s} ${b.error || b.key.slice(0, 24) + '… ' + b.email}`); }
const [, a] = await call('?session_id=cs_test_paid'), [, b] = await call('?session_id=cs_test_paid');
const same = a.key.split('.')[0] === b.key.split('.')[0]; fail |= !same; console.log(`${same ? 'ok  ' : 'FAIL'} reload gives the same payload`);
for (const p of ['/thanks?session_id=cs_test_paid', '/refund', '/terms', '/privacy']) {
  const asset = await (await worker.fetch(new Request('https://x' + p), env)).text(); fail |= asset !== 'asset'; console.log(`${asset === 'asset' ? 'ok  ' : 'FAIL'} ${p} is served from static assets`);
}
// Home and trial demo live on the official site (dim7.jp, GitHub Pages).
for (const [p, want] of [['/', 'https://dim7.jp/FormantForge/'], ['/index.html', 'https://dim7.jp/FormantForge/'], ['/demo/?edition=trial', 'https://dim7.jp/FormantForge/demo/?edition=trial']]) {
  const r = await worker.fetch(new Request('https://x' + p), env); const loc = r.headers.get('location');
  const ok = r.status === 302 && loc === want; fail |= !ok; console.log(`${ok ? 'ok  ' : 'FAIL'} ${p} -> ${r.status} ${loc}`);
}
process.exit(fail);
