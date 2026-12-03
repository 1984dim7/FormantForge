// License key signing. Shared by the Worker and the round-trip test.
// Format: FF1-<base64url(payload)>.<base64url(ECDSA P-256 SHA-256 raw r||s)>
// The app checks it offline in packages/plugin-juce/src/LicenseVerify.cpp.

const enc = new TextEncoder();

export function b64url(bytes) {
  let s = '';
  for (const b of new Uint8Array(bytes)) s += String.fromCharCode(b);
  return btoa(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
}

export async function importSigningKey(privateJwk) {
  const jwk = typeof privateJwk === 'string' ? JSON.parse(privateJwk) : privateJwk;
  return crypto.subtle.importKey('jwk', jwk, { name: 'ECDSA', namedCurve: 'P-256' }, false, ['sign']);
}

/** payload: { v: 1, p: 'ffdesk', e: email, o: orderId, t: unixSeconds } */
export async function signLicense(signingKey, payload) {
  const seg = b64url(enc.encode(JSON.stringify(payload)));
  const sig = await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, signingKey, enc.encode(seg));
  return `FF1-${seg}.${b64url(sig)}`;
}
