import { HoleSpecJson, InstrumentSpecJson, RibSpecJson, SolvedMeshBundle } from '../protocol/BridgeProtocol';

export const OUTLINE_COUNT = 120;
export const MIN_OUTLINE_R = 0.25;
export const MAX_OUTLINE_R = 1.0;
export const RUBBER_K = (MAX_OUTLINE_R - MIN_OUTLINE_R) * 0.08; // §8.4: 8% of [0.25, 1.0] span

export function makeCircleOutline(r = 0.88): number[] {
  const clamped = Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, r));
  return Array.from({ length: OUTLINE_COUNT }, () => clamped);
}

export function normalizeTheta(theta: number): number {
  let th = theta % (Math.PI * 2);
  if (th < 0) th += Math.PI * 2;
  return th;
}

export function shortestAngleDiff(a: number, b: number): number {
  let d = (a - b) % (Math.PI * 2);
  if (d > Math.PI) d -= Math.PI * 2;
  if (d < -Math.PI) d += Math.PI * 2;
  return d;
}

export function rubberBandValue(x: number, lo = MIN_OUTLINE_R, hi = MAX_OUTLINE_R): {
  display: number;
  clamped: number;
  hitLimit: boolean;
} {
  const k = (hi - lo) * 0.08;
  if (x < lo) {
    const d = lo - x;
    return { display: lo - (d * k) / (d + k), clamped: lo, hitLimit: true };
  }
  if (x > hi) {
    const d = x - hi;
    return { display: hi + (d * k) / (d + k), clamped: hi, hitLimit: true };
  }
  return { display: x, clamped: x, hitLimit: false };
}

export function symmetrizeOutline(arr: number[]): number[] {
  const out = arr.slice();
  const n = out.length;
  for (let i = 1; i < n / 2; i++) {
    const j = n - i;
    const avg = 0.5 * (out[i] + out[j]);
    out[i] = avg;
    out[j] = avg;
  }
  return out;
}

export function smoothOutline(arr: number[], mirror: boolean, passes = 2): number[] {
  let cur = arr.slice();
  const n = cur.length;
  for (let p = 0; p < passes; p++) {
    const next = new Array<number>(n);
    for (let i = 0; i < n; i++) {
      const prev = cur[(i - 1 + n) % n];
      const self = cur[i];
      const nxt = cur[(i + 1) % n];
      next[i] = Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, 0.25 * prev + 0.5 * self + 0.25 * nxt));
    }
    cur = mirror ? symmetrizeOutline(next) : next;
  }
  return cur;
}

export function clampOutlineLimits(arr: number[], mirror: boolean): number[] {
  const n = arr.length;
  let cur = arr.map((v) => Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, v)));
  if (mirror) cur = symmetrizeOutline(cur);
  // Gently cap neighboring step to <= 0.08 to keep FEM triangles well-conditioned (§5.1)
  for (let pass = 0; pass < 4; pass++) {
    for (let i = 0; i < n; i++) {
      const j = (i + 1) % n;
      const diff = cur[j] - cur[i];
      if (Math.abs(diff) > 0.08) {
        const excess = (Math.abs(diff) - 0.08) * 0.5 * Math.sign(diff);
        cur[i] = Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, cur[i] + excess));
        cur[j] = Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, cur[j] - excess));
      }
    }
  }
  return mirror ? symmetrizeOutline(cur) : cur;
}

export function applyClayDrag(
  base: number[],
  theta0: number,
  delta: number,
  sigma: number,
  mirror: boolean
): { display: number[]; clamped: number[]; hitLimit: boolean } {
  const n = base.length;
  const th0 = normalizeTheta(theta0);
  const thM = normalizeTheta(Math.PI * 2 - th0);
  const s = Math.max(0.10, Math.min(0.75, sigma));

  const display = new Array<number>(n);
  const rawClamped = new Array<number>(n);
  let hitLimit = false;

  for (let i = 0; i < n; i++) {
    const th = (Math.PI * 2 * i) / n;
    const d1 = shortestAngleDiff(th, th0);
    let w = Math.exp(-0.5 * (d1 / s) * (d1 / s));
    if (mirror) {
      const d2 = shortestAngleDiff(th, thM);
      w = Math.max(w, Math.exp(-0.5 * (d2 / s) * (d2 / s)));
    }
    const rb = rubberBandValue(base[i] + delta * w);
    display[i] = rb.display;
    rawClamped[i] = rb.clamped;
    if (rb.hitLimit) hitLimit = true;
  }

  return {
    display,
    clamped: clampOutlineLimits(rawClamped, mirror),
    hitLimit
  };
}

export function applyPenStroke(
  radii: number[],
  prevPt: { theta: number; r: number },
  curPt: { theta: number; r: number },
  mirror: boolean
): number[] {
  const out = radii.slice();
  const n = out.length;
  const diff = shortestAngleDiff(curPt.theta, prevPt.theta);
  const stepBins = Math.max(1, Math.ceil((Math.abs(diff) / (Math.PI * 2)) * n) + 1);

  for (let s = 0; s <= stepBins; s++) {
    const t = s / stepBins;
    const th = normalizeTheta(prevPt.theta + diff * t);
    const rVal = Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, prevPt.r + (curPt.r - prevPt.r) * t));
    const idx = Math.round((th / (Math.PI * 2)) * n) % n;
    out[idx] = rVal;
    if (mirror) {
      out[(n - idx) % n] = rVal;
    }
  }
  return out;
}

export function samplePeriodicOutline(radii: number[], theta: number, mirror: boolean): number {
  if (!radii.length) return 1.0;
  let th = normalizeTheta(theta);
  if (mirror) th = Math.min(th, Math.PI * 2 - th);
  const n = radii.length;
  const pos = (th / (Math.PI * 2)) * n;
  const i0 = Math.floor(pos) % n;
  const i1 = (i0 + 1) % n;
  const frac = pos - Math.floor(pos);
  return Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, radii[i0] * (1 - frac) + radii[i1] * frac));
}

export function buildConversionSpecFromBundle(
  bundle: SolvedMeshBundle | null,
  src: InstrumentSpecJson
): InstrumentSpecJson {
  if (src.bodyType === 9 && src.outline && src.outline.length === OUTLINE_COUNT) {
    return {
      ...src,
      outline: src.outline.slice(),
      holes: src.holes ? src.holes.map((h) => ({ ...h })) : undefined,
      ribs: src.ribs ? src.ribs.map((r) => ({ ...r })) : undefined,
      support: src.support
        ? { mode: src.support.mode, points: src.support.points.map((p) => ({ ...p })) }
        : { mode: src.boundary === 2 ? 1 : 0, points: [] }
    };
  }

  const rotate90 = src.bodyType === 7 || src.bodyType === 8 || src.bodyType === 3;
  const mirror = src.bodyType !== 0;

  let outline = makeCircleOutline(0.90);
  let lengthM = Math.max(src.lengthM, 0.25);

  if (bundle && bundle.positions.length >= 12 && bundle.triIndices.length >= 3) {
    const pos = bundle.positions;
    const tris = bundle.triIndices;

    // Collect boundary edges (edges referenced once); for guitar (7), filter top plate (y > 0)
    const edgeMap = new Map<string, [number, number, number]>();
    for (let t = 0; t < tris.length; t += 3) {
      const vs = [tris[t], tris[t + 1], tris[t + 2]];
      if (src.bodyType === 7) {
        const cy = (pos[vs[0] * 3 + 1] + pos[vs[1] * 3 + 1] + pos[vs[2] * 3 + 1]) / 3;
        if (cy < 0) continue;
      }
      for (let e = 0; e < 3; e++) {
        const a = vs[e];
        const b = vs[(e + 1) % 3];
        const lo = Math.min(a, b);
        const hi = Math.max(a, b);
        const key = `${lo}_${hi}`;
        const prev = edgeMap.get(key);
        if (prev) prev[2] += 1;
        else edgeMap.set(key, [lo, hi, 1]);
      }
    }

    let minX = Infinity, maxX = -Infinity, minZ = Infinity, maxZ = -Infinity;
    edgeMap.forEach(([a, b, cnt]) => {
      if (cnt !== 1) return;
      for (const v of [a, b]) {
        const x = pos[v * 3];
        const z = pos[v * 3 + 2];
        minX = Math.min(minX, x);
        maxX = Math.max(maxX, x);
        minZ = Math.min(minZ, z);
        maxZ = Math.max(maxZ, z);
      }
    });

    if (Number.isFinite(minX) && maxX > minX) {
      const cx = 0.5 * (minX + maxX);
      const cz = 0.5 * (minZ + maxZ);
      const mapPt = (vIdx: number): [number, number] => {
        const dx = pos[vIdx * 3] - cx;
        const dz = pos[vIdx * 3 + 2] - cz;
        return rotate90 ? [dz, -dx] : [dx, dz];
      };

      const edges: Array<[number, number, number, number]> = [];
      edgeMap.forEach(([a, b, cnt]) => {
        if (cnt !== 1) return;
        const [ax, az] = mapPt(a);
        const [bx, bz] = mapPt(b);
        edges.push([ax, az, bx, bz]);
      });

      const raw = new Array<number>(OUTLINE_COUNT).fill(0);
      for (let i = 0; i < OUTLINE_COUNT; i++) {
        const th = (Math.PI * 2 * i) / OUTLINE_COUNT;
        const dx = Math.sin(th);
        const dz = -Math.cos(th);
        let bestT = 0;
        for (const [ax, az, bx, bz] of edges) {
          const ex = bx - ax;
          const ez = bz - az;
          const det = dx * -ez - dz * -ex;
          if (Math.abs(det) < 1e-10) continue;
          const t = (ax * -ez - az * -ex) / det;
          const u = (dx * az - dz * ax) / det;
          if (t > 1e-5 && u >= -1e-3 && u <= 1.001) {
            if (t > bestT) bestT = t;
          }
        }
        raw[i] = bestT;
      }
      const maxR = Math.max(...raw);
      if (maxR > 1e-3) {
        lengthM = 2.0 * maxR;
        const norm = raw.map((r) => Math.max(MIN_OUTLINE_R, Math.min(MAX_OUTLINE_R, (r > 1e-5 ? r : maxR * 0.7) / maxR)));
        outline = clampOutlineLimits(norm, mirror);
      }
    }
  }

  let ribs: RibSpecJson[] | undefined = src.ribs ? src.ribs.map((r) => ({ ...r })) : undefined;
  if (!ribs && src.ribCount > 0) {
    if (src.bodyType === 7) {
      const rh = src.ribHeightM || 0.014;
      const gRibs: RibSpecJson[] = [
        { uStart: 0.14, vStart: 0.16, uEnd: 0.62, vEnd: 0.84, width: 0.008, height: rh },
        { uStart: 0.14, vStart: 0.84, uEnd: 0.62, vEnd: 0.16, width: 0.008, height: rh }
      ];
      if (src.ribCount >= 3) gRibs.push({ uStart: 0.10, vStart: 0.24, uEnd: 0.26, vEnd: 0.76, width: 0.007, height: rh * 0.85 });
      if (src.ribCount >= 4) gRibs.push({ uStart: 0.06, vStart: 0.30, uEnd: 0.18, vEnd: 0.70, width: 0.007, height: rh * 0.75 });
      if (src.ribCount >= 5) gRibs.push({ uStart: 0.78, vStart: 0.18, uEnd: 0.78, vEnd: 0.82, width: 0.009, height: rh * 0.90 });
      ribs = gRibs;
    } else if (src.bodyType === 8) {
      ribs = [{ uStart: 0.14, vStart: 0.38, uEnd: 0.86, vEnd: 0.40, width: 0.006, height: src.ribHeightM || 0.012 }];
      if (src.ribCount >= 2) ribs.push({ uStart: 0.42, vStart: 0.62, uEnd: 0.52, vEnd: 0.62, width: 0.006, height: (src.ribHeightM || 0.012) * 0.85 });
    }
  }
  if (ribs && rotate90) {
    ribs = ribs.map((r) => ({
      ...r,
      uStart: r.vStart,
      vStart: 1 - r.uStart,
      uEnd: r.vEnd,
      vEnd: 1 - r.uEnd
    }));
  }

  const holes: HoleSpecJson[] = [];
  if (src.cavityEnabled && src.soundholeRadiusM > 0.004) {
    const su = src.bodyType === 7 ? 0.63 : 0.42;
    const sv = src.bodyType === 7 ? 0.50 : 0.52;
    holes.push(rotate90 ? { u: sv, v: 1 - su, radiusM: src.soundholeRadiusM } : { u: su, v: sv, radiusM: src.soundholeRadiusM });
  }

  return {
    ...src,
    bodyType: 9,
    lengthM,
    widthM: lengthM,
    grainAngleDeg: rotate90 ? (src.grainAngleDeg + 90) % 180 : src.grainAngleDeg,
    bridgeU: rotate90 ? src.bridgeV : src.bridgeU,
    bridgeV: rotate90 ? 1 - src.bridgeU : src.bridgeV,
    outline,
    outlineMirror: mirror,
    holes,
    ribs,
    support: { mode: src.boundary === 2 ? 1 : 0, points: [] }
  };
}
