import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';

export type PreviewTargetKind = 'preset' | 'shape' | 'material';

export interface PreviewTargetMeta {
  key: string;
  slug: string;
  name: string;
  kind?: PreviewTargetKind;
  bodyType?: number;
  materialId?: number;
}

export const TRIPO_MATERIAL_URLS: Record<number, string> = {
  0: './models/materials/mat_00_sitka_spruce.glb',
  1: './models/materials/mat_01_cast_bronze.glb',
  2: './models/materials/mat_02_rosewood.glb',
  3: './models/materials/mat_03_quartz_crystal.glb',
  4: './models/materials/mat_04_spring_steel.glb',
  5: './models/materials/mat_05_aluminum.glb',
  6: './models/materials/mat_06_gold_24k.glb',
  7: './models/materials/mat_07_obsidian.glb',
  8: './models/materials/mat_08_diamond.glb',
  9: './models/materials/mat_09_glacial_ice.glb',
  10: './models/materials/mat_10_titanium.glb',
  11: './models/materials/mat_11_grenadilla.glb',
  13: './models/materials/mat_13_red_cedar.glb',
  14: './models/materials/mat_14_flamed_maple.glb',
  15: './models/materials/mat_15_bamboo.glb',
  16: './models/materials/mat_16_brass.glb',
  17: './models/materials/mat_17_copper.glb',
  18: './models/materials/mat_18_porcelain.glb',
  19: './models/materials/mat_19_cfrp.glb',
  20: './models/materials/mat_20_cast_iron.glb',
  21: './models/materials/mat_21_acrylic.glb',
  22: './models/materials/mat_22_beryllium.glb',
  23: './models/materials/mat_23_tungsten.glb',
  24: './models/materials/mat_24_vitreloy.glb',
  25: './models/materials/mat_25_paulownia.glb',
  26: './models/materials/mat_26_lead_crystal.glb',
  27: './models/materials/mat_27_pure_lead.glb',
  28: './models/materials/mat_28_sanukite.glb',
  29: './models/materials/mat_29_meteorite.glb',
  30: './models/materials/mat_30_silicon.glb',
  31: './models/materials/mat_31_rawhide.glb',
  32: './models/materials/mat_32_mammoth_ivory.glb',
  33: './models/materials/mat_33_bismuth.glb',
  34: './models/materials/mat_34_auxetic.glb',
  35: './models/materials/mat_35_aerogel.glb',
  36: './models/materials/mat_36_elastomer.glb',
  37: './models/materials/mat_37_pyrolytic_graphite.glb',
  39: './models/materials/mat_39_uranium_glass.glb'
};

export function hasTripoMaterialModel(materialId: number): boolean {
  return Boolean(TRIPO_MATERIAL_URLS[materialId]);
}

interface MaterialPbr {
  color: number;
  metalness: number;
  roughness: number;
  emissive?: number;
  emissiveIntensity?: number;
  iridescence?: number;
  specimen?: 'wood' | 'metal' | 'crystal' | 'stone' | 'lattice' | 'membrane' | 'organic';
}

function resolveMaterialPbr(slug: string, name: string, materialId?: number): MaterialPbr {
  if (materialId !== undefined) {
    switch (materialId) {
      case 0: return { color: 0xd8a872, metalness: 0.04, roughness: 0.54, specimen: 'wood' }; // Sitka Spruce
      case 13: return { color: 0xc97e4f, metalness: 0.04, roughness: 0.58, specimen: 'wood' }; // Red Cedar
      case 14: return { color: 0xdca55f, metalness: 0.06, roughness: 0.44, specimen: 'wood' }; // Flamed Maple
      case 2: return { color: 0x824430, metalness: 0.05, roughness: 0.48, specimen: 'wood' }; // Rosewood
      case 11: return { color: 0x3b424f, metalness: 0.08, roughness: 0.36, specimen: 'wood' }; // Grenadilla
      case 15: return { color: 0xbac76a, metalness: 0.04, roughness: 0.50, specimen: 'wood' }; // Bamboo
      case 25: return { color: 0xe3cca6, metalness: 0.04, roughness: 0.52, specimen: 'wood' }; // Paulownia Kiri
      case 1: return { color: 0xd69b4e, metalness: 0.84, roughness: 0.28, specimen: 'metal' }; // Cast Bronze
      case 16: return { color: 0xe4be58, metalness: 0.86, roughness: 0.24, specimen: 'metal' }; // Brass
      case 17: return { color: 0xd87c52, metalness: 0.85, roughness: 0.26, specimen: 'metal' }; // Copper
      case 4: return { color: 0xa4b8cf, metalness: 0.88, roughness: 0.25, specimen: 'metal' }; // Steel
      case 20: return { color: 0x4b535e, metalness: 0.72, roughness: 0.58, specimen: 'metal' }; // Cast Iron
      case 5: return { color: 0xcbd8e6, metalness: 0.88, roughness: 0.22, specimen: 'metal' }; // Aluminum
      case 10: return { color: 0x8ea7c2, metalness: 0.84, roughness: 0.28, specimen: 'metal' }; // Titanium
      case 6: return { color: 0xf4c54c, metalness: 0.92, roughness: 0.18, specimen: 'metal' }; // 24K Gold
      case 22: return { color: 0x9ab0c4, metalness: 0.90, roughness: 0.20, specimen: 'metal' }; // Beryllium
      case 23: return { color: 0x464c56, metalness: 0.96, roughness: 0.19, specimen: 'metal' }; // Tungsten
      case 24: return { color: 0xb8c4d4, metalness: 0.98, roughness: 0.06, specimen: 'metal' }; // Vitreloy Metallic Glass
      case 27: return { color: 0x565e6a, metalness: 0.64, roughness: 0.68, specimen: 'metal' }; // Pure Lead
      case 29: return { color: 0x8994a4, metalness: 0.90, roughness: 0.24, iridescence: 0.25, specimen: 'metal' }; // Meteorite
      case 38: return { color: 0xa6b0be, metalness: 0.86, roughness: 0.22, iridescence: 0.35, specimen: 'metal' }; // Nitinol
      case 18: return { color: 0xe6edf4, metalness: 0.12, roughness: 0.18, specimen: 'stone' }; // Porcelain
      case 3: return { color: 0x7eeeff, metalness: 0.18, roughness: 0.10, emissive: 0x165e70, emissiveIntensity: 0.25, specimen: 'crystal' }; // Crystal
      case 26: return { color: 0xb6e8ff, metalness: 0.22, roughness: 0.08, emissive: 0x1e5c7a, emissiveIntensity: 0.22, iridescence: 0.35, specimen: 'crystal' }; // Lead Crystal
      case 7: return { color: 0x303a4c, metalness: 0.22, roughness: 0.14, specimen: 'stone' }; // Obsidian
      case 28: return { color: 0x262a30, metalness: 0.18, roughness: 0.44, specimen: 'stone' }; // Sanukite
      case 21: return { color: 0x8ce2ff, metalness: 0.14, roughness: 0.12, emissive: 0x104458, emissiveIntensity: 0.18, specimen: 'crystal' }; // Acrylic
      case 19: return { color: 0x353c48, metalness: 0.38, roughness: 0.34, specimen: 'lattice' }; // CFRP
      case 9: return { color: 0xa6f2ff, metalness: 0.12, roughness: 0.10, emissive: 0x1e6c82, emissiveIntensity: 0.22, specimen: 'crystal' }; // Glacial Ice
      case 8: return { color: 0xdaf7ff, metalness: 0.26, roughness: 0.06, emissive: 0x267488, emissiveIntensity: 0.28, iridescence: 0.65, specimen: 'crystal' }; // Diamond
      case 30: return { color: 0x424d64, metalness: 0.80, roughness: 0.08, iridescence: 0.88, specimen: 'crystal' }; // Silicon Wafer
      case 31: return { color: 0xdcc59e, metalness: 0.04, roughness: 0.62, specimen: 'membrane' }; // Rawhide
      case 32: return { color: 0xe6dac0, metalness: 0.06, roughness: 0.28, specimen: 'organic' }; // Mammoth Ivory
      case 33: return { color: 0x9b86c6, metalness: 0.88, roughness: 0.16, iridescence: 0.82, specimen: 'crystal' }; // Bismuth
      case 34: return { color: 0x38d8e6, metalness: 0.42, roughness: 0.28, emissive: 0x0e444e, emissiveIntensity: 0.25, specimen: 'lattice' }; // Auxetic
      case 35: return { color: 0x9ad8f5, metalness: 0.06, roughness: 0.22, emissive: 0x1e5c82, emissiveIntensity: 0.32, specimen: 'lattice' }; // Silica Aerogel
      case 36: return { color: 0x22262e, metalness: 0.04, roughness: 0.74, specimen: 'membrane' }; // Elastomer
      case 37: return { color: 0x3c434d, metalness: 0.68, roughness: 0.24, specimen: 'lattice' }; // Pyrolytic Graphite
      case 39: return { color: 0xa3ef48, metalness: 0.20, roughness: 0.08, emissive: 0x48a812, emissiveIntensity: 0.46, specimen: 'crystal' }; // Uranium Glass
      case 12: return { color: 0xb67ef5, metalness: 0.45, roughness: 0.26, specimen: 'crystal' }; // Custom Exotic
    }
  }
  const s = `${slug} ${name}`.toLowerCase();
  if (s.includes('gold')) return { color: 0xf4c54c, metalness: 0.92, roughness: 0.18 };
  if (s.includes('silver')) return { color: 0xd9e4f0, metalness: 0.92, roughness: 0.16 };
  if (s.includes('bronze') || s.includes('gong') || s.includes('tibetan')) return { color: 0xd69b4e, metalness: 0.84, roughness: 0.28 };
  if (s.includes('titanium') || s.includes('chime')) return { color: 0x8ea7c2, metalness: 0.84, roughness: 0.26 };
  if (s.includes('iron') || s.includes('skillet')) return { color: 0x454d58, metalness: 0.72, roughness: 0.58 };
  if (s.includes('crystal') || s.includes('glass') || s.includes('sapphire')) {
    return { color: 0x7eeeff, metalness: 0.18, roughness: 0.10, emissive: 0x165e70, emissiveIntensity: 0.26 };
  }
  if (s.includes('ice')) return { color: 0xa6f2ff, metalness: 0.12, roughness: 0.10, emissive: 0x1e6c82, emissiveIntensity: 0.22 };
  if (s.includes('diamond')) return { color: 0xdaf7ff, metalness: 0.26, roughness: 0.06, emissive: 0x267488, emissiveIntensity: 0.28 };
  if (s.includes('obsidian')) return { color: 0x303a4c, metalness: 0.22, roughness: 0.14 };
  if (s.includes('grenadilla')) return { color: 0x3b424f, metalness: 0.08, roughness: 0.36 };
  if (s.includes('rosewood')) return { color: 0x824430, metalness: 0.05, roughness: 0.48 };
  return { color: 0xd8a872, metalness: 0.05, roughness: 0.50 };
}

type ArchetypeKind =
  | 'piano'
  | 'harp'
  | 'guitar'
  | 'violin'
  | 'bell'
  | 'bowl'
  | 'wine-glass'
  | 'gong'
  | 'skillet'
  | 'drum'
  | 'marimba'
  | 'flute'
  | 'box'
  | 'plate';

function resolveArchetype(slug: string, name: string, bodyType?: number): ArchetypeKind {
  const s = `${slug} ${name}`.toLowerCase();
  if (s.includes('wine-glass') || s.includes('glass')) return 'wine-glass';
  if (s.includes('skillet') || s.includes('pan')) return 'skillet';
  if (s.includes('gong') || s.includes('tam-tam')) return 'gong';
  if (s.includes('tongue-drum') || s.includes('drum')) return 'drum';
  if (s.includes('bowl')) return 'bowl';
  if (s.includes('bell') || s.includes('chime')) return 'bell';
  if (s.includes('violin') || s.includes('cello')) return 'violin';
  if (s.includes('guitar')) return 'guitar';
  if (s.includes('harp')) return 'harp';
  if (s.includes('piano') || s.includes('soundboard') || s.includes('clav')) return 'piano';
  if (s.includes('flute') || s.includes('clarinet') || s.includes('oboe') || s.includes('tubular')) return 'flute';
  if (s.includes('marimba') || s.includes('glockenspiel')) return 'marimba';
  if (bodyType === 0) return 'piano';
  if (bodyType === 1) return 'bell';
  if (bodyType === 2) return 'marimba';
  if (bodyType === 4) return 'box';
  if (bodyType === 6) return 'flute';
  if (bodyType === 7) return 'guitar';
  if (bodyType === 8) return 'violin';
  if (bodyType === 10) return 'bowl';
  return 'plate';
}

function normalizeGroup(group: THREE.Group, targetExtent = 1.42): THREE.Group {
  group.updateMatrixWorld(true);
  const box = new THREE.Box3().setFromObject(group);
  const size = new THREE.Vector3();
  const center = new THREE.Vector3();
  box.getSize(size);
  box.getCenter(center);
  const maxDim = Math.max(size.x, size.y, size.z, 1e-4);
  const scale = targetExtent / maxDim;
  const wrapper = new THREE.Group();
  group.scale.setScalar(scale);
  group.position.set(-center.x * scale, -center.y * scale, -center.z * scale);
  wrapper.add(group);
  return wrapper;
}

function buildHourglassShape(halfL: number, lowerW: number, waistW: number, upperW: number): THREE.Shape {
  const shape = new THREE.Shape();
  shape.moveTo(-halfL, 0);
  shape.bezierCurveTo(-halfL, lowerW, -halfL * 0.48, lowerW, -halfL * 0.16, waistW);
  shape.bezierCurveTo(0, waistW * 0.88, halfL * 0.12, upperW, halfL * 0.56, upperW * 0.94);
  shape.bezierCurveTo(halfL * 0.88, upperW * 0.86, halfL, upperW * 0.45, halfL, 0);
  shape.bezierCurveTo(halfL, -upperW * 0.45, halfL * 0.88, -upperW * 0.86, halfL * 0.56, -upperW * 0.94);
  shape.bezierCurveTo(halfL * 0.12, -upperW, 0, -waistW * 0.88, -halfL * 0.16, -waistW);
  shape.bezierCurveTo(-halfL * 0.48, -lowerW, -halfL, -lowerW, -halfL, 0);
  return shape;
}

function buildArchetypeTemplate(kind: ArchetypeKind, mat: THREE.Material): THREE.Group {
  const g = new THREE.Group();
  const darkTrim = new THREE.MeshStandardMaterial({ color: 0x1a1e26, roughness: 0.55, metalness: 0.25 });
  const mapleTrim = new THREE.MeshStandardMaterial({ color: 0xd9b27a, roughness: 0.48, metalness: 0.08 });

  if (kind === 'bell') {
    const pts = [
      new THREE.Vector2(0.01, 0.56),
      new THREE.Vector2(0.18, 0.54),
      new THREE.Vector2(0.24, 0.42),
      new THREE.Vector2(0.30, 0.08),
      new THREE.Vector2(0.38, -0.22),
      new THREE.Vector2(0.52, -0.44),
      new THREE.Vector2(0.46, -0.46),
      new THREE.Vector2(0.32, -0.20),
      new THREE.Vector2(0.20, 0.36),
      new THREE.Vector2(0.01, 0.46)
    ];
    const m = new THREE.Mesh(new THREE.LatheGeometry(pts, 28), mat);
    const loop = new THREE.Mesh(new THREE.TorusGeometry(0.10, 0.025, 10, 20), mat);
    loop.position.y = 0.62;
    g.add(m, loop);
  } else if (kind === 'bowl') {
    const pts = [
      new THREE.Vector2(0.01, -0.28),
      new THREE.Vector2(0.26, -0.28),
      new THREE.Vector2(0.44, -0.14),
      new THREE.Vector2(0.54, 0.12),
      new THREE.Vector2(0.56, 0.26),
      new THREE.Vector2(0.51, 0.26),
      new THREE.Vector2(0.47, 0.08),
      new THREE.Vector2(0.38, -0.12),
      new THREE.Vector2(0.22, -0.22),
      new THREE.Vector2(0.01, -0.22)
    ];
    g.add(new THREE.Mesh(new THREE.LatheGeometry(pts, 30), mat));
  } else if (kind === 'wine-glass') {
    const pts = [
      new THREE.Vector2(0.00, -0.58),
      new THREE.Vector2(0.26, -0.58),
      new THREE.Vector2(0.24, -0.54),
      new THREE.Vector2(0.03, -0.52),
      new THREE.Vector2(0.03, -0.06),
      new THREE.Vector2(0.26, 0.06),
      new THREE.Vector2(0.33, 0.30),
      new THREE.Vector2(0.29, 0.56),
      new THREE.Vector2(0.26, 0.56),
      new THREE.Vector2(0.29, 0.30),
      new THREE.Vector2(0.22, 0.08),
      new THREE.Vector2(0.00, -0.01)
    ];
    g.add(new THREE.Mesh(new THREE.LatheGeometry(pts, 28), mat));
  } else if (kind === 'skillet') {
    const panPts = [
      new THREE.Vector2(0.0, -0.06),
      new THREE.Vector2(0.42, -0.06),
      new THREE.Vector2(0.48, 0.10),
      new THREE.Vector2(0.44, 0.10),
      new THREE.Vector2(0.39, -0.02),
      new THREE.Vector2(0.0, -0.02)
    ];
    const pan = new THREE.Mesh(new THREE.LatheGeometry(panPts, 28), mat);
    const handle = new THREE.Mesh(new THREE.BoxGeometry(0.52, 0.04, 0.08), mat);
    handle.position.set(0.68, 0.08, 0);
    handle.rotation.z = 0.12;
    g.add(pan, handle);
  } else if (kind === 'gong') {
    const disc = new THREE.Mesh(new THREE.CylinderGeometry(0.52, 0.52, 0.05, 32), mat);
    disc.rotation.x = Math.PI / 2;
    const boss = new THREE.Mesh(new THREE.SphereGeometry(0.14, 18, 12), mat);
    boss.scale.z = 0.45;
    boss.position.z = 0.025;
    const standTop = new THREE.Mesh(new THREE.BoxGeometry(1.22, 0.05, 0.05), darkTrim);
    standTop.position.y = 0.62;
    const standL = new THREE.Mesh(new THREE.BoxGeometry(0.05, 1.24, 0.05), darkTrim);
    standL.position.set(-0.58, 0, 0);
    const standR = new THREE.Mesh(new THREE.BoxGeometry(0.05, 1.24, 0.05), darkTrim);
    standR.position.set(0.58, 0, 0);
    g.add(disc, boss, standTop, standL, standR);
  } else if (kind === 'drum') {
    const shell = new THREE.Mesh(new THREE.SphereGeometry(0.48, 28, 18), mat);
    shell.scale.y = 0.42;
    const rim = new THREE.Mesh(new THREE.TorusGeometry(0.32, 0.015, 8, 24), darkTrim);
    rim.rotation.x = Math.PI / 2;
    rim.position.y = 0.13;
    g.add(shell, rim);
  } else if (kind === 'guitar') {
    const shape = buildHourglassShape(0.46, 0.34, 0.19, 0.27);
    const geo = new THREE.ExtrudeGeometry(shape, { depth: 0.14, bevelEnabled: true, bevelSize: 0.014, bevelThickness: 0.014, bevelSegments: 2 });
    geo.rotateX(Math.PI / 2);
    const body = new THREE.Mesh(geo, mat);
    const neck = new THREE.Mesh(new THREE.BoxGeometry(0.60, 0.035, 0.085), darkTrim);
    neck.position.set(0.68, 0.01, 0);
    const hole = new THREE.Mesh(new THREE.RingGeometry(0.065, 0.082, 24), mapleTrim);
    hole.rotation.x = -Math.PI / 2;
    hole.position.set(0.14, 0.016, 0);
    const bridge = new THREE.Mesh(new THREE.BoxGeometry(0.04, 0.025, 0.16), darkTrim);
    bridge.position.set(-0.18, 0.02, 0);
    g.add(body, neck, hole, bridge);
    g.rotation.z = 0.18;
  } else if (kind === 'violin') {
    const shape = buildHourglassShape(0.44, 0.31, 0.14, 0.25);
    const geo = new THREE.ExtrudeGeometry(shape, { depth: 0.11, bevelEnabled: true, bevelSize: 0.02, bevelThickness: 0.02, bevelSegments: 3 });
    geo.rotateX(Math.PI / 2);
    const body = new THREE.Mesh(geo, mat);
    const neck = new THREE.Mesh(new THREE.BoxGeometry(0.46, 0.032, 0.065), darkTrim);
    neck.position.set(0.58, 0.02, 0);
    const bridge = new THREE.Mesh(new THREE.BoxGeometry(0.018, 0.055, 0.12), mapleTrim);
    bridge.position.set(-0.04, 0.035, 0);
    g.add(body, neck, bridge);
    g.rotation.z = 0.18;
  } else if (kind === 'harp') {
    const s = new THREE.Shape();
    s.moveTo(-0.45, -0.35);
    s.lineTo(0.45, -0.35);
    s.quadraticCurveTo(0.28, 0.25, -0.45, 0.42);
    s.closePath();
    const geo = new THREE.ExtrudeGeometry(s, { depth: 0.08, bevelEnabled: true, bevelSize: 0.012, bevelThickness: 0.012, bevelSegments: 2 });
    const frame = new THREE.Mesh(geo, mat);
    g.add(frame);
  } else if (kind === 'piano') {
    const s = new THREE.Shape();
    s.moveTo(-0.48, -0.34);
    s.lineTo(0.48, -0.34);
    s.bezierCurveTo(0.48, 0.05, 0.15, 0.02, -0.05, 0.26);
    s.bezierCurveTo(-0.22, 0.44, -0.48, 0.36, -0.48, -0.34);
    const geo = new THREE.ExtrudeGeometry(s, { depth: 0.07, bevelEnabled: true, bevelSize: 0.012, bevelThickness: 0.012, bevelSegments: 2 });
    geo.rotateX(Math.PI / 2);
    g.add(new THREE.Mesh(geo, mat));
  } else if (kind === 'flute') {
    const tube = new THREE.Mesh(new THREE.CylinderGeometry(0.048, 0.056, 1.18, 22), mat);
    tube.rotation.z = Math.PI / 2;
    g.add(tube);
    for (const kx of [-0.24, -0.06, 0.12, 0.30]) {
      const key = new THREE.Mesh(new THREE.CylinderGeometry(0.032, 0.032, 0.022, 14), darkTrim);
      key.position.set(kx, 0.052, 0);
      g.add(key);
    }
    g.rotation.z = 0.22;
  } else if (kind === 'marimba') {
    const bar = new THREE.Mesh(new THREE.BoxGeometry(1.06, 0.08, 0.26), mat);
    const nodeA = new THREE.Mesh(new THREE.CylinderGeometry(0.018, 0.018, 0.30, 10), darkTrim);
    nodeA.rotation.x = Math.PI / 2;
    nodeA.position.set(-0.28, -0.055, 0);
    const nodeB = nodeA.clone();
    nodeB.position.x = 0.28;
    g.add(bar, nodeA, nodeB);
  } else if (kind === 'box') {
    g.add(new THREE.Mesh(new THREE.BoxGeometry(0.78, 0.44, 0.56), mat));
  } else {
    g.add(new THREE.Mesh(new THREE.BoxGeometry(0.84, 0.055, 0.62), mat));
  }

  return normalizeGroup(g);
}

function buildProceduralMaterialSpecimen(pbr: MaterialPbr, mat: THREE.Material): THREE.Group {
  const g = new THREE.Group();
  const specimen = pbr.specimen ?? 'stone';
  if (specimen === 'crystal') {
    const core = new THREE.Mesh(new THREE.OctahedronGeometry(0.56, 1), mat);
    core.scale.set(0.85, 1.18, 0.85);
    g.add(core);
  } else if (specimen === 'metal') {
    const torus = new THREE.Mesh(new THREE.TorusKnotGeometry(0.34, 0.14, 72, 18, 2, 3), mat);
    g.add(torus);
  } else if (specimen === 'lattice') {
    const outer = new THREE.Mesh(new THREE.IcosahedronGeometry(0.54, 1), mat);
    const wire = new THREE.Mesh(
      new THREE.IcosahedronGeometry(0.57, 1),
      new THREE.MeshBasicMaterial({ color: 0x38e8f8, wireframe: true, transparent: true, opacity: 0.32 })
    );
    g.add(outer, wire);
  } else if (specimen === 'membrane') {
    const rimMat = new THREE.MeshStandardMaterial({ color: 0x454d58, metalness: 0.72, roughness: 0.36 });
    const head = new THREE.Mesh(new THREE.CylinderGeometry(0.54, 0.54, 0.08, 32), mat);
    const rim = new THREE.Mesh(new THREE.TorusGeometry(0.54, 0.04, 12, 36), rimMat);
    rim.rotation.x = Math.PI / 2;
    g.add(head, rim);
    g.rotation.x = 0.35;
  } else if (specimen === 'wood') {
    const s = new THREE.Shape();
    s.moveTo(-0.48, -0.28);
    s.lineTo(0.48, -0.28);
    s.lineTo(0.48, 0.28);
    s.lineTo(-0.48, 0.28);
    s.closePath();
    const geo = new THREE.ExtrudeGeometry(s, {
      depth: 0.24,
      bevelEnabled: true,
      bevelSize: 0.05,
      bevelThickness: 0.05,
      bevelSegments: 3
    });
    geo.center();
    g.add(new THREE.Mesh(geo, mat));
  } else {
    g.add(new THREE.Mesh(new THREE.DodecahedronGeometry(0.56, 1), mat));
  }
  return normalizeGroup(g, 1.28);
}

/**
 * Shared single-WebGLRenderer 3D studio preview renderer.
 * Supports Preset cards, Neutral Shape cards, and Tripo/Procedural Material specimens
 * on ONE offscreen WebGL context with a single hover/active rAF turntable loop.
 */
export class PresetPreviewRenderer {
  private readonly W = 160;
  private readonly H = 112;
  private renderer: THREE.WebGLRenderer | null = null;
  private envTarget: THREE.WebGLRenderTarget | null = null;
  private scene = new THREE.Scene();
  private camera = new THREE.PerspectiveCamera(32, 160 / 112, 0.1, 20);
  private snapshotCache = new Map<string, HTMLCanvasElement>();
  private tripoTemplates = new Map<number, THREE.Group>();
  private tripoLoading = new Set<number>();
  private tripoWaiters = new Map<number, Array<{ canvas: HTMLCanvasElement; meta: PreviewTargetMeta }>>();
  private gltfLoader = new GLTFLoader();

  private hovered: { canvas: HTMLCanvasElement; meta: PreviewTargetMeta; yaw: number } | null = null;
  private active: { canvas: HTMLCanvasElement; meta: PreviewTargetMeta; yaw: number } | null = null;
  private rafId: number | null = null;
  private lastTs = 0;
  private isRunning = false;
  private disposed = false;

  constructor() {
    this.camera.position.set(0, 0.72, 2.28);
    this.camera.lookAt(0, 0, 0);

    const amb = new THREE.AmbientLight(0xdce8f7, 0.72);
    const key = new THREE.DirectionalLight(0xfff1dc, 2.0);
    key.position.set(2.2, 3.1, 2.4);
    const rim = new THREE.DirectionalLight(0x38e8f8, 1.05);
    rim.position.set(-2.4, 1.3, -1.9);
    const fill = new THREE.DirectionalLight(0x86a8ff, 0.55);
    fill.position.set(0, -1.8, 1.5);
    this.scene.add(amb, key, rim, fill);
  }

  private ensureRenderer(): THREE.WebGLRenderer | null {
    if (this.disposed) return null;
    if (this.renderer) return this.renderer;
    try {
      const offscreen = document.createElement('canvas');
      offscreen.width = this.W;
      offscreen.height = this.H;
      this.renderer = new THREE.WebGLRenderer({
        canvas: offscreen,
        antialias: true,
        alpha: true,
        preserveDrawingBuffer: true
      });
      this.renderer.setSize(this.W, this.H, false);
      this.renderer.setPixelRatio(1);
      this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
      this.renderer.toneMappingExposure = 1.18;

      const pmrem = new THREE.PMREMGenerator(this.renderer);
      const roomEnv = new RoomEnvironment();
      this.envTarget = pmrem.fromScene(roomEnv, 0.04);
      this.scene.environment = this.envTarget.texture;
      roomEnv.dispose();
      pmrem.dispose();
      return this.renderer;
    } catch {
      return null;
    }
  }

  private requestTripoModel(materialId: number, targetCanvas: HTMLCanvasElement, meta: PreviewTargetMeta): void {
    const url = TRIPO_MATERIAL_URLS[materialId];
    if (!url || this.disposed || this.tripoTemplates.has(materialId)) return;

    const list = this.tripoWaiters.get(materialId) ?? [];
    list.push({ canvas: targetCanvas, meta });
    this.tripoWaiters.set(materialId, list);

    if (this.tripoLoading.has(materialId)) return;
    this.tripoLoading.add(materialId);

    this.gltfLoader.load(
      url,
      (gltf) => {
        this.tripoLoading.delete(materialId);
        if (this.disposed) return;
        const normalized = normalizeGroup(gltf.scene, 1.34);
        this.tripoTemplates.set(materialId, normalized);
        this.snapshotCache.delete(`material:${materialId}`);

        const waiters = this.tripoWaiters.get(materialId) ?? [];
        this.tripoWaiters.delete(materialId);
        for (const w of waiters) {
          if (w.canvas.isConnected) {
            this.renderSnapshot(w.meta, w.canvas);
          }
        }
      },
      undefined,
      () => {
        this.tripoLoading.delete(materialId);
        this.tripoWaiters.delete(materialId);
      }
    );
  }

  private renderToOffscreen(meta: PreviewTargetMeta, yaw: number): HTMLCanvasElement | null {
    const renderer = this.ensureRenderer();
    if (!renderer) return null;

    const kind = meta.kind ?? 'preset';
    let model: THREE.Group;
    let isCachedTripo = false;
    let tempMat: THREE.Material | null = null;

    if (kind === 'material' && meta.materialId !== undefined && this.tripoTemplates.has(meta.materialId)) {
      model = this.tripoTemplates.get(meta.materialId)!;
      isCachedTripo = true;
    } else if (kind === 'material') {
      const pbr = resolveMaterialPbr(meta.slug, meta.name, meta.materialId);
      tempMat = new THREE.MeshPhysicalMaterial({
        color: pbr.color,
        metalness: pbr.metalness,
        roughness: pbr.roughness,
        emissive: pbr.emissive ?? 0x000000,
        emissiveIntensity: pbr.emissiveIntensity ?? 0,
        iridescence: pbr.iridescence ?? 0,
        clearcoat: pbr.metalness < 0.3 && pbr.roughness < 0.3 ? 0.8 : 0.15
      });
      model = buildProceduralMaterialSpecimen(pbr, tempMat);
    } else if (kind === 'shape') {
      tempMat = new THREE.MeshStandardMaterial({
        color: 0xaab9cc,
        metalness: 0.42,
        roughness: 0.32
      });
      const archetype = resolveArchetype('', '', meta.bodyType);
      model = buildArchetypeTemplate(archetype, tempMat);
    } else {
      const pbr = resolveMaterialPbr(meta.slug, meta.name, meta.materialId);
      tempMat = new THREE.MeshPhysicalMaterial({
        color: pbr.color,
        metalness: pbr.metalness,
        roughness: pbr.roughness,
        emissive: pbr.emissive ?? 0x000000,
        emissiveIntensity: pbr.emissiveIntensity ?? 0,
        iridescence: pbr.iridescence ?? 0
      });
      const archetype = resolveArchetype(meta.slug, meta.name, meta.bodyType);
      model = buildArchetypeTemplate(archetype, tempMat);
    }

    model.rotation.y = yaw;

    const baseDisc = new THREE.Mesh(
      new THREE.RingGeometry(0.48, 0.62, 32),
      new THREE.MeshBasicMaterial({ color: 0x38e8f8, transparent: true, opacity: 0.13, side: THREE.DoubleSide })
    );
    baseDisc.rotation.x = -Math.PI / 2;
    baseDisc.position.y = -0.58;

    this.scene.add(model, baseDisc);
    renderer.render(this.scene, this.camera);
    this.scene.remove(model, baseDisc);

    if (!isCachedTripo) {
      model.traverse((obj) => {
        const m = obj as THREE.Mesh;
        if (m.geometry) m.geometry.dispose();
        if (m.material && !Array.isArray(m.material)) m.material.dispose();
      });
    }
    baseDisc.geometry.dispose();
    (baseDisc.material as THREE.Material).dispose();
    if (tempMat) tempMat.dispose();

    return renderer.domElement;
  }

  renderSnapshot(meta: PreviewTargetMeta, targetCanvas: HTMLCanvasElement): void {
    const ctx = targetCanvas.getContext('2d');
    if (!ctx) return;

    const kind = meta.kind ?? 'preset';
    if (kind === 'material' && meta.materialId !== undefined && hasTripoMaterialModel(meta.materialId) && !this.tripoTemplates.has(meta.materialId)) {
      this.requestTripoModel(meta.materialId, targetCanvas, meta);
    }

    const cacheKey =
      kind === 'material'
        ? `material:${meta.materialId ?? ''}`
        : kind === 'shape'
          ? `shape:${meta.bodyType ?? ''}`
          : `${meta.slug}:${meta.bodyType ?? ''}:${meta.materialId ?? ''}`;

    const cached = this.snapshotCache.get(cacheKey);
    if (cached) {
      ctx.clearRect(0, 0, targetCanvas.width, targetCanvas.height);
      ctx.drawImage(cached, 0, 0, targetCanvas.width, targetCanvas.height);
      return;
    }

    const src = this.renderToOffscreen(meta, 0.56);
    if (src) {
      ctx.clearRect(0, 0, targetCanvas.width, targetCanvas.height);
      ctx.drawImage(src, 0, 0, targetCanvas.width, targetCanvas.height);
      const copy = document.createElement('canvas');
      copy.width = this.W;
      copy.height = this.H;
      copy.getContext('2d')?.drawImage(src, 0, 0);
      this.snapshotCache.set(cacheKey, copy);
    } else {
      ctx.clearRect(0, 0, targetCanvas.width, targetCanvas.height);
      ctx.fillStyle = '#18202c';
      ctx.beginPath();
      ctx.arc(targetCanvas.width * 0.5, targetCanvas.height * 0.5, Math.min(targetCanvas.width, targetCanvas.height) * 0.34, 0, Math.PI * 2);
      ctx.fill();
    }
  }

  setActiveTarget(canvas: HTMLCanvasElement | null, meta: PreviewTargetMeta | null): void {
    if (!canvas || !meta) {
      this.active = null;
      return;
    }
    this.active = { canvas, meta, yaw: 0.56 };
    this.renderSnapshot(meta, canvas);
  }

  setHoveredTarget(canvas: HTMLCanvasElement | null, meta: PreviewTargetMeta | null): void {
    if (!canvas || !meta) {
      if (this.hovered) {
        this.renderSnapshot(this.hovered.meta, this.hovered.canvas);
      }
      this.hovered = null;
      return;
    }
    this.hovered = { canvas, meta, yaw: 0.56 };
  }

  start(): void {
    if (this.isRunning || this.disposed) return;
    if (typeof window !== 'undefined' && window.matchMedia?.('(prefers-reduced-motion: reduce)').matches) {
      return;
    }
    this.isRunning = true;
    this.lastTs = performance.now();
    const tick = (now: number) => {
      if (!this.isRunning || this.disposed) return;
      const dt = Math.min(0.05, Math.max(0.001, (now - this.lastTs) / 1000));
      this.lastTs = now;

      const targets = [this.active, this.hovered].filter(
        (t): t is NonNullable<typeof t> => Boolean(t && t.canvas.isConnected)
      );
      const seen = new Set<HTMLCanvasElement>();
      for (const item of targets) {
        if (seen.has(item.canvas)) continue;
        seen.add(item.canvas);
        const speed = item.meta.kind === 'material' ? 0.45 : 1.05;
        item.yaw += dt * speed;
        const src = this.renderToOffscreen(item.meta, item.yaw);
        if (src) {
          const ctx = item.canvas.getContext('2d');
          if (ctx) {
            ctx.clearRect(0, 0, item.canvas.width, item.canvas.height);
            ctx.drawImage(src, 0, 0, item.canvas.width, item.canvas.height);
          }
        }
      }
      this.rafId = window.requestAnimationFrame(tick);
    };
    this.rafId = window.requestAnimationFrame(tick);
  }

  stop(): void {
    this.isRunning = false;
    if (this.rafId !== null) {
      window.cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
    this.hovered = null;
    this.active = null;
  }

  dispose(): void {
    this.stop();
    this.disposed = true;
    this.snapshotCache.clear();
    this.tripoWaiters.clear();
    this.tripoLoading.clear();
    this.tripoTemplates.forEach((grp) => {
      grp.traverse((obj) => {
        const m = obj as THREE.Mesh;
        if (m.geometry) m.geometry.dispose();
        const mats = Array.isArray(m.material) ? m.material : m.material ? [m.material] : [];
        for (const mt of mats) {
          for (const v of Object.values(mt as unknown as Record<string, unknown>)) {
            if (v && typeof v === 'object' && 'isTexture' in v) {
              (v as THREE.Texture).dispose();
            }
          }
          mt.dispose();
        }
      });
    });
    this.tripoTemplates.clear();
    if (this.envTarget) {
      this.scene.environment = null;
      this.envTarget.dispose();
      this.envTarget = null;
    }
    if (this.renderer) {
      this.renderer.dispose();
      this.renderer = null;
    }
  }
}
