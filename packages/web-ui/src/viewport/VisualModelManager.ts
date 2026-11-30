import * as THREE from 'three';
import { DRACOLoader } from 'three/examples/jsm/loaders/DRACOLoader.js';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';

export interface VisualModelEntry {
  file: string;
  rotationDeg?: [number, number, number];
  offset?: [number, number, number];
  scaleMultiplier?: number;
  fitMode?: 'uniform' | 'box';
  fitAxis?: 'max' | 'length' | 'width' | 'height';
  resonatorMeshPattern?: string;
  license?: string;
  sourceUrl?: string;
}

interface VisualModelManifest {
  version: number;
  models: Record<string, VisualModelEntry>;
}

interface TrackedMaterial {
  mat: THREE.MeshStandardMaterial | THREE.MeshPhysicalMaterial;
  isResonator: boolean;
  origOpacity: number;
  origTransparent: boolean;
  origDepthWrite: boolean;
  origColor: THREE.Color;
  origEmissive: THREE.Color;
  origEmissiveIntensity: number;
}

const BODY_TYPE_FALLBACK_SLUG: Record<number, string> = {
  0: 'grand-spruce-piano',
  1: 'bronze-cathedral-bell',
  2: 'rosewood-arch-marimba',
  4: 'crystal-singing-bowl',
  6: 'volcanic-obsidian-flute',
  7: 'dreadnought-acoustic-guitar',
  8: 'arched-violin'
};

const CYAN_RESONANCE = new THREE.Color(0x1ec9df);
const HOLOGRAM_GLASS = new THREE.Color(0x284b5c);

export class VisualModelManager {
  private loader: GLTFLoader;
  private manifestPromise: Promise<VisualModelManifest> | null = null;
  private sceneCache = new Map<string, Promise<THREE.Group | null>>();

  private activeRoot: THREE.Group | null = null;
  private activeInner: THREE.Group | null = null;
  private activeEntry: VisualModelEntry | null = null;
  private baseSize = new THREE.Vector3(1, 1, 1);
  private baseCenter = new THREE.Vector3(0, 0, 0);
  private materials: TrackedMaterial[] = [];
  private requestToken = 0;
  private lastXRay = false;

  constructor() {
    this.loader = new GLTFLoader();
    const draco = new DRACOLoader();
    draco.setDecoderPath('./draco/');
    this.loader.setDRACOLoader(draco);
  }

  private loadManifest(): Promise<VisualModelManifest> {
    if (!this.manifestPromise) {
      this.manifestPromise = fetch('./models/manifest.json')
        .then(async (resp) => {
          if (!resp.ok) return { version: 1, models: {} };
          const data = (await resp.json()) as Partial<VisualModelManifest>;
          return {
            version: data.version ?? 1,
            models: data.models && typeof data.models === 'object' ? data.models : {}
          };
        })
        .catch(() => ({ version: 1, models: {} }));
    }
    return this.manifestPromise;
  }

  private resolveEntry(manifest: VisualModelManifest, slug: string | null, bodyType: number): { key: string; entry: VisualModelEntry } | null {
    if (slug === '__custom__') return null;
    if (slug && manifest.models[slug]) {
      return { key: slug, entry: manifest.models[slug] };
    }
    const fallback = BODY_TYPE_FALLBACK_SLUG[bodyType];
    if (fallback && manifest.models[fallback]) {
      return { key: fallback, entry: manifest.models[fallback] };
    }
    return null;
  }

  private getTemplate(file: string): Promise<THREE.Group | null> {
    let cached = this.sceneCache.get(file);
    if (!cached) {
      const url = file.startsWith('./') || file.startsWith('/') ? file : `./${file}`;
      cached = this.loader
        .loadAsync(url)
        .then((gltf) => gltf.scene)
        .catch(() => null);
      this.sceneCache.set(file, cached);
    }
    return cached;
  }

  hasActiveModel(): boolean {
    return this.activeRoot !== null;
  }

  clearActive(parent: THREE.Group): void {
    this.requestToken++;
    if (this.activeRoot) {
      parent.remove(this.activeRoot);
      this.disposeMaterials();
      this.activeRoot = null;
      this.activeInner = null;
      this.activeEntry = null;
    }
  }

  private disposeMaterials(): void {
    for (const item of this.materials) {
      item.mat.dispose();
    }
    this.materials = [];
  }

  async setActiveAsset(
    parent: THREE.Group,
    slug: string | null,
    bodyType: number,
    femBounds: THREE.Box3 | null,
    xrayEnabled: boolean
  ): Promise<boolean> {
    const token = ++this.requestToken;
    const manifest = await this.loadManifest();
    if (token !== this.requestToken) return false;

    const resolved = this.resolveEntry(manifest, slug, bodyType);
    if (!resolved) {
      this.detachCurrent(parent);
      return false;
    }

    const template = await this.getTemplate(resolved.entry.file);
    if (token !== this.requestToken) return false;

    this.detachCurrent(parent);
    if (!template) return false;

    const inner = template.clone(true);
    const rot = resolved.entry.rotationDeg;
    if (rot) {
      inner.rotation.set(
        THREE.MathUtils.degToRad(rot[0] ?? 0),
        THREE.MathUtils.degToRad(rot[1] ?? 0),
        THREE.MathUtils.degToRad(rot[2] ?? 0)
      );
    }
    inner.updateMatrixWorld(true);

    const box = new THREE.Box3().setFromObject(inner);
    const size = new THREE.Vector3();
    const center = new THREE.Vector3();
    box.getSize(size);
    box.getCenter(center);

    this.baseSize.set(Math.max(size.x, 1e-4), Math.max(size.y, 1e-4), Math.max(size.z, 1e-4));
    this.baseCenter.copy(center);

    // Collect cloned PBR materials & resonator tags for reactive glow + X-ray glass mode
    const resRegex = resolved.entry.resonatorMeshPattern
      ? new RegExp(resolved.entry.resonatorMeshPattern, 'i')
      : /resonator|soundboard|top|plate|belly|bell|body/i;

    inner.traverse((obj) => {
      if (!(obj instanceof THREE.Mesh)) return;
      const isRes = resRegex.test(obj.name);
      const cloneMat = (src: THREE.Material): THREE.Material => {
        if (src instanceof THREE.MeshStandardMaterial || src instanceof THREE.MeshPhysicalMaterial) {
          const cloned = src.clone();
          this.materials.push({
            mat: cloned,
            isResonator: isRes,
            origOpacity: cloned.opacity,
            origTransparent: cloned.transparent,
            origDepthWrite: cloned.depthWrite,
            origColor: cloned.color.clone(),
            origEmissive: cloned.emissive.clone(),
            origEmissiveIntensity: cloned.emissiveIntensity
          });
          return cloned;
        }
        return src;
      };
      if (Array.isArray(obj.material)) {
        obj.material = obj.material.map(cloneMat);
      } else if (obj.material) {
        obj.material = cloneMat(obj.material);
      }
    });

    const root = new THREE.Group();
    root.name = `VisualAsset_${resolved.key}`;
    root.add(inner);
    parent.add(root);

    this.activeRoot = root;
    this.activeInner = inner;
    this.activeEntry = resolved.entry;
    this.lastXRay = false;

    if (femBounds) {
      this.fitToFemBounds(femBounds);
    }
    this.applyXRay(xrayEnabled);
    return true;
  }

  private detachCurrent(parent: THREE.Group): void {
    if (this.activeRoot) {
      parent.remove(this.activeRoot);
      this.disposeMaterials();
      this.activeRoot = null;
      this.activeInner = null;
      this.activeEntry = null;
    }
  }

  fitToFemBounds(femBox: THREE.Box3 | null): void {
    if (!this.activeRoot || !this.activeInner || !femBox || femBox.isEmpty()) return;

    const femSize = new THREE.Vector3();
    const femCenter = new THREE.Vector3();
    femBox.getSize(femSize);
    femBox.getCenter(femCenter);

    // Match the primary span evenly along X/Z and Y while preserving natural model proportions
    const sx = femSize.x / this.baseSize.x;
    const sz = femSize.z / this.baseSize.z;
    const sy = femSize.y > 0.04 ? femSize.y / this.baseSize.y : 0.5 * (sx + sz);
    const mult = this.activeEntry?.scaleMultiplier ?? 1.0;

    if (this.activeEntry?.fitMode === 'uniform') {
      const axis = this.activeEntry.fitAxis ?? 'max';
      let u = Math.max(sx, sz);
      if (axis === 'length') u = sx;
      else if (axis === 'width') u = sz;
      else if (axis === 'height') u = sy;
      else u = Math.max(sx, sy, sz);
      const s = u * mult;
      this.activeRoot.scale.set(s, s, s);
    } else {
      this.activeRoot.scale.set(sx * mult, sy * mult, sz * mult);
    }
    this.activeInner.position.set(-this.baseCenter.x, -this.baseCenter.y, -this.baseCenter.z);

    const off = this.activeEntry?.offset;
    this.activeRoot.position.set(
      femCenter.x + (off ? off[0] : 0),
      femCenter.y + (off ? off[1] : 0),
      femCenter.z + (off ? off[2] : 0)
    );
  }

  applyXRay(enabled: boolean): void {
    this.lastXRay = enabled;
    for (const entry of this.materials) {
      const m = entry.mat;
      if (enabled) {
        m.transparent = true;
        m.opacity = 0.22;
        m.depthWrite = false;
        m.color.copy(entry.origColor).lerp(HOLOGRAM_GLASS, 0.55);
      } else {
        m.transparent = entry.origTransparent;
        m.opacity = entry.origOpacity;
        m.depthWrite = entry.origDepthWrite;
        m.color.copy(entry.origColor);
      }
      m.needsUpdate = true;
    }
  }

  applyAcousticEnergy(activeGlow: number, strikeFlash: number): void {
    if (!this.activeRoot || this.materials.length === 0) return;
    const pulse = Math.min(1.0, activeGlow * 0.75 + strikeFlash * 0.55);
    for (const entry of this.materials) {
      const weight = entry.isResonator ? pulse * 0.42 : pulse * 0.14;
      entry.mat.emissive.copy(entry.origEmissive).lerp(CYAN_RESONANCE, this.lastXRay ? 0.35 + weight : weight);
      entry.mat.emissiveIntensity = entry.origEmissiveIntensity + (this.lastXRay ? 0.28 + weight * 1.1 : weight * 1.4);
    }
  }
}
