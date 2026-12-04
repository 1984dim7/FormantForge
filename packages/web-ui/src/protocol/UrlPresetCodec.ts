import type { InstrumentSpecJson, SynthParamsJson } from './BridgeProtocol';

/**
 * Shareable instrument URL codec: `#inst=<base64url(utf8(compact json))>`.
 * Pure functions only. Decoding never throws: malformed or tampered input is
 * type-checked, range-clamped, and filled from the supplied fallback.
 */

export interface SharedInstrument {
  name: string;
  spec: InstrumentSpecJson;
  synth: SynthParamsJson;
}

export const INST_HASH_KEY = 'inst';
const MAX_NAME_LENGTH = 80;
const MAX_PAYLOAD_CHARS = 8192;
const VALID_BODY_TYPES = [0, 1, 2, 3, 4, 6, 7, 8, 9, 10];

type Kind = 'int' | 'float' | 'bool';
interface FieldDef<K> {
  key: K;
  kind: Kind;
  min: number;
  max: number;
}

// Ranges mirror the UI slider limits in main.ts; field order defines the wire format.
const SPEC_FIELDS: FieldDef<keyof InstrumentSpecJson>[] = [
  { key: 'presetId', kind: 'int', min: 0, max: 9999 },
  { key: 'bodyType', kind: 'int', min: 0, max: 10 },
  { key: 'boundary', kind: 'int', min: 0, max: 4 },
  { key: 'lengthM', kind: 'float', min: 0.14, max: 1.8 },
  { key: 'widthM', kind: 'float', min: 0.05, max: 1.4 },
  { key: 'thicknessM', kind: 'float', min: 0.003, max: 0.05 },
  { key: 'archHeightM', kind: 'float', min: 0, max: 0.05 },
  { key: 'undercutDepth', kind: 'float', min: 0, max: 0.72 },
  { key: 'ribCount', kind: 'int', min: 0, max: 10 },
  { key: 'ribStiffnessScale', kind: 'float', min: 0.2, max: 3 },
  { key: 'ribHeightM', kind: 'float', min: 0, max: 0.2 },
  { key: 'materialId', kind: 'int', min: 0, max: 39 },
  { key: 'youngsModulusGPa', kind: 'float', min: 0.02, max: 1150 },
  { key: 'anisotropyRatio', kind: 'float', min: 0.03, max: 1 },
  { key: 'poissonRatio', kind: 'float', min: -0.45, max: 0.48 },
  { key: 'densityKgM3', kind: 'float', min: 80, max: 22000 },
  { key: 'rayleighAlpha', kind: 'float', min: 0.05, max: 18 },
  { key: 'grainAngleDeg', kind: 'float', min: -180, max: 180 },
  { key: 'cavityEnabled', kind: 'bool', min: 0, max: 1 },
  { key: 'soundholeRadiusM', kind: 'float', min: 0, max: 0.5 },
  { key: 'stringsEnabled', kind: 'bool', min: 0, max: 1 },
  { key: 'bridgeU', kind: 'float', min: 0, max: 1 },
  { key: 'bridgeV', kind: 'float', min: 0, max: 1 },
  { key: 'waistCurve', kind: 'float', min: 0, max: 1 },
  { key: 'edgeTaperRatio', kind: 'float', min: 0.35, max: 1.2 },
  { key: 'micDistanceRatio', kind: 'float', min: 0.25, max: 3 },
  { key: 'micAngleDeg', kind: 'float', min: 0, max: 90 },
  { key: 'micHeightRatio', kind: 'float', min: -0.5, max: 1.5 },
  { key: 'stringCount', kind: 'int', min: 1, max: 24 },
  { key: 'stringMaterial', kind: 'int', min: 0, max: 4 },
  { key: 'stringGaugeMm', kind: 'float', min: 0.2, max: 2.5 },
  { key: 'stringTensionN', kind: 'float', min: 15, max: 220 }
];

const SYNTH_FIELDS: FieldDef<keyof SynthParamsJson>[] = [
  { key: 'excitation', kind: 'int', min: 0, max: 4 },
  { key: 'pitchTracked', kind: 'bool', min: 0, max: 1 },
  { key: 'strikeU', kind: 'float', min: 0, max: 1 },
  { key: 'strikeV', kind: 'float', min: 0, max: 1 },
  { key: 'hammerHardness', kind: 'float', min: 0, max: 1 },
  { key: 'dampingScale', kind: 'float', min: 0.15, max: 2.8 },
  { key: 'brightness', kind: 'float', min: 0, max: 1 },
  { key: 'stringMix', kind: 'float', min: 0, max: 1 },
  { key: 'inharmonicity', kind: 'float', min: 0, max: 1 },
  { key: 'unisonDetune', kind: 'float', min: 0, max: 1 },
  { key: 'nonlinearity', kind: 'float', min: 0, max: 1 },
  { key: 'stereoWidth', kind: 'float', min: 0, max: 1.5 },
  { key: 'masterGain', kind: 'float', min: 0, max: 1.4 },
  { key: 'rollRate', kind: 'float', min: 0, max: 18 },
  { key: 'strikeAngle', kind: 'float', min: 0, max: 85 },
  { key: 'surfaceTexture', kind: 'float', min: 0, max: 1 },
  { key: 'fxMix', kind: 'float', min: 0, max: 1 },
  { key: 'fxInputGain', kind: 'float', min: 0, max: 2 },
  { key: 'fxInputHpf', kind: 'float', min: 20, max: 2000 },
  { key: 'physicsMode', kind: 'bool', min: 0, max: 1 },
  { key: 'strikeAzimuth', kind: 'float', min: 0, max: 360 },
  { key: 'handDamping', kind: 'float', min: 0, max: 1 },
  { key: 'roomType', kind: 'int', min: 0, max: 7 },
  { key: 'roomMix', kind: 'float', min: 0, max: 1 },
  { key: 'roomSize', kind: 'float', min: 0.5, max: 2 },
  { key: 'roomDecay', kind: 'float', min: 0, max: 1 }
];

function toBase64Url(bytes: Uint8Array): string {
  let bin = '';
  for (let i = 0; i < bytes.length; i += 0x8000) {
    bin += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  }
  return btoa(bin).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
}

function fromBase64Url(text: string): Uint8Array | null {
  if (!/^[A-Za-z0-9_-]*$/.test(text)) return null;
  const b64 = text.replace(/-/g, '+').replace(/_/g, '/');
  const padded = b64 + '='.repeat((4 - (b64.length % 4)) % 4);
  try {
    const bin = atob(padded);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  } catch {
    return null;
  }
}

function round(v: number): number {
  return Number.isFinite(v) ? Math.round(v * 1e6) / 1e6 : 0;
}

function packFields<T>(obj: T, defs: FieldDef<keyof T>[]): number[] {
  return defs.map((d) => {
    const raw = obj[d.key] as unknown;
    if (d.kind === 'bool') return raw ? 1 : 0;
    return typeof raw === 'number' ? round(raw) : 0;
  });
}

function unpackFields<T extends object>(arr: unknown, defs: FieldDef<keyof T>[], fallback: T): T {
  const out = { ...fallback } as Record<string, unknown>;
  const src = Array.isArray(arr) ? arr : [];
  defs.forEach((d, i) => {
    const raw = src[i];
    if (typeof raw !== 'number' || !Number.isFinite(raw)) return;
    if (d.kind === 'bool') {
      out[d.key as string] = raw !== 0;
      return;
    }
    let v = Math.min(d.max, Math.max(d.min, raw));
    if (d.kind === 'int') v = Math.round(v);
    out[d.key as string] = v;
  });
  return out as T;
}

export function encodeInstrumentPayload(inst: SharedInstrument): string {
  const compact = {
    v: 1,
    n: inst.name.slice(0, MAX_NAME_LENGTH),
    s: packFields(inst.spec, SPEC_FIELDS),
    y: packFields(inst.synth, SYNTH_FIELDS)
  };
  return toBase64Url(new TextEncoder().encode(JSON.stringify(compact)));
}

/** Decodes a bare base64url payload. Returns null if unparseable; otherwise a sanitized instrument. */
export function decodeInstrumentPayload(
  payload: string,
  fallback: { spec: InstrumentSpecJson; synth: SynthParamsJson }
): SharedInstrument | null {
  if (payload.length === 0 || payload.length > MAX_PAYLOAD_CHARS) return null;
  const bytes = fromBase64Url(payload);
  if (!bytes) return null;
  let parsed: unknown;
  try {
    parsed = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes));
  } catch {
    return null;
  }
  if (typeof parsed !== 'object' || parsed === null || Array.isArray(parsed)) return null;
  const p = parsed as Record<string, unknown>;
  if (p.v !== 1) return null;

  const spec = unpackFields<InstrumentSpecJson>(p.s, SPEC_FIELDS, fallback.spec);
  if (!VALID_BODY_TYPES.includes(spec.bodyType)) spec.bodyType = fallback.spec.bodyType;
  const name = typeof p.n === 'string' && p.n.trim() ? p.n.slice(0, MAX_NAME_LENGTH) : 'Shared Instrument';
  return { name, spec, synth: unpackFields<SynthParamsJson>(p.y, SYNTH_FIELDS, fallback.synth) };
}

export function encodeInstrumentHash(inst: SharedInstrument): string {
  return `#${INST_HASH_KEY}=${encodeInstrumentPayload(inst)}`;
}

/** Parses `location.hash` (with or without leading `#`). Returns null when no valid `inst=` entry exists. */
export function decodeInstrumentHash(
  hash: string,
  fallback: { spec: InstrumentSpecJson; synth: SynthParamsJson }
): SharedInstrument | null {
  const body = hash.startsWith('#') ? hash.slice(1) : hash;
  for (const part of body.split('&')) {
    if (part.startsWith(`${INST_HASH_KEY}=`)) {
      return decodeInstrumentPayload(part.slice(INST_HASH_KEY.length + 1), fallback);
    }
  }
  return null;
}

export function hasInstrumentHash(hash: string): boolean {
  return /(^#|&)inst=/.test(hash);
}
