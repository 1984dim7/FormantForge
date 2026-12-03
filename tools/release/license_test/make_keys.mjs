// Signs test keys with throwaway key pairs using the Worker's own signing code.
import { signLicense, b64url } from '../../../site-worker/src/license.js';
const gen = () => crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
const a = await gen(), b = await gen();
const pubA = Buffer.from(await crypto.subtle.exportKey('raw', a.publicKey)).toString('base64');
const payload = { v: 1, p: 'ffdesk', e: 'buyer@example.com', o: 'abc123def456', t: 1796000000 };
const good = await signLicense(a.privateKey, payload);
const [seg, sig] = good.slice(4).split('.');
const forged = `FF1-${b64url(new TextEncoder().encode(JSON.stringify({ ...payload, e: 'thief@example.com' })))}.${sig}`;
const otherKey = await signLicense(b.privateKey, payload);
const keys = [];
for (let i = 0; i < 200; i++) keys.push(await signLicense(a.privateKey, { ...payload, t: payload.t + i }));
console.log(JSON.stringify({ pubA, good, forged, otherKey, wrapped: good.slice(0, 40) + '\n  ' + good.slice(40), many: keys }));
