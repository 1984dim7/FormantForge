import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { SolvedMeshBundle } from '../protocol/BridgeProtocol';

export interface DisplayBodyResult {
  geometry: THREE.BufferGeometry;
  vertexSourceMap: Uint32Array;
  inspectAttr: THREE.BufferAttribute;
  isExtrudedShell: boolean;
}

/**
 * Builds the 3D display geometry from a SolvedMeshBundle.
 * Open thin shells (boards, plates, soundboards) are visually extruded symmetrically
 * along vertex normals using thicknessM with closed rim walls so side silhouettes read
 * as physical slabs rather than paper-thin polygons. Closed 3D bodies and thick
 * tessellations pass through unchanged.
 */
export function buildDisplayBodyGeometry(bundle: SolvedMeshBundle, thicknessM: number): DisplayBodyResult {
  const nv = bundle.vertexCount;
  const srcPos = bundle.positions;
  const srcNorm = bundle.normals;
  const srcUv = bundle.uvs;
  const srcIdx = bundle.triIndices;

  // Detect open shells by counting undirected boundary edges referenced by a single triangle.
  const edgeCounts = new Map<string, { a: number; b: number; count: number }>();
  for (let t = 0; t + 2 < srcIdx.length; t += 3) {
    const tri = [srcIdx[t], srcIdx[t + 1], srcIdx[t + 2]];
    for (let e = 0; e < 3; e++) {
      const a = tri[e];
      const b = tri[(e + 1) % 3];
      const key = a < b ? `${a}_${b}` : `${b}_${a}`;
      const existing = edgeCounts.get(key);
      if (existing) {
        existing.count++;
      } else {
        edgeCounts.set(key, { a, b, count: 1 });
      }
    }
  }

  const boundaryEdges: Array<{ a: number; b: number }> = [];
  edgeCounts.forEach((entry) => {
    if (entry.count === 1) {
      boundaryEdges.push({ a: entry.a, b: entry.b });
    }
  });

  const shouldExtrude = boundaryEdges.length > 0 && thicknessM > 0.0005 && nv > 0 && srcIdx.length >= 3;
  const visModes = Math.min(8, bundle.visModeCount);

  if (!shouldExtrude) {
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(srcPos), 3));
    geo.setAttribute('normal', new THREE.BufferAttribute(new Float32Array(srcNorm), 3));
    geo.setAttribute('uv', new THREE.BufferAttribute(new Float32Array(srcUv), 2));
    geo.setIndex(new THREE.BufferAttribute(new Uint32Array(srcIdx), 1));

    for (let m = 0; m < 8; m++) {
      const attr = new Float32Array(nv);
      if (m < visModes) {
        attr.set(bundle.modeShapes.subarray(m * nv, m * nv + nv));
      }
      geo.setAttribute(`aMode${m}`, new THREE.BufferAttribute(attr, 1));
    }

    const inspectAttr = new THREE.BufferAttribute(new Float32Array(nv), 1);
    geo.setAttribute('aInspect', inspectAttr);
    geo.computeBoundingSphere();
    geo.computeBoundingBox();

    const vertexSourceMap = new Uint32Array(nv);
    for (let i = 0; i < nv; i++) vertexSourceMap[i] = i;

    return { geometry: geo, vertexSourceMap, inspectAttr, isExtrudedShell: false };
  }

  const halfThick = Math.max(0.0012, Math.min(0.025, thicknessM * 0.5));
  const rimVertCount = boundaryEdges.length * 4;
  const totalVerts = nv * 2 + rimVertCount;
  const totalTris = srcIdx.length * 2 + boundaryEdges.length * 6;

  const positions = new Float32Array(totalVerts * 3);
  const normals = new Float32Array(totalVerts * 3);
  const uvs = new Float32Array(totalVerts * 2);
  const indices = new Uint32Array(totalTris);
  const vertexSourceMap = new Uint32Array(totalVerts);
  const modeArrays = Array.from({ length: 8 }, () => new Float32Array(totalVerts));

  // Top sheet [0..nv-1] and Bottom sheet [nv..2*nv-1]
  for (let i = 0; i < nv; i++) {
    const i3 = i * 3;
    const i2 = i * 2;
    let nx = srcNorm[i3];
    let ny = srcNorm[i3 + 1];
    let nz = srcNorm[i3 + 2];
    const nLen = Math.hypot(nx, ny, nz);
    if (nLen > 1e-6) {
      nx /= nLen;
      ny /= nLen;
      nz /= nLen;
    } else {
      nx = 0;
      ny = 1;
      nz = 0;
    }

    const top3 = i3;
    positions[top3] = srcPos[i3] + nx * halfThick;
    positions[top3 + 1] = srcPos[i3 + 1] + ny * halfThick;
    positions[top3 + 2] = srcPos[i3 + 2] + nz * halfThick;
    normals[top3] = nx;
    normals[top3 + 1] = ny;
    normals[top3 + 2] = nz;
    uvs[i2] = srcUv[i2];
    uvs[i2 + 1] = srcUv[i2 + 1];
    vertexSourceMap[i] = i;

    const botIdx = nv + i;
    const bot3 = botIdx * 3;
    const bot2 = botIdx * 2;
    positions[bot3] = srcPos[i3] - nx * halfThick;
    positions[bot3 + 1] = srcPos[i3 + 1] - ny * halfThick;
    positions[bot3 + 2] = srcPos[i3 + 2] - nz * halfThick;
    normals[bot3] = -nx;
    normals[bot3 + 1] = -ny;
    normals[bot3 + 2] = -nz;
    uvs[bot2] = srcUv[i2];
    uvs[bot2 + 1] = srcUv[i2 + 1];
    vertexSourceMap[botIdx] = i;

    for (let m = 0; m < visModes; m++) {
      const val = bundle.modeShapes[m * nv + i];
      modeArrays[m][i] = val;
      modeArrays[m][botIdx] = val;
    }
  }

  // Copy top triangles & reverse bottom winding
  const halfIndices = srcIdx.length;
  for (let t = 0; t + 2 < halfIndices; t += 3) {
    const i0 = srcIdx[t];
    const i1 = srcIdx[t + 1];
    const i2 = srcIdx[t + 2];
    indices[t] = i0;
    indices[t + 1] = i1;
    indices[t + 2] = i2;

    indices[halfIndices + t] = nv + i0;
    indices[halfIndices + t + 1] = nv + i2;
    indices[halfIndices + t + 2] = nv + i1;
  }

  // Side rim quads along every boundary edge
  let vCursor = nv * 2;
  let idxCursor = halfIndices * 2;
  const edgeVec = new THREE.Vector3();
  const avgNorm = new THREE.Vector3();
  const rimNorm = new THREE.Vector3();

  for (const { a, b } of boundaryEdges) {
    const a3 = a * 3;
    const b3 = b * 3;
    edgeVec.set(
      srcPos[b3] - srcPos[a3],
      srcPos[b3 + 1] - srcPos[a3 + 1],
      srcPos[b3 + 2] - srcPos[a3 + 2]
    );
    avgNorm.set(
      normals[a3] + normals[b3],
      normals[a3 + 1] + normals[b3 + 1],
      normals[a3 + 2] + normals[b3 + 2]
    );
    if (avgNorm.lengthSq() < 1e-8) avgNorm.set(0, 1, 0);
    avgNorm.normalize();

    rimNorm.crossVectors(edgeVec, avgNorm);
    if (rimNorm.lengthSq() < 1e-8) {
      rimNorm.set(edgeVec.z, 0, -edgeVec.x);
    }
    if (rimNorm.lengthSq() < 1e-8) {
      rimNorm.set(1, 0, 0);
    }
    rimNorm.normalize();

    const vTopA = vCursor;
    const vTopB = vCursor + 1;
    const vBotB = vCursor + 2;
    const vBotA = vCursor + 3;

    const copyVert = (dst: number, srcSheetIdx: number, srcOriginal: number) => {
      const d3 = dst * 3;
      const s3 = srcSheetIdx * 3;
      const d2 = dst * 2;
      const o2 = srcOriginal * 2;
      positions[d3] = positions[s3];
      positions[d3 + 1] = positions[s3 + 1];
      positions[d3 + 2] = positions[s3 + 2];
      normals[d3] = rimNorm.x;
      normals[d3 + 1] = rimNorm.y;
      normals[d3 + 2] = rimNorm.z;
      uvs[d2] = srcUv[o2];
      uvs[d2 + 1] = srcUv[o2 + 1];
      vertexSourceMap[dst] = srcOriginal;
      for (let m = 0; m < visModes; m++) {
        modeArrays[m][dst] = modeArrays[m][srcOriginal];
      }
    };

    copyVert(vTopA, a, a);
    copyVert(vTopB, b, b);
    copyVert(vBotB, nv + b, b);
    copyVert(vBotA, nv + a, a);

    indices[idxCursor] = vTopA;
    indices[idxCursor + 1] = vBotA;
    indices[idxCursor + 2] = vBotB;
    indices[idxCursor + 3] = vTopA;
    indices[idxCursor + 4] = vBotB;
    indices[idxCursor + 5] = vTopB;

    vCursor += 4;
    idxCursor += 6;
  }

  const geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geo.setAttribute('normal', new THREE.BufferAttribute(normals, 3));
  geo.setAttribute('uv', new THREE.BufferAttribute(uvs, 2));
  geo.setIndex(new THREE.BufferAttribute(indices, 1));

  for (let m = 0; m < 8; m++) {
    geo.setAttribute(`aMode${m}`, new THREE.BufferAttribute(modeArrays[m], 1));
  }

  const inspectAttr = new THREE.BufferAttribute(new Float32Array(totalVerts), 1);
  geo.setAttribute('aInspect', inspectAttr);
  geo.computeBoundingSphere();
  geo.computeBoundingBox();

  return { geometry: geo, vertexSourceMap, inspectAttr, isExtrudedShell: true };
}

/**
 * Builds 3D rectangular structural bracing ribs using an InstancedMesh.
 */
export function buildRibMesh(ribSegments: Float32Array, ribHeightM: number): THREE.InstancedMesh | null {
  const segCount = Math.floor(ribSegments.length / 6);
  if (segCount <= 0) return null;

  const unitBox = new THREE.BoxGeometry(1, 1, 1);
  const mat = new THREE.MeshStandardMaterial({
    color: 0xd1a26a,
    roughness: 0.54,
    metalness: 0.05
  });
  const inst = new THREE.InstancedMesh(unitBox, mat, segCount);
  inst.castShadow = true;
  inst.receiveShadow = true;

  const width = Math.max(0.004, Math.min(0.014, ribHeightM * 0.55));
  const height = Math.max(0.006, Math.min(0.028, ribHeightM));
  const p0 = new THREE.Vector3();
  const p1 = new THREE.Vector3();
  const dir = new THREE.Vector3();
  const mid = new THREE.Vector3();
  const up = new THREE.Vector3(0, 1, 0);
  const xAxis = new THREE.Vector3();
  const yAxis = new THREE.Vector3();
  const rotMat = new THREE.Matrix4();
  const quat = new THREE.Quaternion();
  const scale = new THREE.Vector3();
  const mat4 = new THREE.Matrix4();

  for (let i = 0; i < segCount; i++) {
    const o = i * 6;
    p0.set(ribSegments[o], ribSegments[o + 1], ribSegments[o + 2]);
    p1.set(ribSegments[o + 3], ribSegments[o + 4], ribSegments[o + 5]);
    dir.subVectors(p1, p0);
    const len = dir.length();
    if (len < 1e-5) {
      scale.set(0, 0, 0);
      quat.identity();
      mat4.compose(p0, quat, scale);
      inst.setMatrixAt(i, mat4);
      continue;
    }
    dir.divideScalar(len);
    mid.addVectors(p0, p1).multiplyScalar(0.5);
    mid.y -= height * 0.45;

    xAxis.crossVectors(up, dir);
    if (xAxis.lengthSq() < 1e-6) {
      xAxis.set(1, 0, 0);
    } else {
      xAxis.normalize();
    }
    yAxis.crossVectors(dir, xAxis).normalize();
    rotMat.makeBasis(xAxis, yAxis, dir);
    quat.setFromRotationMatrix(rotMat);
    scale.set(width, height, len);
    mat4.compose(mid, quat, scale);
    inst.setMatrixAt(i, mat4);
  }
  inst.instanceMatrix.needsUpdate = true;
  return inst;
}

/**
 * Creates a custom shaded material for coupled 3D waveguide strings that oscillates
 * in standing-wave half-sine envelopes when energized.
 */
export function createStringShaderMaterial(): THREE.ShaderMaterial {
  return new THREE.ShaderMaterial({
    transparent: true,
    uniforms: {
      uTime: { value: 0 },
      uActiveGlow: { value: 0 },
      uStrikeFlash: { value: 0 },
      uBaseColor: { value: new THREE.Color(0x92ecff) }
    },
    vertexShader: /* glsl */ `
      attribute float aStringT;
      uniform float uTime;
      uniform float uActiveGlow;
      uniform float uStrikeFlash;
      varying vec3 vNormalView;
      varying vec3 vViewDir;
      varying float vEnv;

      void main() {
        float env = sin(3.14159265 * aStringT);
        vEnv = env;
        float amp = (uActiveGlow * 0.0045 + uStrikeFlash * 0.003) * env;
        float vib = sin(uTime * 68.0 + position.x * 18.0) + 0.45 * sin(uTime * 136.0 + aStringT * 6.28318);
        vec3 displaced = position + vec3(0.0, 1.0, 0.35) * (amp * vib);
        vec4 mvPos = modelViewMatrix * vec4(displaced, 1.0);
        vNormalView = normalize(normalMatrix * normal);
        vViewDir = normalize(-mvPos.xyz);
        gl_Position = projectionMatrix * mvPos;
      }
    `,
    fragmentShader: /* glsl */ `
      uniform vec3 uBaseColor;
      uniform float uActiveGlow;
      uniform float uStrikeFlash;
      varying vec3 vNormalView;
      varying vec3 vViewDir;
      varying float vEnv;

      void main() {
        vec3 N = normalize(vNormalView);
        vec3 V = normalize(vViewDir);
        vec3 L = normalize(vec3(0.45, 0.85, 0.5));
        vec3 H = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), 64.0) * 0.9;
        float fresnel = pow(1.0 - max(dot(N, V), 0.0), 2.5);
        vec3 energyTint = vec3(0.24, 0.95, 1.0);
        float energy = clamp(uActiveGlow * 1.15 + uStrikeFlash * 0.7, 0.0, 1.0) * (0.35 + 0.65 * vEnv);
        vec3 col = mix(uBaseColor, energyTint, energy * 0.75);
        col += vec3(0.95, 0.98, 1.0) * spec + energyTint * fresnel * (0.25 + 0.55 * energy);
        gl_FragColor = vec4(col, 0.78 + 0.22 * energy);
      }
    `
  });
}

/**
 * Builds cylindrical multi-segment waveguide strings with longitudinal aStringT attributes.
 */
export function buildStringMesh(
  stringSegments: Float32Array,
  gaugeMm: number,
  material: THREE.ShaderMaterial
): THREE.Mesh | null {
  const segCount = Math.floor(stringSegments.length / 6);
  if (segCount <= 0) return null;

  const radialSegs = 6;
  const lengthSegs = 12;
  const ringStride = radialSegs;
  const vertsPerString = (lengthSegs + 1) * ringStride;
  const trisPerString = lengthSegs * radialSegs * 2;
  const radius = Math.max(0.0009, Math.min(0.0032, gaugeMm * 0.0012));

  const positions = new Float32Array(segCount * vertsPerString * 3);
  const normals = new Float32Array(segCount * vertsPerString * 3);
  const stringT = new Float32Array(segCount * vertsPerString);
  const indices = new Uint32Array(segCount * trisPerString * 3);

  const p0 = new THREE.Vector3();
  const p1 = new THREE.Vector3();
  const tangent = new THREE.Vector3();
  const up = new THREE.Vector3(0, 1, 0);
  const binorm = new THREE.Vector3();
  const norm = new THREE.Vector3();

  let vBase = 0;
  let iBase = 0;
  for (let s = 0; s < segCount; s++) {
    const o = s * 6;
    p0.set(stringSegments[o], stringSegments[o + 1], stringSegments[o + 2]);
    p1.set(stringSegments[o + 3], stringSegments[o + 4], stringSegments[o + 5]);
    tangent.subVectors(p1, p0);
    if (tangent.lengthSq() < 1e-10) tangent.set(1, 0, 0);
    tangent.normalize();

    binorm.crossVectors(tangent, up);
    if (binorm.lengthSq() < 1e-6) binorm.set(0, 0, 1);
    binorm.normalize();
    norm.crossVectors(binorm, tangent).normalize();

    for (let li = 0; li <= lengthSegs; li++) {
      const t = li / lengthSegs;
      const cx = p0.x + (p1.x - p0.x) * t;
      const cy = p0.y + (p1.y - p0.y) * t;
      const cz = p0.z + (p1.z - p0.z) * t;

      for (let ri = 0; ri < radialSegs; ri++) {
        const ang = (Math.PI * 2 * ri) / radialSegs;
        const ca = Math.cos(ang);
        const sa = Math.sin(ang);
        const nx = binorm.x * ca + norm.x * sa;
        const ny = binorm.y * ca + norm.y * sa;
        const nz = binorm.z * ca + norm.z * sa;

        const vIdx = vBase + li * ringStride + ri;
        positions[vIdx * 3] = cx + nx * radius;
        positions[vIdx * 3 + 1] = cy + ny * radius;
        positions[vIdx * 3 + 2] = cz + nz * radius;
        normals[vIdx * 3] = nx;
        normals[vIdx * 3 + 1] = ny;
        normals[vIdx * 3 + 2] = nz;
        stringT[vIdx] = t;
      }
    }

    for (let li = 0; li < lengthSegs; li++) {
      for (let ri = 0; ri < radialSegs; ri++) {
        const nextRi = (ri + 1) % radialSegs;
        const a = vBase + li * ringStride + ri;
        const b = vBase + li * ringStride + nextRi;
        const c = vBase + (li + 1) * ringStride + nextRi;
        const d = vBase + (li + 1) * ringStride + ri;
        indices[iBase++] = a;
        indices[iBase++] = d;
        indices[iBase++] = c;
        indices[iBase++] = a;
        indices[iBase++] = c;
        indices[iBase++] = b;
      }
    }

    vBase += vertsPerString;
  }

  const geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geo.setAttribute('normal', new THREE.BufferAttribute(normals, 3));
  geo.setAttribute('aStringT', new THREE.BufferAttribute(stringT, 1));
  geo.setIndex(new THREE.BufferAttribute(indices, 1));

  const mesh = new THREE.Mesh(geo, material);
  mesh.castShadow = true;
  return mesh;
}

/**
 * Builds a small-diaphragm studio condenser microphone oriented with its capsule facing +Z
 * (Three.js lookAt aligns local +Z with the target vector).
 */
export function buildCondenserMicMesh(accentHex: number): THREE.Group {
  const group = new THREE.Group();

  const bodyMat = new THREE.MeshStandardMaterial({
    color: 0x1a2230,
    roughness: 0.36,
    metalness: 0.72,
    transparent: true,
    opacity: 0.45,
    depthWrite: false
  });
  const body = new THREE.Mesh(new THREE.CylinderGeometry(0.011, 0.012, 0.072, 16), bodyMat);
  body.rotation.x = Math.PI / 2;
  body.position.z = -0.014;
  group.add(body);

  const grilleMat = new THREE.MeshStandardMaterial({
    color: 0xb9c7d9,
    roughness: 0.25,
    metalness: 0.9,
    transparent: true,
    opacity: 0.45,
    depthWrite: false
  });
  const capsule = new THREE.Mesh(new THREE.CylinderGeometry(0.0105, 0.0105, 0.022, 16), grilleMat);
  capsule.rotation.x = Math.PI / 2;
  capsule.position.z = 0.032;
  group.add(capsule);

  const capTip = new THREE.Mesh(new THREE.SphereGeometry(0.0105, 16, 10, 0, Math.PI * 2, 0, Math.PI / 2), grilleMat);
  capTip.rotation.x = Math.PI / 2;
  capTip.position.z = 0.043;
  group.add(capTip);

  const shockRing = new THREE.Mesh(
    new THREE.TorusGeometry(0.016, 0.0022, 8, 24),
    new THREE.MeshStandardMaterial({
      color: 0x3b4b63,
      roughness: 0.48,
      metalness: 0.5,
      transparent: true,
      opacity: 0.45,
      depthWrite: false
    })
  );
  shockRing.position.z = -0.004;
  group.add(shockRing);

  const led = new THREE.Mesh(
    new THREE.SphereGeometry(0.003, 10, 8),
    new THREE.MeshBasicMaterial({ color: accentHex, transparent: true, opacity: 0.75, depthWrite: false })
  );
  led.position.set(0, 0.0115, 0.006);
  group.add(led);

  return group;
}

/**
 * Loads the CC0 studio condenser microphone GLB asset, aims its +Y capsule along +Z
 * for Three.js lookAt(target), and renders it semi-translucent without occluding the instrument.
 */
export async function loadCondenserMicModel(
  url = './assets/condenser-studio-microphone.glb'
): Promise<THREE.Group | null> {
  try {
    const loader = new GLTFLoader();
    const gltf = await loader.loadAsync(url);
    const root = gltf.scene;
    const box = new THREE.Box3().setFromObject(root);
    const size = new THREE.Vector3();
    const center = new THREE.Vector3();
    box.getSize(size);
    box.getCenter(center);

    const maxDim = Math.max(size.x, size.y, size.z, 1e-4);
    const targetSize = 0.165;
    const s = targetSize / maxDim;

    root.scale.setScalar(s);
    root.position.set(-center.x * s, -center.y * s, -center.z * s);
    root.traverse((obj) => {
      const mesh = obj as THREE.Mesh;
      if (!mesh.isMesh) return;
      mesh.castShadow = false;
      mesh.receiveShadow = false;
      const makeTranslucent = (mat: THREE.Material): THREE.Material => {
        const cloned = mat.clone();
        cloned.transparent = true;
        cloned.opacity = 0.42;
        cloned.depthWrite = false;
        cloned.needsUpdate = true;
        return cloned;
      };
      if (Array.isArray(mesh.material)) {
        mesh.material = mesh.material.map(makeTranslucent);
      } else if (mesh.material) {
        mesh.material = makeTranslucent(mesh.material);
      }
    });

    const pivot = new THREE.Group();
    pivot.add(root);
    pivot.rotation.x = Math.PI / 2;

    const wrapper = new THREE.Group();
    wrapper.add(pivot);
    return wrapper;
  } catch {
    return null;
  }
}

/**
 * Builds a sculpted acoustic bridge (carved maple arch for violin/cello, ebony+saddle otherwise).
 */
export function buildBridgeMesh(bodyType?: number): THREE.Group {
  const group = new THREE.Group();

  if (bodyType === 8) {
    // Violin / Cello sculpted maple arch bridge with two feet + tapered top crest
    const mapleMat = new THREE.MeshStandardMaterial({ color: 0xd9b37c, roughness: 0.56, metalness: 0.05 });
    const crestMat = new THREE.MeshStandardMaterial({ color: 0xecd0a2, roughness: 0.42, metalness: 0.06 });

    const footL = new THREE.Mesh(new THREE.BoxGeometry(0.011, 0.005, 0.016), mapleMat);
    footL.position.set(0, 0.0025, -0.022);
    footL.castShadow = true;

    const footR = new THREE.Mesh(new THREE.BoxGeometry(0.011, 0.005, 0.016), mapleMat);
    footR.position.set(0, 0.0025, 0.022);
    footR.castShadow = true;

    const bodyPlate = new THREE.Mesh(new THREE.BoxGeometry(0.007, 0.020, 0.056), mapleMat);
    bodyPlate.position.set(0, 0.014, 0);
    bodyPlate.castShadow = true;
    bodyPlate.receiveShadow = true;

    const heartCutout = new THREE.Mesh(
      new THREE.CylinderGeometry(0.0055, 0.0055, 0.0085, 14),
      new THREE.MeshStandardMaterial({ color: 0x1e1510, roughness: 0.85, metalness: 0.05 })
    );
    heartCutout.rotation.z = Math.PI / 2;
    heartCutout.position.set(0, 0.015, 0);

    const archCrest = new THREE.Mesh(new THREE.CylinderGeometry(0.032, 0.032, 0.006, 20, 1, false, -0.75, 1.5), crestMat);
    archCrest.rotation.z = Math.PI / 2;
    archCrest.position.set(0, -0.004, 0);
    archCrest.castShadow = true;

    group.add(footL, footR, bodyPlate, heartCutout, archCrest);
    return group;
  }

  const base = new THREE.Mesh(
    new THREE.BoxGeometry(0.026, 0.012, 0.078),
    new THREE.MeshStandardMaterial({ color: 0x261712, roughness: 0.44, metalness: 0.08 })
  );
  base.castShadow = true;
  base.receiveShadow = true;
  group.add(base);

  const saddle = new THREE.Mesh(
    new THREE.BoxGeometry(0.0055, 0.0065, 0.068),
    new THREE.MeshStandardMaterial({ color: 0xf4b860, roughness: 0.28, metalness: 0.55 })
  );
  saddle.position.y = 0.008;
  saddle.castShadow = true;
  group.add(saddle);

  return group;
}

/**
 * Builds a translucent dipole acoustic radiation lobe envelope centered at the instrument.
 */
export function buildRadiationLobeMesh(): {
  group: THREE.Group;
  uniforms: { uTime: { value: number }; uEnergy: { value: number } };
} {
  const group = new THREE.Group();
  const baseGeo = new THREE.SphereGeometry(0.5, 42, 28);
  const pos = baseGeo.getAttribute('position') as THREE.BufferAttribute;
  const v = new THREE.Vector3();
  for (let i = 0; i < pos.count; i++) {
    v.fromBufferAttribute(pos, i);
    const len = Math.max(1e-6, v.length());
    const cosTheta = v.y / len;
    const lobe = 0.22 + 0.78 * Math.pow(Math.abs(cosTheta), 1.35);
    v.multiplyScalar(lobe);
    pos.setXYZ(i, v.x, v.y, v.z);
  }
  baseGeo.computeVertexNormals();

  const uniforms = {
    uTime: { value: 0 },
    uEnergy: { value: 0.25 }
  };

  const lobeMat = new THREE.ShaderMaterial({
    transparent: true,
    depthWrite: false,
    side: THREE.DoubleSide,
    blending: THREE.AdditiveBlending,
    uniforms,
    vertexShader: /* glsl */ `
      varying vec3 vNormalV;
      varying vec3 vViewV;
      varying float vPolar;
      void main() {
        vPolar = abs(normalize(position).y);
        vec4 mv = modelViewMatrix * vec4(position, 1.0);
        vNormalV = normalize(normalMatrix * normal);
        vViewV = normalize(-mv.xyz);
        gl_Position = projectionMatrix * mv;
      }
    `,
    fragmentShader: /* glsl */ `
      uniform float uTime;
      uniform float uEnergy;
      varying vec3 vNormalV;
      varying vec3 vViewV;
      varying float vPolar;
      void main() {
        float fresnel = pow(1.0 - abs(dot(normalize(vNormalV), normalize(vViewV))), 2.2);
        float rings = 0.5 + 0.5 * sin(vPolar * 26.0 - uTime * 3.8);
        vec3 col = mix(vec3(0.14, 0.72, 0.92), vec3(0.96, 0.72, 0.38), vPolar * 0.45);
        float alpha = (0.04 + 0.16 * fresnel + 0.05 * rings) * (0.45 + 0.95 * uEnergy);
        gl_FragColor = vec4(col, clamp(alpha, 0.02, 0.34));
      }
    `
  });

  const lobeMesh = new THREE.Mesh(baseGeo, lobeMat);
  group.add(lobeMesh);

  const wireMat = new THREE.MeshBasicMaterial({
    color: 0x3df2ff,
    wireframe: true,
    transparent: true,
    opacity: 0.08,
    depthWrite: false
  });
  group.add(new THREE.Mesh(baseGeo, wireMat));

  return { group, uniforms };
}
