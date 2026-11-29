import * as THREE from 'three';
import { SolvedMeshBundle, VisualTelemetryFrame } from '../protocol/BridgeProtocol';

const BODY_VERTEX_SHADER = /* glsl */ `
  uniform float uTime;
  uniform float uDispScale;
  uniform float uModeWeights[8];
  attribute float aMode0;
  attribute float aMode1;
  attribute float aMode2;
  attribute float aMode3;
  attribute float aMode4;
  attribute float aMode5;
  attribute float aMode6;
  attribute float aMode7;
  attribute float aInspect;
  uniform float uInspectOn;
  uniform float uInspectPhase;

  varying vec3 vWorldPos;
  varying vec3 vNormal;
  varying vec2 vUv;
  varying float vModalEnergy;
  varying float vInspect;

  void main() {
    vUv = uv;
    float modalDisp =
      aMode0 * uModeWeights[0] +
      aMode1 * uModeWeights[1] +
      aMode2 * uModeWeights[2] +
      aMode3 * uModeWeights[3] +
      aMode4 * uModeWeights[4] +
      aMode5 * uModeWeights[5] +
      aMode6 * uModeWeights[6] +
      aMode7 * uModeWeights[7];

    // Inspect lock: steady sinusoidal vibration of one eigenshape (normalized to unit amplitude)
    float inspectDisp = aInspect * uInspectPhase;
    modalDisp = mix(modalDisp, inspectDisp, uInspectOn);
    vInspect = aInspect;
    vModalEnergy = modalDisp;
    float dispK = mix(uDispScale, uDispScale * 1.6, uInspectOn);
    vec3 displaced = position + normal * (modalDisp * dispK);
    vec4 worldPos = modelMatrix * vec4(displaced, 1.0);
    vWorldPos = worldPos.xyz;
    vNormal = normalize(normalMatrix * normal);
    gl_Position = projectionMatrix * viewMatrix * worldPos;
  }
`;

const BODY_FRAGMENT_SHADER = /* glsl */ `
  uniform vec3 uBaseColor;
  uniform float uMetallic;
  uniform float uRoughness;
  uniform int uMaterialClass;
  uniform float uTime;
  uniform vec2 uStrikeUv;
  uniform float uStrikeFlash;
  uniform float uActiveGlow;
  uniform float uInspectOn;

  varying vec3 vWorldPos;
  varying vec3 vNormal;
  varying vec2 vUv;
  varying float vModalEnergy;
  varying float vInspect;

  float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
  }

  float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; i++) {
      v += a * vnoise(p);
      p = p * 2.03 + vec2(17.1, 31.7);
      a *= 0.5;
    }
    return v;
  }

  vec3 sampleStudioEnv(vec3 R, float rough) {
    float up = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 sky = mix(vec3(0.03, 0.05, 0.09), vec3(0.16, 0.25, 0.36), smoothstep(0.35, 0.95, up));
    // Overhead softbox strip
    float softbox = smoothstep(0.65, 0.92, R.y) * smoothstep(0.55, 0.10, abs(R.x)) * (1.0 - rough * 0.65);
    // Side acoustic studio cyan fill panel
    float cyanPanel = smoothstep(0.55, 0.90, -R.x) * smoothstep(0.45, -0.1, abs(R.y - 0.18)) * (1.0 - rough * 0.55);
    // Warm right key card
    float warmCard = smoothstep(0.58, 0.92, R.x) * smoothstep(0.55, 0.0, abs(R.y - 0.32)) * (1.0 - rough * 0.5);
    return sky + vec3(1.15, 1.12, 1.06) * softbox * 1.1 + vec3(0.16, 0.72, 0.88) * cyanPanel * 0.75 + vec3(0.95, 0.76, 0.54) * warmCard * 0.65;
  }

  vec3 acesToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
  }

  void main() {
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(cameraPosition - vWorldPos);

    vec3 surfaceColor = uBaseColor;
    float rough = clamp(uRoughness, 0.05, 0.95);
    float metallic = clamp(uMetallic, 0.0, 1.0);
    float clearcoat = 0.0;

    // Micro-normal tangent perturbation for realistic physical surface detail
    vec3 upRef = abs(N.y) < 0.95 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 T = normalize(cross(upRef, N));
    vec3 B = cross(N, T);
    // Use world-space coordinates scaled naturally to meter dimensions so waist contour never distorts UV grain
    vec2 pWorld = vWorldPos.xz * 2.4;

    if (uMaterialClass == 0) {
      // Quarter-sawn tonewood: fine longitudinal grain fibers along X + bookmatched subtle growth rings + satin nitrocellulose clearcoat
      float warp = fbm(vec2(pWorld.x * 1.4, abs(pWorld.y) * 5.0));
      float rings = 0.5 + 0.5 * sin(abs(pWorld.y) * 95.0 + warp * 2.6);
      float earlyLate = smoothstep(0.25, 0.88, pow(rings, 2.2));
      float medullary = 0.95 + 0.05 * sin(pWorld.x * 140.0 + warp * 3.0);
      float pores = vnoise(vec2(pWorld.x * 18.0, pWorld.y * 190.0));
      vec3 lateWood = surfaceColor * vec3(0.84, 0.77, 0.69);
      vec3 earlyWood = surfaceColor * vec3(1.08, 1.04, 0.98);
      surfaceColor = mix(earlyWood, lateWood, earlyLate * 0.65) * mix(0.93, 1.04, pores) * medullary;
      float bump = (rings - 0.5) * 0.025 + (pores - 0.5) * 0.02;
      N = normalize(N + T * (pores - 0.5) * 0.015 + B * bump);
      rough = clamp(rough - 0.06 * (1.0 - earlyLate), 0.16, 0.68);
      clearcoat = 0.52;
    } else if (uMaterialClass == 1) {
      // Cast / Machined Metal: fine brushed micro-grooves + subtle forged patina
      float brushed = vnoise(vec2(pWorld.x * 14.0, pWorld.y * 220.0));
      float patina = fbm(pWorld * 4.5);
      surfaceColor *= mix(0.88, 1.09, 0.65 * brushed + 0.35 * patina);
      rough = clamp(rough * mix(0.84, 1.20, patina), 0.08, 0.48);
      N = normalize(N + T * (brushed - 0.5) * 0.05 + B * (patina - 0.5) * 0.025);
    } else if (uMaterialClass == 2) {
      // Quartz Crystal / Glacial Ice: internal caustic sheen + crisp frosted micro-facets
      float frost = fbm(pWorld * 9.0);
      N = normalize(N + (T * (frost - 0.5) + B * (vnoise(pWorld * 18.0) - 0.5)) * 0.04);
      surfaceColor = mix(surfaceColor, vec3(0.78, 0.95, 1.0), 0.25 * (1.0 - max(dot(N, V), 0.0)));
      clearcoat = 0.78;
    } else if (uMaterialClass == 3) {
      // Volcanic Obsidian: deep vitreous black core + conchoidal glass ripples
      float conchoidal = sin(length(pWorld) * 32.0 + fbm(pWorld * 4.0) * 4.5);
      N = normalize(N + T * conchoidal * 0.04 + B * (fbm(pWorld * 8.0) - 0.5) * 0.025);
      surfaceColor = mix(surfaceColor, vec3(0.11, 0.15, 0.23), 0.28);
      clearcoat = 0.94;
    } else if (uMaterialClass == 4) {
      // Single-Crystal Diamond: sharp brilliance + chromatic grazing dispersion
      float facet = floor(fbm(pWorld * 8.0) * 6.0) / 6.0;
      N = normalize(N + T * (facet - 0.5) * 0.07 + B * (vnoise(pWorld * 14.0) - 0.5) * 0.04);
      clearcoat = 1.0;
    }

    float NoV = max(dot(N, V), 0.001);
    vec3 R = reflect(-V, N);
    vec3 L1 = normalize(vec3(0.55, 0.88, 0.45));
    vec3 L2 = normalize(vec3(-0.68, 0.42, -0.52));
    vec3 H1 = normalize(L1 + V);
    vec3 H2 = normalize(L2 + V);

    float diff1 = max(dot(N, L1), 0.0);
    float diff2 = max(dot(N, L2), 0.0) * 0.48;
    float hemi = 0.22 + 0.18 * (N.y * 0.5 + 0.5);

    // Cook-Torrance inspired dual specular + Fresnel + IBL
    vec3 F0 = mix(vec3(0.045), surfaceColor, metallic);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - NoV, 4.5);
    float shininess = mix(18.0, 220.0, pow(1.0 - rough, 1.4));
    float normFactor = (shininess + 8.0) / 28.0;
    float spec1 = pow(max(dot(N, H1), 0.0), shininess) * normFactor;
    float spec2 = pow(max(dot(N, H2), 0.0), shininess * 0.7) * normFactor * 0.45;
    vec3 env = sampleStudioEnv(R, rough);

    vec3 diffusePart = surfaceColor * (1.0 - metallic * 0.82) * (hemi + diff1 * 0.88 + diff2);
    vec3 specPart = F * (env * mix(0.45, 1.25, metallic) + vec3(1.0, 0.98, 0.94) * spec1 + vec3(0.58, 0.86, 1.0) * spec2);
    vec3 lit = diffusePart + specPart;

    if (clearcoat > 0.01) {
      float ccSpec = pow(max(dot(N, H1), 0.0), 180.0) * 1.45;
      float ccFresnel = pow(1.0 - NoV, 4.0);
      lit += clearcoat * (env * ccFresnel * 0.65 + vec3(0.96, 0.99, 1.0) * ccSpec * 0.42);
    }

    if (uMaterialClass == 4) {
      // Prismatic dispersion shimmer for Single-Crystal Diamond
      float dispAngle = pow(1.0 - NoV, 2.8);
      vec3 prism = 0.5 + 0.5 * cos(vec3(0.0, 2.09, 4.18) + (R.x * 5.0 + R.z * 4.0 + uTime * 0.2));
      lit += prism * dispAngle * 0.36;
    }

    // Subtle anodized rim highlight near mesh perimeter
    float edgeDist = min(min(vUv.x, 1.0 - vUv.x), min(vUv.y, 1.0 - vUv.y));
    float borderHighlight = smoothstep(0.03, 0.0, edgeDist);
    vec3 rimTint = vec3(0.14, 0.46, 0.54);
    lit = mix(lit, lit * 0.8 + rimTint * 0.5, borderHighlight * 0.32);

    lit = acesToneMap(lit * 1.08);
    lit = pow(lit, vec3(0.94));

    // Bioluminescent cyan modal energy & Chladni nodal lines
    float absMode = abs(vModalEnergy);
    float nodalContour = smoothstep(0.08, 0.0, absMode) * uActiveGlow * 0.28;
    float antiNodeGlow = clamp(absMode * 2.4, 0.0, 1.0);

    // Expanding concentric strike shockwave from hit UV
    float dist = length(vUv - uStrikeUv);
    float wavePhase = dist * 24.0 - (1.0 - uStrikeFlash) * 14.0;
    float ripple = exp(-dist * 5.2) * (0.5 + 0.5 * cos(wavePhase)) * uStrikeFlash;

    vec3 cyan = vec3(0.24, 0.95, 1.0);
    vec3 amber = vec3(0.96, 0.72, 0.38);
    lit += cyan * (antiNodeGlow * 0.75 + ripple * 1.15 + nodalContour);
    lit += amber * (pow(ripple, 3.0) * 0.48);

    // Chladni nodal iso-contour: constant-width anti-aliased line where the static eigenshape crosses zero
    if (uInspectOn > 0.5) {
      float f = vInspect;
      float w = max(fwidth(f), 1e-6);
      float line = 1.0 - smoothstep(0.9 * w, 2.2 * w, abs(f));
      float iso = abs(abs(f) - 0.25);
      float isoLine = (1.0 - smoothstep(0.6 * w, 1.6 * w, iso)) * 0.55;
      lit = mix(lit * 0.55, lit, 0.4);
      lit = mix(lit, amber, clamp(isoLine, 0.0, 1.0));
      lit = mix(lit, cyan * 1.25, clamp(line, 0.0, 1.0));
    }

    gl_FragColor = vec4(lit, 1.0);
  }
`;

export class AcousticViewport3D {
  private container: HTMLElement;
  private renderer: THREE.WebGLRenderer;
  private scene: THREE.Scene;
  private camera: THREE.PerspectiveCamera;
  private raycaster = new THREE.Raycaster();
  private pointer = new THREE.Vector2();

  private instrumentGroup = new THREE.Group();
  private bodyMesh: THREE.Mesh | null = null;
  private bodyMaterial: THREE.ShaderMaterial;
  private ribLines: THREE.LineSegments | null = null;
  private stringLines: THREE.LineSegments | null = null;
  private stringMaterial: THREE.LineBasicMaterial;
  private strikeMarker: THREE.Mesh;
  private bridgeMarker: THREE.Mesh;
  private micLeftMarker: THREE.Mesh;
  private micRightMarker: THREE.Mesh;

  private currentBundle: SolvedMeshBundle | null = null;
  private vertexToTriMap: Uint32Array | null = null;
  private meshSpan = 1.0;
  private meshCenter = new THREE.Vector3();
  private bridgeU = 0.58;
  private bridgeV = 0.46;
  private bridgeVisible = false;
  private bridgeEditMode = false;
  private micDistRatio = 1.0;
  private micAngleDeg = 35.0;
  private micHeightRatio = 0.75;

  private modeWeights = new Float32Array(8);
  private targetWeights = new Float32Array(8);
  private strikeFlash = 0;
  private activeGlow = 0;
  private clock = new THREE.Clock();
  private inspectedMode: number | null = null;
  private inspectAttr: THREE.BufferAttribute | null = null;

  // Orbit & multi-touch state
  private orbitYaw = 0.42;
  private orbitPitch = 0.56;
  private orbitRadius = 1.65;
  private activePointers = new Map<number, { x: number; y: number; mode: 'orbit' | 'bridge' | 'strike' }>();
  private lastPinchDist: number | null = null;

  private onStrikeCallback: ((vertexId: number, u: number, v: number, velocity: number) => void) | null = null;
  private onBridgeMoveCallback: ((u: number, v: number) => void) | null = null;

  constructor(container: HTMLElement) {
    this.container = container;

    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true, powerPreference: 'high-performance' });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.renderer.setSize(container.clientWidth, container.clientHeight);
    this.renderer.domElement.id = 'ff-three-canvas';
    container.appendChild(this.renderer.domElement);

    this.scene = new THREE.Scene();
    this.camera = new THREE.PerspectiveCamera(42, container.clientWidth / Math.max(container.clientHeight, 1), 0.02, 40);
    this.updateCameraTransform();

    // Subtle studio floor grid + contact shadow disc
    const grid = new THREE.GridHelper(3.4, 24, 0x1c6b7a, 0x111a2b);
    grid.position.y = -0.34;
    (grid.material as THREE.Material).transparent = true;
    (grid.material as THREE.Material).opacity = 0.32;
    this.scene.add(grid);

    const shadowGeo = new THREE.CircleGeometry(0.95, 48);
    shadowGeo.rotateX(-Math.PI / 2);
    const shadowMat = new THREE.ShaderMaterial({
      transparent: true,
      depthWrite: false,
      vertexShader: `varying vec2 vUv; void main() { vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`,
      fragmentShader: `varying vec2 vUv; void main() { float d = length(vUv - 0.5) * 2.0; float a = smoothstep(1.0, 0.08, d) * 0.48; gl_FragColor = vec4(0.01, 0.02, 0.04, a); }`
    });
    const shadowDisc = new THREE.Mesh(shadowGeo, shadowMat);
    shadowDisc.position.y = -0.338;
    this.scene.add(shadowDisc);

    this.scene.add(this.instrumentGroup);

    this.bodyMaterial = new THREE.ShaderMaterial({
      vertexShader: BODY_VERTEX_SHADER,
      fragmentShader: BODY_FRAGMENT_SHADER,
      side: THREE.DoubleSide,
      uniforms: {
        uTime: { value: 0 },
        uDispScale: { value: 0.018 },
        uModeWeights: { value: Array.from(this.modeWeights) },
        uBaseColor: { value: new THREE.Color(0.58, 0.41, 0.24) },
        uMetallic: { value: 0.1 },
        uRoughness: { value: 0.5 },
        uMaterialClass: { value: 0 },
        uStrikeUv: { value: new THREE.Vector2(0.5, 0.5) },
        uStrikeFlash: { value: 0 },
        uActiveGlow: { value: 0 },
        uInspectOn: { value: 0 },
        uInspectPhase: { value: 0 }
      }
    });

    this.stringMaterial = new THREE.LineBasicMaterial({
      color: 0x5beaff,
      transparent: true,
      opacity: 0.72
    });

    const markerGeo = new THREE.RingGeometry(0.014, 0.024, 24);
    markerGeo.rotateX(-Math.PI / 2);
    this.strikeMarker = new THREE.Mesh(
      markerGeo,
      new THREE.MeshBasicMaterial({ color: 0x3df2ff, side: THREE.DoubleSide, transparent: true, opacity: 0.9 })
    );
    this.strikeMarker.visible = false;
    this.instrumentGroup.add(this.strikeMarker);

    const bridgeGeo = new THREE.BoxGeometry(0.026, 0.018, 0.075);
    this.bridgeMarker = new THREE.Mesh(
      bridgeGeo,
      new THREE.MeshBasicMaterial({ color: 0xf4b860, transparent: true, opacity: 0.88 })
    );
    this.bridgeMarker.visible = false;
    this.instrumentGroup.add(this.bridgeMarker);

    const micGeo = new THREE.OctahedronGeometry(0.026, 0);
    const micMatL = new THREE.MeshBasicMaterial({ color: 0x3df2ff, wireframe: true, transparent: true, opacity: 0.55 });
    const micMatR = new THREE.MeshBasicMaterial({ color: 0x1c6b7a, wireframe: true, transparent: true, opacity: 0.65 });
    this.micLeftMarker = new THREE.Mesh(micGeo, micMatL);
    this.micRightMarker = new THREE.Mesh(micGeo, micMatR);
    this.scene.add(this.micLeftMarker, this.micRightMarker);
    this.updateMicMarkers();

    this.bindEvents();
    this.animate();
  }

  onStrike(cb: (vertexId: number, u: number, v: number, velocity: number) => void): void {
    this.onStrikeCallback = cb;
  }

  onBridgeMove(cb: (u: number, v: number) => void): void {
    this.onBridgeMoveCallback = cb;
  }

  setBridgeEditMode(enabled: boolean): void {
    this.bridgeEditMode = enabled;
  }

  setBridgeUv(u: number, v: number, visible: boolean): void {
    this.bridgeU = Math.max(0.1, Math.min(0.9, u));
    this.bridgeV = Math.max(0.1, Math.min(0.9, v));
    this.bridgeVisible = visible;
    this.updateBridgeMarkerPosition();
  }

  setMicConfig(distRatio: number, angleDeg: number, heightRatio = 0.75): void {
    this.micDistRatio = Math.max(0.25, Math.min(3.0, distRatio));
    this.micAngleDeg = Math.max(0, Math.min(90, angleDeg));
    this.micHeightRatio = Math.max(-0.5, Math.min(1.5, heightRatio));
    this.updateMicMarkers();
  }

  setShowMics(visible: boolean): void {
    this.micLeftMarker.visible = visible;
    this.micRightMarker.visible = visible;
  }

  private updateMicMarkers(): void {
    const dist = this.meshSpan * this.micDistRatio;
    const rad = (this.micAngleDeg * Math.PI) / 180;
    const yOff = this.meshSpan * this.micHeightRatio;
    this.micLeftMarker.position.set(
      this.meshCenter.x - dist * Math.sin(rad),
      this.meshCenter.y + yOff,
      this.meshCenter.z + dist * Math.cos(rad)
    );
    this.micRightMarker.position.set(
      this.meshCenter.x + dist * Math.sin(rad),
      this.meshCenter.y + yOff,
      this.meshCenter.z + dist * Math.cos(rad)
    );
  }

  private updateBridgeMarkerPosition(): void {
    if (!this.bridgeVisible || !this.currentBundle || this.currentBundle.vertexCount === 0) {
      this.bridgeMarker.visible = false;
      return;
    }
    const uvs = this.currentBundle.uvs;
    const pos = this.currentBundle.positions;
    let bestV = 0;
    let bestD2 = 1e9;
    for (let i = 0; i < this.currentBundle.vertexCount; i++) {
      const du = uvs[i * 2] - this.bridgeU;
      const dv = uvs[i * 2 + 1] - this.bridgeV;
      const d2 = du * du + dv * dv;
      if (d2 < bestD2) {
        bestD2 = d2;
        bestV = i;
      }
    }
    this.bridgeMarker.position.set(pos[bestV * 3], pos[bestV * 3 + 1] + 0.014, pos[bestV * 3 + 2]);
    this.bridgeMarker.visible = true;
  }

  setMeshBundle(bundle: SolvedMeshBundle): void {
    this.currentBundle = bundle;

    if (this.bodyMesh) {
      this.instrumentGroup.remove(this.bodyMesh);
      this.bodyMesh.geometry.dispose();
    }
    if (this.ribLines) {
      this.instrumentGroup.remove(this.ribLines);
      this.ribLines.geometry.dispose();
      this.ribLines = null;
    }
    if (this.stringLines) {
      this.instrumentGroup.remove(this.stringLines);
      this.stringLines.geometry.dispose();
      this.stringLines = null;
    }

    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(bundle.positions, 3));
    geo.setAttribute('normal', new THREE.BufferAttribute(bundle.normals, 3));
    geo.setAttribute('uv', new THREE.BufferAttribute(bundle.uvs, 2));
    geo.setIndex(new THREE.BufferAttribute(bundle.triIndices, 1));
    this.vertexToTriMap = bundle.triIndices;

    // Bind top 8 mode shapes as vertex attributes for zero-CPU-loop GPU modal animation
    const nv = bundle.vertexCount;
    for (let m = 0; m < 8; m++) {
      const attr = new Float32Array(nv);
      if (m < bundle.visModeCount) {
        const start = m * nv;
        attr.set(bundle.modeShapes.subarray(start, start + nv));
      }
      geo.setAttribute(`aMode${m}`, new THREE.BufferAttribute(attr, 1));
    }

    this.inspectAttr = new THREE.BufferAttribute(new Float32Array(nv), 1);
    geo.setAttribute('aInspect', this.inspectAttr);

    geo.computeBoundingSphere();
    geo.computeBoundingBox();
    const sphere = geo.boundingSphere;
    if (sphere && sphere.radius > 1e-4) {
      this.meshSpan = Math.max(sphere.radius * 1.4, 0.35);
      this.meshCenter.copy(sphere.center);
      this.orbitRadius = Math.max(0.85, sphere.radius * 2.55);
      this.updateCameraTransform();
      this.updateMicMarkers();
    }

    let safeDispScale = Math.min(0.016, this.meshSpan * 0.022);
    if (geo.boundingBox) {
      const sz = new THREE.Vector3();
      geo.boundingBox.getSize(sz);
      const dims = [sz.x, sz.y, sz.z].sort((a, b) => a - b);
      // Use cross-section span (middle dim for flat plates, smallest dim for 3D tubes/bars)
      const crossSpan = dims[0] < 0.008 ? dims[1] : dims[0];
      safeDispScale = Math.min(safeDispScale, Math.max(0.0018, crossSpan * 0.085));
    }
    this.bodyMaterial.uniforms.uDispScale.value = safeDispScale;

    this.bodyMesh = new THREE.Mesh(geo, this.bodyMaterial);
    this.instrumentGroup.add(this.bodyMesh);

    if (bundle.ribSegments.length >= 6) {
      const rGeo = new THREE.BufferGeometry();
      rGeo.setAttribute('position', new THREE.BufferAttribute(bundle.ribSegments, 3));
      this.ribLines = new THREE.LineSegments(
        rGeo,
        new THREE.LineBasicMaterial({ color: 0xf4b860, transparent: true, opacity: 0.78 })
      );
      this.ribLines.position.y = -0.004;
      this.instrumentGroup.add(this.ribLines);
    }

    if (bundle.stringSegments.length >= 6) {
      const sGeo = new THREE.BufferGeometry();
      sGeo.setAttribute('position', new THREE.BufferAttribute(bundle.stringSegments, 3));
      this.stringLines = new THREE.LineSegments(sGeo, this.stringMaterial);
      this.instrumentGroup.add(this.stringLines);
    }

    if (bundle.materialColor && bundle.materialColor.length === 3) {
      this.bodyMaterial.uniforms.uBaseColor.value.setRGB(
        bundle.materialColor[0],
        bundle.materialColor[1],
        bundle.materialColor[2]
      );
    }
    this.bodyMaterial.uniforms.uMetallic.value = bundle.materialMetallic ?? 0.2;
    this.bodyMaterial.uniforms.uRoughness.value = bundle.materialRoughness ?? 0.45;
    const mid = bundle.materialId ?? -1;
    let matClass = 0;
    if (mid === 0 || mid === 2 || mid === 11) matClass = 0; // Wood
    else if (mid === 1 || mid === 4 || mid === 5 || mid === 6 || mid === 10) matClass = 1; // Metal
    else if (mid === 3 || mid === 9) matClass = 2; // Crystal / Ice
    else if (mid === 7) matClass = 3; // Obsidian
    else if (mid === 8) matClass = 4; // Diamond
    else matClass = (bundle.materialMetallic ?? 0) >= 0.65 ? 1 : (bundle.materialRoughness ?? 0.5) <= 0.16 ? 2 : 0;
    this.bodyMaterial.uniforms.uMaterialClass.value = matClass;
    this.refreshInspectAttribute();
    this.updateBridgeMarkerPosition();
  }

  /** Lock the viewport onto a single eigenmode (0..15) or return to normal playing display with null. */
  setInspectedMode(modeIndex: number | null): void {
    this.inspectedMode =
      modeIndex !== null && Number.isInteger(modeIndex) && modeIndex >= 0 && modeIndex < 16 ? modeIndex : null;
    this.refreshInspectAttribute();
  }

  private refreshInspectAttribute(): void {
    const attr = this.inspectAttr;
    const bundle = this.currentBundle;
    if (!attr || !bundle) {
      this.bodyMaterial.uniforms.uInspectOn.value = 0;
      return;
    }
    const m = this.inspectedMode;
    if (m === null || m >= bundle.visModeCount) {
      this.bodyMaterial.uniforms.uInspectOn.value = 0;
      return;
    }
    const nv = bundle.vertexCount;
    const src = bundle.modeShapes.subarray(m * nv, (m + 1) * nv);
    let peak = 1e-12;
    for (let i = 0; i < nv; i++) {
      const a = Math.abs(src[i]);
      if (a > peak) peak = a;
    }
    const dst = attr.array as Float32Array;
    for (let i = 0; i < nv; i++) dst[i] = src[i] / peak;
    attr.needsUpdate = true;
    this.bodyMaterial.uniforms.uInspectOn.value = 1;
  }

  applyTelemetry(frame: VisualTelemetryFrame): void {
    let maxE = 0;
    for (let m = 0; m < 8; m++) {
      const e = m < frame.activeModeCount ? frame.modeEnergy[m] : 0;
      this.targetWeights[m] = e;
      if (e > maxE) maxE = e;
    }
    this.activeGlow = Math.min(1.0, frame.peakLevel * 3.5 + maxE * 4.0);
    if (frame.strikeFlash > this.strikeFlash) {
      this.strikeFlash = frame.strikeFlash;
    }
  }

  triggerVisualStrikeAtUv(u: number, v: number): void {
    this.bodyMaterial.uniforms.uStrikeUv.value.set(u, v);
    this.strikeFlash = 1.0;
  }

  private updateCameraTransform(): void {
    const x = this.orbitRadius * Math.cos(this.orbitPitch) * Math.sin(this.orbitYaw);
    const y = this.orbitRadius * Math.sin(this.orbitPitch);
    const z = this.orbitRadius * Math.cos(this.orbitPitch) * Math.cos(this.orbitYaw);
    this.camera.position.set(x, y, z);
    this.camera.lookAt(0, 0, 0);
  }

  private bindEvents(): void {
    const canvas = this.renderer.domElement;

    const raycastBody = (clientX: number, clientY: number) => {
      if (!this.bodyMesh) return null;
      const rect = canvas.getBoundingClientRect();
      this.pointer.x = ((clientX - rect.left) / rect.width) * 2 - 1;
      this.pointer.y = -((clientY - rect.top) / rect.height) * 2 + 1;
      this.raycaster.setFromCamera(this.pointer, this.camera);
      const hits = this.raycaster.intersectObject(this.bodyMesh, false);
      return hits.length > 0 ? hits[0] : null;
    };

    canvas.addEventListener('pointerdown', (ev) => {
      const hit = raycastBody(ev.clientX, ev.clientY);
      const wantsBridge = (this.bridgeEditMode || ev.shiftKey) && this.bridgeVisible;

      if (hit && wantsBridge) {
        const u = Math.max(0.1, Math.min(0.9, hit.uv ? hit.uv.x : 0.5));
        const v = Math.max(0.1, Math.min(0.9, hit.uv ? hit.uv.y : 0.5));
        this.bridgeU = u;
        this.bridgeV = v;
        this.bridgeMarker.position.copy(hit.point).add(new THREE.Vector3(0, 0.014, 0));
        this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'bridge' });
        return;
      }

      if (hit && hit.faceIndex != null && this.currentBundle && this.vertexToTriMap && (ev.button === 0 || ev.pointerType !== 'mouse')) {
        const vId = this.vertexToTriMap[hit.faceIndex * 3];
        const u = hit.uv ? hit.uv.x : 0.5;
        const v = hit.uv ? hit.uv.y : 0.5;
        const vel = ev.pressure > 0 && ev.pressure !== 0.5 ? Math.max(0.25, Math.min(1.0, 0.25 + 0.75 * ev.pressure)) : 0.88;
        this.triggerVisualStrikeAtUv(u, v);
        this.strikeMarker.position.copy(hit.point).add(new THREE.Vector3(0, 0.008, 0));
        this.strikeMarker.visible = true;
        this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'strike' });
        if (this.onStrikeCallback) {
          this.onStrikeCallback(vId, u, v, vel);
        }
        return;
      }

      this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'orbit' });
    });

    window.addEventListener('pointermove', (ev) => {
      const entry = this.activePointers.get(ev.pointerId);
      if (!entry) return;

      if (entry.mode === 'bridge') {
        const hit = raycastBody(ev.clientX, ev.clientY);
        if (hit && hit.uv) {
          this.bridgeU = Math.max(0.1, Math.min(0.9, hit.uv.x));
          this.bridgeV = Math.max(0.1, Math.min(0.9, hit.uv.y));
          this.bridgeMarker.position.copy(hit.point).add(new THREE.Vector3(0, 0.014, 0));
        }
        return;
      }

      if (entry.mode === 'orbit') {
        const orbitPtrs = Array.from(this.activePointers.values()).filter((p) => p.mode === 'orbit');
        if (orbitPtrs.length === 2) {
          entry.x = ev.clientX;
          entry.y = ev.clientY;
          const dist = Math.hypot(orbitPtrs[0].x - orbitPtrs[1].x, orbitPtrs[0].y - orbitPtrs[1].y);
          if (this.lastPinchDist !== null) {
            this.orbitRadius = Math.max(0.45, Math.min(4.2, this.orbitRadius - (dist - this.lastPinchDist) * 0.004));
            this.updateCameraTransform();
          }
          this.lastPinchDist = dist;
          return;
        }
        const dx = ev.clientX - entry.x;
        const dy = ev.clientY - entry.y;
        entry.x = ev.clientX;
        entry.y = ev.clientY;
        this.orbitYaw -= dx * 0.008;
        this.orbitPitch = Math.max(-1.1, Math.min(1.38, this.orbitPitch + dy * 0.008));
        this.updateCameraTransform();
      }
    });

    const endPointer = (ev: PointerEvent) => {
      const entry = this.activePointers.get(ev.pointerId);
      if (entry?.mode === 'bridge' && this.onBridgeMoveCallback) {
        this.onBridgeMoveCallback(this.bridgeU, this.bridgeV);
      }
      this.activePointers.delete(ev.pointerId);
      this.lastPinchDist = null;
    };
    window.addEventListener('pointerup', endPointer);
    window.addEventListener('pointercancel', endPointer);

    canvas.addEventListener(
      'wheel',
      (ev) => {
        ev.preventDefault();
        this.orbitRadius = Math.max(0.45, Math.min(4.2, this.orbitRadius + ev.deltaY * 0.0012));
        this.updateCameraTransform();
      },
      { passive: false }
    );

    const ro = new ResizeObserver(() => {
      const w = this.container.clientWidth;
      const h = Math.max(this.container.clientHeight, 1);
      this.camera.aspect = w / h;
      this.camera.updateProjectionMatrix();
      this.renderer.setSize(w, h);
    });
    ro.observe(this.container);
  }

  private animate = (): void => {
    requestAnimationFrame(this.animate);
    const t = this.clock.getElapsedTime();

    this.strikeFlash = Math.max(0, this.strikeFlash - 0.025);
    this.activeGlow = Math.max(0, this.activeGlow * 0.94);

    const arr = this.bodyMaterial.uniforms.uModeWeights.value as number[];
    for (let m = 0; m < 8; m++) {
      this.modeWeights[m] += (this.targetWeights[m] - this.modeWeights[m]) * 0.35;
      const osc = Math.sin(t * (22.0 + m * 14.0));
      arr[m] = Math.min(0.45, this.modeWeights[m] * 5.0) * osc;
    }

    this.bodyMaterial.uniforms.uTime.value = t;
    this.bodyMaterial.uniforms.uInspectPhase.value = 0.85 * Math.sin(t * 4.2);
    this.bodyMaterial.uniforms.uStrikeFlash.value = this.strikeFlash;
    this.bodyMaterial.uniforms.uActiveGlow.value = this.activeGlow;

    if (this.stringLines) {
      const hueColor = new THREE.Color().setRGB(
        0.22 + 0.14 * this.activeGlow,
        0.72 + 0.28 * this.activeGlow,
        0.88 + 0.12 * this.activeGlow
      );
      this.stringMaterial.color.copy(hueColor);
      this.stringMaterial.opacity = 0.45 + 0.55 * Math.min(1, this.activeGlow + this.strikeFlash);
    }

    if (this.strikeMarker.visible) {
      const mat = this.strikeMarker.material as THREE.MeshBasicMaterial;
      mat.opacity = 0.25 + 0.75 * this.strikeFlash;
      const s = 1.0 + (1.0 - this.strikeFlash) * 1.4;
      this.strikeMarker.scale.set(s, s, s);
    }

    this.renderer.render(this.scene, this.camera);
  };
}
