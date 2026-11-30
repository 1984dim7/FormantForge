import * as THREE from 'three';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';
import { SolvedMeshBundle, VisualTelemetryFrame } from '../protocol/BridgeProtocol';
import { VisualModelManager } from './VisualModelManager';
import {
  OUTLINE_COUNT,
  applyClayDrag,
  applyPenStroke,
  normalizeTheta,
  smoothOutline
} from '../workshop/OutlineMath';
import { prefersReducedMotion } from '../ui/motion';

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
  uniform float uScanProgress;
  uniform float uWorkshopHeat;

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

    // Subtle dark-material Fresnel rim lift so obsidian / grenadilla / carbon don't sink into #070b11
    float baseLum = dot(uBaseColor, vec3(0.299, 0.587, 0.114));
    float darkLift = smoothstep(0.24, 0.06, baseLum);
    lit += vec3(0.18, 0.36, 0.48) * pow(1.0 - NoV, 3.0) * darkLift * 0.55;

    lit = acesToneMap(lit * 1.08);
    lit = pow(lit, vec3(0.94));

    // Bioluminescent cyan modal energy & Chladni nodal lines
    float absMode = abs(vModalEnergy);
    float nodalContour = smoothstep(0.08, 0.0, absMode) * uActiveGlow * 0.28;
    float antiNodeGlow = clamp(absMode * mix(2.4, 3.8, uWorkshopHeat), 0.0, 1.0);

    // Expanding concentric strike shockwave from hit UV
    float dist = length(vUv - uStrikeUv);
    float wavePhase = dist * 24.0 - (1.0 - uStrikeFlash) * 14.0;
    float ripple = exp(-dist * 5.2) * (0.5 + 0.5 * cos(wavePhase)) * uStrikeFlash;

    vec3 cyan = vec3(0.24, 0.95, 1.0);
    vec3 amber = vec3(0.96, 0.72, 0.38);
    lit += cyan * (antiNodeGlow * mix(0.75, 1.08, uWorkshopHeat) + ripple * 1.15 + nodalContour);
    lit += amber * (pow(ripple, 3.0) * 0.48);

    if (uWorkshopHeat > 0.5 && uInspectOn < 0.5) {
      float wf = abs(vModalEnergy);
      float fw = max(fwidth(wf), 1e-4);
      float chladni = (1.0 - smoothstep(0.8 * fw, 2.2 * fw, wf)) * clamp(uActiveGlow * 1.8, 0.12, 0.65);
      lit = mix(lit, vec3(0.04, 0.09, 0.16), chladni * 0.55);
    }

    // FEM hot-swap scanline sweep
    if (uScanProgress < 1.2) {
      float scanBand = exp(-pow((vUv.x - uScanProgress) * 14.0, 2.0)) * smoothstep(1.2, 0.95, uScanProgress);
      lit += cyan * scanBand * 0.65;
    }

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
  private exciterGroup = new THREE.Group();
  private roomBoxLines: THREE.LineSegments | null = null;
  private roomBoxMaterial: THREE.LineBasicMaterial;
  private strikeMarker: THREE.Mesh;
  private bridgeMarker: THREE.Mesh;
  private micLeftMarker: THREE.Mesh;
  private micRightMarker: THREE.Mesh;

  // 3D Exciter rig meshes
  private hammerPivot = new THREE.Group();
  private pluckPickGroup = new THREE.Group();
  private bowGroup = new THREE.Group();
  private bowHairMesh: THREE.Mesh | null = null;
  private airGroup = new THREE.Group();
  private airStreams: THREE.Mesh[] = [];
  private exciterType = 0;
  private exciterHardness = 0.6;
  private bowAngleDeg = 0;
  private strikeU = 0.46;
  private strikeV = 0.48;
  private strikeTargetPos = new THREE.Vector3(0, 0.01, 0);
  private strikeAnimPhase = 0;
  private bowStrokePhase = 0;
  private stringBaseColor = new THREE.Color(0x5beaff);
  private xrayMode = false;
  private visualModels = new VisualModelManager();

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
  private scanProgress = 1.5;
  private lastAnimTime = 0;
  private clock = new THREE.Clock();
  private inspectedMode: number | null = null;
  private inspectAttr: THREE.BufferAttribute | null = null;

  // Orbit & multi-touch state
  private orbitYaw = 0.42;
  private orbitPitch = 0.56;
  private orbitRadius = 1.65;
  private activePointers = new Map<number, { x: number; y: number; mode: 'orbit' | 'bridge' | 'strike' | 'workshop' }>();
  private lastPinchDist: number | null = null;

  private onStrikeCallback: ((vertexId: number, u: number, v: number, velocity: number) => void) | null = null;
  private onBridgeMoveCallback: ((u: number, v: number) => void) | null = null;
  private onOutlineChangeCallback: ((radii: number[], committed: boolean) => void) | null = null;
  private onWorkshopStrikeCallback: ((vertexId: number) => void) | null = null;
  private onSigmaChangeCallback: ((sigma: number) => void) | null = null;

  // Workshop W2 direct manipulation state
  private workshopMode = false;
  private workshopTool: 'clay' | 'pen' = 'clay';
  private workshopSigma = 0.26;
  private workshopMirror = true;
  private workshopRadii: number[] | null = null;
  private workshopLengthM = 0.55;
  private workshopHitLimit = false;
  private outlineLine: THREE.LineLoop;
  private outlineMat: THREE.LineBasicMaterial;
  private hoverDot: THREE.Mesh;
  private penTrailLine: THREE.Line;
  private solveRingMesh: THREE.Mesh;
  private workshopSolvingSlow = false;
  private hoveringOutline = false;
  private cameraTween: {
    startYaw: number;
    startPitch: number;
    startRadius: number;
    targetYaw: number;
    targetPitch: number;
    targetRadius: number;
    startMs: number;
    durationMs: number;
  } | null = null;
  private springTween: {
    startRadii: number[];
    targetRadii: number[];
    startMs: number;
    durationMs: number;
  } | null = null;
  private savedOrbit: { yaw: number; pitch: number; radius: number } | null = null;
  private dragState: {
    kind: 'clay' | 'pen';
    theta0: number;
    startR: number;
    baseRadii: number[];
    currentRadii: number[];
    lastPenPt: { theta: number; r: number };
    lastEmitMs: number;
  } | null = null;
  private raycasterPlane = new THREE.Plane(new THREE.Vector3(0, 1, 0), 0);
  private planeHit = new THREE.Vector3();

  constructor(container: HTMLElement) {
    this.container = container;

    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true, powerPreference: 'high-performance' });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.renderer.setSize(container.clientWidth, container.clientHeight);
    this.renderer.domElement.id = 'ff-three-canvas';
    container.appendChild(this.renderer.domElement);

    this.scene = new THREE.Scene();
    const pmrem = new THREE.PMREMGenerator(this.renderer);
    this.scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
    this.scene.environmentIntensity = 0.55;
    pmrem.dispose();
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

    // Subtle studio lighting for 3D exciters (Hammer / Bow / Pick / Streamlines)
    const hemi = new THREE.HemisphereLight(0xd9ecff, 0x101828, 1.35);
    const keyLight = new THREE.DirectionalLight(0xfff4e2, 1.55);
    keyLight.position.set(1.8, 2.6, 1.4);
    const fillLight = new THREE.DirectionalLight(0x4be8ff, 0.72);
    fillLight.position.set(-2.0, 1.2, -1.5);
    this.scene.add(hemi, keyLight, fillLight);

    this.roomBoxMaterial = new THREE.LineBasicMaterial({
      color: 0x3df2ff,
      transparent: true,
      opacity: 0.22
    });
    this.setRoomConfig(2, 1.0, 0.28);

    this.instrumentGroup.add(this.exciterGroup);
    this.buildExciterRig();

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
        uInspectPhase: { value: 0 },
        uScanProgress: { value: 1.5 },
        uWorkshopHeat: { value: 0 }
      }
    });

    this.outlineMat = new THREE.LineBasicMaterial({ color: 0x3df2ff, transparent: true, opacity: 0.92 });
    const outGeo = new THREE.BufferGeometry();
    outGeo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(OUTLINE_COUNT * 3), 3));
    this.outlineLine = new THREE.LineLoop(outGeo, this.outlineMat);
    this.outlineLine.visible = false;
    this.outlineLine.renderOrder = 3;
    this.scene.add(this.outlineLine);

    this.hoverDot = new THREE.Mesh(
      new THREE.SphereGeometry(0.011, 14, 10),
      new THREE.MeshBasicMaterial({ color: 0x3df2ff, depthTest: false })
    );
    this.hoverDot.visible = false;
    this.hoverDot.renderOrder = 4;
    this.scene.add(this.hoverDot);

    const trailGeo = new THREE.BufferGeometry();
    trailGeo.setAttribute('position', new THREE.BufferAttribute(new Float32Array(0), 3));
    this.penTrailLine = new THREE.Line(
      trailGeo,
      new THREE.LineBasicMaterial({ color: 0xf4b860, transparent: true, opacity: 0.68 })
    );
    this.penTrailLine.visible = false;
    this.scene.add(this.penTrailLine);

    const ringGeo = new THREE.RingGeometry(0.32, 0.335, 48, 1, 0, Math.PI * 1.45);
    ringGeo.rotateX(-Math.PI / 2);
    this.solveRingMesh = new THREE.Mesh(
      ringGeo,
      new THREE.MeshBasicMaterial({ color: 0x3df2ff, transparent: true, opacity: 0.55, side: THREE.DoubleSide })
    );
    this.solveRingMesh.visible = false;
    this.scene.add(this.solveRingMesh);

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

  setInstrumentAssetKey(slug: string | null, bodyType: number): void {
    const femBounds = this.bodyMesh?.geometry.boundingBox ?? null;
    void this.visualModels
      .setActiveAsset(this.instrumentGroup, slug, bodyType, femBounds, this.xrayMode)
      .then(() => {
        this.syncDualMeshVisibility();
      });
  }

  onWorkshopOutlineChange(cb: (radii: number[], committed: boolean) => void): void {
    this.onOutlineChangeCallback = cb;
  }

  onWorkshopBodyStrike(cb: (vertexId: number) => void): void {
    this.onWorkshopStrikeCallback = cb;
  }

  onWorkshopSigmaWheel(cb: (sigma: number) => void): void {
    this.onSigmaChangeCallback = cb;
  }

  setWorkshopMode(active: boolean): void {
    this.workshopMode = active;
    this.bodyMaterial.uniforms.uWorkshopHeat.value = active ? 1.0 : 0.0;
    this.outlineLine.visible = active && Boolean(this.workshopRadii);
    if (!active) {
      this.hoverDot.visible = false;
      this.penTrailLine.visible = false;
      this.solveRingMesh.visible = false;
      this.workshopSolvingSlow = false;
      this.dragState = null;
      this.springTween = null;
      this.savedOrbit = null;
      this.renderer.domElement.style.cursor = 'default';
    } else if (this.visualModels.hasActiveModel()) {
      this.visualModels.clearActive(this.instrumentGroup);
    }
    this.syncDualMeshVisibility();
  }

  setWorkshopTool(tool: 'clay' | 'pen', sigma: number): void {
    this.workshopTool = tool;
    this.workshopSigma = Math.max(0.12, Math.min(0.60, sigma));
  }

  setWorkshopSolving(slowActive: boolean): void {
    this.workshopSolvingSlow = slowActive && this.workshopMode;
    this.solveRingMesh.visible = this.workshopSolvingSlow;
    if (this.workshopSolvingSlow) {
      const s = Math.max(0.35, this.workshopLengthM * 1.45);
      this.solveRingMesh.scale.set(s, s, s);
      this.solveRingMesh.position.set(0, 0.012, 0);
    }
  }

  setWorkshopOutline(radii: number[] | null, lengthM: number, _archHeightM: number, mirror: boolean): void {
    this.workshopLengthM = Math.max(0.12, lengthM);
    this.workshopMirror = mirror;
    if (!radii) {
      this.workshopRadii = null;
      this.outlineLine.visible = false;
      this.hoverDot.visible = false;
      return;
    }
    if (!this.dragState) {
      this.workshopRadii = radii.slice();
    }
    this.updateOutlineGeometry(this.dragState ? this.dragState.currentRadii : radii, this.workshopHitLimit);
    this.outlineLine.visible = this.workshopMode;
  }

  private updateOutlineGeometry(radii: number[], hitLimit: boolean): void {
    const pos = this.outlineLine.geometry.getAttribute('position') as THREE.BufferAttribute;
    const arr = pos.array as Float32Array;
    const n = Math.min(OUTLINE_COUNT, radii.length);
    const halfL = this.workshopLengthM * 0.5;
    for (let i = 0; i < OUTLINE_COUNT; i++) {
      const rNorm = i < n ? radii[i] : 1.0;
      const th = (Math.PI * 2 * i) / OUTLINE_COUNT;
      const R = rNorm * halfL;
      arr[i * 3 + 0] = R * Math.sin(th);
      arr[i * 3 + 1] = 0.008;
      arr[i * 3 + 2] = -R * Math.cos(th);
    }
    pos.needsUpdate = true;
    this.outlineMat.color.setHex(hitLimit ? 0xf4b860 : 0x3df2ff);
  }

  animateCameraTo(yaw: number, pitch: number, radius?: number, durationMs = 220): void {
    const targetR = radius ?? this.orbitRadius;
    if (prefersReducedMotion() || durationMs <= 0) {
      this.cameraTween = null;
      this.orbitYaw = yaw;
      this.orbitPitch = pitch;
      this.orbitRadius = targetR;
      this.updateCameraTransform();
      return;
    }
    this.cameraTween = {
      startYaw: this.orbitYaw,
      startPitch: this.orbitPitch,
      startRadius: this.orbitRadius,
      targetYaw: yaw,
      targetPitch: pitch,
      targetRadius: targetR,
      startMs: performance.now(),
      durationMs
    };
  }

  resetCameraView(): void {
    const defaultR = Math.max(0.85, this.meshSpan * 1.82);
    this.animateCameraTo(0.42, 0.56, defaultR, 240);
  }

  private syncDualMeshVisibility(): void {
    const hasGlb = !this.workshopMode && this.visualModels.hasActiveModel();
    if (hasGlb) {
      this.visualModels.applyXRay(this.xrayMode);
      if (this.bodyMesh) this.bodyMesh.visible = this.xrayMode;
      this.bodyMaterial.wireframe = this.xrayMode;
      if (this.ribLines) this.ribLines.visible = this.xrayMode;
      if (this.stringLines) this.stringLines.visible = this.xrayMode;
    } else {
      if (this.bodyMesh) this.bodyMesh.visible = true;
      this.bodyMaterial.wireframe = this.xrayMode;
      if (this.ribLines) this.ribLines.visible = true;
      if (this.stringLines) this.stringLines.visible = true;
    }
  }

  setXRayMode(enabled: boolean): void {
    this.xrayMode = enabled;
    this.syncDualMeshVisibility();
  }

  setRoomConfig(roomType: number, roomSize: number, roomMix: number): void {
    if (this.roomBoxLines) {
      this.scene.remove(this.roomBoxLines);
      this.roomBoxLines.geometry.dispose();
      this.roomBoxLines = null;
    }
    if (roomType <= 0) return;

    // Physical room ratios scaled visually around the floor plane (-0.34m)
    const profiles: Array<[number, number, number, number]> = [
      [1.0, 1.0, 1.0, 0x3df2ff],
      [2.4, 1.6, 2.0, 0xf4b860], // 1: Luthier Workshop (warm wood room)
      [3.6, 2.2, 2.8, 0x3df2ff], // 2: Recital Studio
      [5.4, 3.4, 4.2, 0x5beaff], // 3: Concert Hall
      [7.2, 4.8, 5.2, 0x8fb8e6]  // 4: Stone Cathedral
    ];
    const p = profiles[Math.max(1, Math.min(4, Math.round(roomType)))];
    const s = Math.max(0.5, Math.min(2.0, roomSize));
    const w = p[0] * s;
    const h = p[1] * s;
    const d = p[2] * s;

    const box = new THREE.BoxGeometry(w, h, d);
    const edges = new THREE.EdgesGeometry(box);
    box.dispose();
    this.roomBoxMaterial.color.setHex(p[3]);
    this.roomBoxMaterial.opacity = Math.max(0.10, Math.min(0.42, 0.12 + roomMix * 0.30));
    this.roomBoxLines = new THREE.LineSegments(edges, this.roomBoxMaterial);
    this.roomBoxLines.position.set(0, -0.34 + h * 0.5, 0);
    this.scene.add(this.roomBoxLines);
  }

  setStringAppearance(materialId: number, _gaugeMm: number): void {
    const palette: Record<number, number> = {
      0: 0x92ecff, // High-Carbon Steel
      1: 0xdbe9f6, // Nylon
      2: 0xf4b860, // Phosphor Bronze
      3: 0xe6d4aa, // Gut
      4: 0xb7d0e8  // Titanium
    };
    this.stringBaseColor.setHex(palette[materialId] ?? 0x92ecff);
  }

  setExciterVisual(excitation: number, hardness: number, bowAngleDeg: number, strikeU: number, strikeV: number): void {
    this.exciterType = excitation;
    this.exciterHardness = Math.max(0, Math.min(1, hardness));
    this.bowAngleDeg = Math.max(-65, Math.min(65, bowAngleDeg));
    this.strikeU = Math.max(0.05, Math.min(0.95, strikeU));
    this.strikeV = Math.max(0.05, Math.min(0.95, strikeV));
    this.updateStrikeTargetPosition();
    this.syncExciterVisibility();
  }

  triggerExciterStrike(): void {
    this.strikeAnimPhase = 1.0;
  }

  private buildExciterRig(): void {
    // 1. Hammer / Mallet (handle + spherical mallet head)
    const malletHead = new THREE.Mesh(
      new THREE.SphereGeometry(0.017, 16, 12),
      new THREE.MeshStandardMaterial({ color: 0xf4b860, roughness: 0.42, metalness: 0.15 })
    );
    malletHead.position.set(0, 0, 0);
    const malletShaft = new THREE.Mesh(
      new THREE.CylinderGeometry(0.0032, 0.0042, 0.19, 10),
      new THREE.MeshStandardMaterial({ color: 0x3b281c, roughness: 0.65 })
    );
    malletShaft.rotation.z = Math.PI / 2;
    malletShaft.position.set(0.095, 0.008, 0);
    this.hammerPivot.add(malletHead, malletShaft);
    this.exciterGroup.add(this.hammerPivot);

    // 2. Pluck Pick (beveled cyan-amber plectrum)
    const pickGeo = new THREE.ConeGeometry(0.014, 0.024, 3);
    pickGeo.rotateX(Math.PI);
    const pickMat = new THREE.MeshStandardMaterial({
      color: 0x3df2ff,
      emissive: 0x0b4c5c,
      roughness: 0.3,
      metalness: 0.1
    });
    const pickMesh = new THREE.Mesh(pickGeo, pickMat);
    this.pluckPickGroup.add(pickMesh);
    this.exciterGroup.add(this.pluckPickGroup);

    // 3. Bowed Stick + Frog + Horsehair Ribbon (rotates smoothly with bowAngleDeg)
    const bowLen = 0.42;
    const stick = new THREE.Mesh(
      new THREE.CylinderGeometry(0.0028, 0.0038, bowLen, 8),
      new THREE.MeshStandardMaterial({ color: 0x6b321d, roughness: 0.48, metalness: 0.08 })
    );
    stick.rotation.x = Math.PI / 2;
    stick.position.y = 0.016;
    const hair = new THREE.Mesh(
      new THREE.BoxGeometry(0.007, 0.002, bowLen * 0.92),
      new THREE.MeshStandardMaterial({ color: 0xf0ead8, emissive: 0x16222c, roughness: 0.72 })
    );
    hair.position.y = 0.002;
    const frog = new THREE.Mesh(
      new THREE.BoxGeometry(0.009, 0.014, 0.032),
      new THREE.MeshStandardMaterial({ color: 0x171b22, roughness: 0.4, metalness: 0.2 })
    );
    frog.position.set(0, 0.009, bowLen * 0.44);
    this.bowHairMesh = hair;
    this.bowGroup.add(stick, hair, frog);
    this.exciterGroup.add(this.bowGroup);

    // 4. Air Jet / Reed aerodynamic streamlines
    const streamMat = new THREE.MeshBasicMaterial({
      color: 0x5beaff,
      transparent: true,
      opacity: 0.55
    });
    for (let i = 0; i < 5; i++) {
      const sMesh = new THREE.Mesh(new THREE.CylinderGeometry(0.0018, 0.0038, 0.075, 8), streamMat.clone());
      sMesh.rotation.z = Math.PI / 2;
      sMesh.position.set(-0.04 + i * 0.022, 0.012 + (i - 2) * 0.005, (i - 2) * 0.007);
      this.airStreams.push(sMesh);
      this.airGroup.add(sMesh);
    }
    this.exciterGroup.add(this.airGroup);
    this.syncExciterVisibility();
  }

  private syncExciterVisibility(): void {
    const hasMesh = Boolean(this.currentBundle && this.currentBundle.vertexCount > 0);
    this.hammerPivot.visible = hasMesh && this.exciterType === 0;
    this.pluckPickGroup.visible = hasMesh && this.exciterType === 1;
    this.bowGroup.visible = hasMesh && this.exciterType === 2;
    this.airGroup.visible = hasMesh && (this.exciterType === 3 || this.exciterType === 4);
  }

  private updateStrikeTargetPosition(): void {
    if (!this.currentBundle || this.currentBundle.vertexCount === 0) return;
    const uvs = this.currentBundle.uvs;
    const pos = this.currentBundle.positions;
    let bestV = 0;
    let bestD2 = 1e9;
    for (let i = 0; i < this.currentBundle.vertexCount; i++) {
      const du = uvs[i * 2] - this.strikeU;
      const dv = uvs[i * 2 + 1] - this.strikeV;
      const d2 = du * du + dv * dv;
      if (d2 < bestD2) {
        bestD2 = d2;
        bestV = i;
      }
    }
    this.strikeTargetPos.set(pos[bestV * 3], pos[bestV * 3 + 1], pos[bestV * 3 + 2]);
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
      if (!this.workshopMode && !this.dragState && !this.cameraTween) {
        this.orbitRadius = Math.max(0.85, sphere.radius * 2.55);
        this.updateCameraTransform();
      }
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
    this.scanProgress = 0.0;
    if (bundle.stringMaterial != null) {
      this.setStringAppearance(bundle.stringMaterial, bundle.stringGaugeMm ?? 0.65);
    }
    this.visualModels.fitToFemBounds(geo.boundingBox);
    this.syncDualMeshVisibility();
    this.updateStrikeTargetPosition();
    this.syncExciterVisibility();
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
    this.strikeU = u;
    this.strikeV = v;
    this.updateStrikeTargetPosition();
    this.bodyMaterial.uniforms.uStrikeUv.value.set(u, v);
    this.strikeFlash = 1.0;
    this.strikeAnimPhase = 1.0;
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
      const wasVis = this.bodyMesh.visible;
      this.bodyMesh.visible = true;
      const hits = this.raycaster.intersectObject(this.bodyMesh, false);
      this.bodyMesh.visible = wasVis;
      return hits.length > 0 ? hits[0] : null;
    };

    const hitTestOutlineScreen = (clientX: number, clientY: number): { index: number; theta: number; worldPos: THREE.Vector3 } | null => {
      if (!this.workshopMode || !this.workshopRadii) return null;
      const rect = canvas.getBoundingClientRect();
      const px = clientX - rect.left;
      const py = clientY - rect.top;
      const posAttr = this.outlineLine.geometry.getAttribute('position') as THREE.BufferAttribute;
      const tmp = new THREE.Vector3();
      let bestIdx = -1;
      let bestD2 = 22 * 22; // §3.2: 22px CSS capture radius
      for (let i = 0; i < OUTLINE_COUNT; i++) {
        tmp.set(posAttr.getX(i), posAttr.getY(i), posAttr.getZ(i));
        tmp.project(this.camera);
        const sx = (tmp.x * 0.5 + 0.5) * rect.width;
        const sy = (-tmp.y * 0.5 + 0.5) * rect.height;
        const d2 = (sx - px) * (sx - px) + (sy - py) * (sy - py);
        if (d2 <= bestD2) {
          bestD2 = d2;
          bestIdx = i;
        }
      }
      if (bestIdx < 0) return null;
      const wp = new THREE.Vector3(posAttr.getX(bestIdx), posAttr.getY(bestIdx), posAttr.getZ(bestIdx));
      return { index: bestIdx, theta: (Math.PI * 2 * bestIdx) / OUTLINE_COUNT, worldPos: wp };
    };

    const raycastXzPlane = (clientX: number, clientY: number): { theta: number; rNorm: number; point: THREE.Vector3 } | null => {
      const rect = canvas.getBoundingClientRect();
      this.pointer.x = ((clientX - rect.left) / rect.width) * 2 - 1;
      this.pointer.y = -((clientY - rect.top) / rect.height) * 2 + 1;
      this.raycaster.setFromCamera(this.pointer, this.camera);
      if (!this.raycaster.ray.intersectPlane(this.raycasterPlane, this.planeHit)) return null;
      const halfL = Math.max(0.06, this.workshopLengthM * 0.5);
      const rWorld = Math.hypot(this.planeHit.x, this.planeHit.z);
      const theta = normalizeTheta(Math.atan2(this.planeHit.x, -this.planeHit.z));
      return { theta, rNorm: rWorld / halfL, point: this.planeHit.clone() };
    };

    canvas.addEventListener('pointerdown', (ev) => {
      if (this.workshopMode && this.workshopRadii && (ev.button === 0 || ev.pointerType !== 'mouse')) {
        const outHit = hitTestOutlineScreen(ev.clientX, ev.clientY);
        const xz = raycastXzPlane(ev.clientX, ev.clientY);
        if (outHit && xz && this.workshopTool === 'clay') {
          this.savedOrbit = { yaw: this.orbitYaw, pitch: this.orbitPitch, radius: this.orbitRadius };
          this.animateCameraTo(0, 1.48, Math.max(this.orbitRadius, this.workshopLengthM * 1.45), 220);
          const dirX = Math.sin(outHit.theta);
          const dirZ = -Math.cos(outHit.theta);
          const startR = (xz.point.x * dirX + xz.point.z * dirZ) / Math.max(0.06, this.workshopLengthM * 0.5);
          this.dragState = {
            kind: 'clay',
            theta0: outHit.theta,
            startR,
            baseRadii: this.workshopRadii.slice(),
            currentRadii: this.workshopRadii.slice(),
            lastPenPt: { theta: outHit.theta, r: startR },
            lastEmitMs: performance.now()
          };
          this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'workshop' });
          canvas.style.cursor = 'grabbing';
          return;
        }
        if (this.workshopTool === 'pen' && xz && (outHit || xz.rNorm <= 1.28)) {
          this.savedOrbit = { yaw: this.orbitYaw, pitch: this.orbitPitch, radius: this.orbitRadius };
          this.animateCameraTo(0, 1.48, Math.max(this.orbitRadius, this.workshopLengthM * 1.45), 220);
          const rStart = Math.max(0.25, Math.min(1.0, xz.rNorm));
          const next = applyPenStroke(
            this.workshopRadii,
            { theta: xz.theta, r: rStart },
            { theta: xz.theta, r: rStart },
            this.workshopMirror
          );
          this.dragState = {
            kind: 'pen',
            theta0: xz.theta,
            startR: rStart,
            baseRadii: this.workshopRadii.slice(),
            currentRadii: next,
            lastPenPt: { theta: xz.theta, r: rStart },
            lastEmitMs: performance.now()
          };
          this.updateOutlineGeometry(next, false);
          this.penTrailLine.geometry.setFromPoints([new THREE.Vector3(xz.point.x, 0.012, xz.point.z)]);
          this.penTrailLine.visible = true;
          this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'workshop' });
          canvas.style.cursor = 'crosshair';
          return;
        }
      }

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
        if (this.workshopMode && this.onWorkshopStrikeCallback) {
          this.onWorkshopStrikeCallback(vId);
        }
        return;
      }

      this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'orbit' });
    });

    window.addEventListener('pointermove', (ev) => {
      const entry = this.activePointers.get(ev.pointerId);
      if (!entry) {
        if (this.workshopMode && this.workshopRadii && !this.dragState) {
          const hovered = hitTestOutlineScreen(ev.clientX, ev.clientY);
          this.hoveringOutline = Boolean(hovered);
          if (hovered) {
            this.hoverDot.position.copy(hovered.worldPos);
            this.hoverDot.visible = true;
            canvas.style.cursor = this.workshopTool === 'pen' ? 'crosshair' : 'grab';
          } else {
            this.hoverDot.visible = false;
            canvas.style.cursor = this.workshopTool === 'pen' ? 'crosshair' : 'default';
          }
        }
        return;
      }

      if (entry.mode === 'workshop' && this.dragState) {
        const xz = raycastXzPlane(ev.clientX, ev.clientY);
        if (!xz) return;
        const halfL = Math.max(0.06, this.workshopLengthM * 0.5);
        if (this.dragState.kind === 'clay') {
          const dirX = Math.sin(this.dragState.theta0);
          const dirZ = -Math.cos(this.dragState.theta0);
          const projR = (xz.point.x * dirX + xz.point.z * dirZ) / halfL;
          const delta = projR - this.dragState.startR;
          const res = applyClayDrag(
            this.dragState.baseRadii,
            this.dragState.theta0,
            delta,
            this.workshopSigma,
            this.workshopMirror
          );
          this.workshopHitLimit = res.hitLimit;
          this.dragState.currentRadii = res.clamped;
          this.updateOutlineGeometry(res.display, res.hitLimit);
          const now = performance.now();
          if (now - this.dragState.lastEmitMs >= 100 && this.onOutlineChangeCallback) {
            this.dragState.lastEmitMs = now;
            this.onOutlineChangeCallback(res.clamped.slice(), false);
          }
        } else {
          const rCur = Math.max(0.25, Math.min(1.0, xz.rNorm));
          const next = applyPenStroke(
            this.dragState.currentRadii,
            this.dragState.lastPenPt,
            { theta: xz.theta, r: rCur },
            this.workshopMirror
          );
          this.dragState.lastPenPt = { theta: xz.theta, r: rCur };
          this.dragState.currentRadii = next;
          this.updateOutlineGeometry(next, false);
          const trailAttr = this.penTrailLine.geometry.getAttribute('position') as THREE.BufferAttribute;
          const pts: THREE.Vector3[] = [];
          for (let i = 0; i < trailAttr.count; i++) {
            pts.push(new THREE.Vector3(trailAttr.getX(i), trailAttr.getY(i), trailAttr.getZ(i)));
          }
          pts.push(new THREE.Vector3(xz.point.x, 0.012, xz.point.z));
          this.penTrailLine.geometry.dispose();
          this.penTrailLine.geometry = new THREE.BufferGeometry().setFromPoints(pts);
          const now = performance.now();
          if (now - this.dragState.lastEmitMs >= 100 && this.onOutlineChangeCallback) {
            this.dragState.lastEmitMs = now;
            this.onOutlineChangeCallback(next.slice(), false);
          }
        }
        return;
      }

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
      if (entry?.mode === 'workshop' && this.dragState) {
        const ds = this.dragState;
        this.dragState = null;
        this.penTrailLine.visible = false;
        let finalRadii = ds.currentRadii;
        if (ds.kind === 'pen') {
          finalRadii = smoothOutline(finalRadii, this.workshopMirror, 2);
        }
        this.workshopRadii = finalRadii.slice();
        if (this.workshopHitLimit && !prefersReducedMotion()) {
          const displayArr: number[] = [];
          const posAttr = this.outlineLine.geometry.getAttribute('position') as THREE.BufferAttribute;
          const halfL = Math.max(0.06, this.workshopLengthM * 0.5);
          for (let i = 0; i < OUTLINE_COUNT; i++) {
            displayArr.push(Math.hypot(posAttr.getX(i), posAttr.getZ(i)) / halfL);
          }
          this.springTween = {
            startRadii: displayArr,
            targetRadii: finalRadii.slice(),
            startMs: performance.now(),
            durationMs: 200
          };
        } else {
          this.workshopHitLimit = false;
          this.updateOutlineGeometry(finalRadii, false);
        }
        if (this.savedOrbit) {
          const s = this.savedOrbit;
          this.savedOrbit = null;
          this.animateCameraTo(s.yaw, s.pitch, s.radius, 260);
        }
        canvas.style.cursor = this.workshopTool === 'pen' ? 'crosshair' : 'default';
        if (this.onOutlineChangeCallback) {
          this.onOutlineChangeCallback(finalRadii.slice(), true);
        }
      } else if (entry?.mode === 'bridge' && this.onBridgeMoveCallback) {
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
        if (this.workshopMode && this.hoveringOutline && this.workshopTool === 'clay' && !this.dragState) {
          this.workshopSigma = Math.max(0.12, Math.min(0.60, this.workshopSigma - Math.sign(ev.deltaY) * 0.03));
          if (this.onSigmaChangeCallback) this.onSigmaChangeCallback(this.workshopSigma);
          return;
        }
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
    const dt = Math.min(0.05, Math.max(0, t - this.lastAnimTime));
    this.lastAnimTime = t;
    this.scanProgress = Math.min(1.5, this.scanProgress + dt * 2.5);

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
    this.bodyMaterial.uniforms.uScanProgress.value = this.scanProgress;
    this.visualModels.applyAcousticEnergy(this.activeGlow, this.strikeFlash);

    if (this.stringLines) {
      const glow = Math.min(1, this.activeGlow * 0.9);
      const hueColor = this.stringBaseColor.clone().lerp(new THREE.Color(0x3df2ff), glow);
      this.stringMaterial.color.copy(hueColor);
      this.stringMaterial.opacity = 0.55 + 0.45 * Math.min(1, this.activeGlow + this.strikeFlash);
    }

    // Animate 3D Exciter rig (Hammer / Pluck Pick / Adjustable-Angle Bow / AirJet Streamlines)
    this.strikeAnimPhase = Math.max(0, this.strikeAnimPhase - dt * 4.5);
    if (this.hammerPivot.visible) {
      const impact = Math.sin(this.strikeAnimPhase * Math.PI);
      const restLift = 0.055;
      const yLift = restLift * (1.0 - impact) + 0.012;
      this.hammerPivot.position.set(this.strikeTargetPos.x, this.strikeTargetPos.y + yLift, this.strikeTargetPos.z);
      this.hammerPivot.rotation.z = -0.32 * (1.0 - impact);
    }
    if (this.pluckPickGroup.visible) {
      const sweep = Math.sin(this.strikeAnimPhase * Math.PI) * 0.032;
      this.pluckPickGroup.position.set(this.strikeTargetPos.x, this.strikeTargetPos.y + 0.022, this.strikeTargetPos.z + sweep - 0.01);
      this.pluckPickGroup.rotation.x = 0.35 * sweep * 12;
    }
    if (this.bowGroup.visible) {
      const rad = (this.bowAngleDeg * Math.PI) / 180;
      const strokeSpeed = 2.8 + this.activeGlow * 7.0;
      this.bowStrokePhase += dt * strokeSpeed;
      const strokeAmp = 0.015 + 0.065 * Math.min(1, this.activeGlow * 1.4 + (this.strikeFlash > 0.1 ? 0.5 : 0));
      const slide = Math.sin(this.bowStrokePhase) * strokeAmp;
      this.bowGroup.rotation.set(0, rad, 0);
      this.bowGroup.position.set(
        this.strikeTargetPos.x + Math.sin(rad) * slide,
        this.strikeTargetPos.y + 0.018,
        this.strikeTargetPos.z + Math.cos(rad) * slide
      );
      if (this.bowHairMesh) {
        const m = this.bowHairMesh.material as THREE.MeshStandardMaterial;
        m.emissive.setRGB(0.08 + 0.16 * this.activeGlow, 0.25 + 0.45 * this.activeGlow, 0.32 + 0.5 * this.activeGlow);
      }
    }
    if (this.airGroup.visible) {
      const flowSpeed = 3.2 + this.activeGlow * 10.0;
      const jetTilt = (this.exciterHardness - 0.5) * 0.45;
      this.airGroup.position.set(this.strikeTargetPos.x, this.strikeTargetPos.y + 0.012, this.strikeTargetPos.z);
      this.airGroup.rotation.z = jetTilt;
      this.airStreams.forEach((s, idx) => {
        const phase = (t * flowSpeed + idx * 0.42) % 1.0;
        s.position.x = -0.05 + phase * 0.12;
        const m = s.material as THREE.MeshBasicMaterial;
        m.opacity = (0.18 + 0.72 * Math.min(1, this.activeGlow + this.strikeFlash)) * Math.sin(phase * Math.PI);
      });
    }

    if (this.strikeMarker.visible) {
      const mat = this.strikeMarker.material as THREE.MeshBasicMaterial;
      mat.opacity = 0.25 + 0.75 * this.strikeFlash;
      const s = 1.0 + (1.0 - this.strikeFlash) * 1.4;
      this.strikeMarker.scale.set(s, s, s);
    }

    if (this.cameraTween) {
      const tw = this.cameraTween;
      const rawT = Math.min(1, (performance.now() - tw.startMs) / Math.max(1, tw.durationMs));
      const ease = 1 - Math.pow(1 - rawT, 3);
      this.orbitYaw = tw.startYaw + (tw.targetYaw - tw.startYaw) * ease;
      this.orbitPitch = tw.startPitch + (tw.targetPitch - tw.startPitch) * ease;
      this.orbitRadius = tw.startRadius + (tw.targetRadius - tw.startRadius) * ease;
      this.updateCameraTransform();
      if (rawT >= 1) this.cameraTween = null;
    }

    if (this.springTween) {
      const sp = this.springTween;
      const rawT = Math.min(1, (performance.now() - sp.startMs) / Math.max(1, sp.durationMs));
      const ease = 1 - Math.pow(1 - rawT, 3);
      const interp = sp.startRadii.map((v, i) => v + (sp.targetRadii[i] - v) * ease);
      this.updateOutlineGeometry(interp, rawT < 1);
      if (rawT >= 1) {
        this.springTween = null;
        this.workshopHitLimit = false;
        this.updateOutlineGeometry(sp.targetRadii, false);
      }
    }

    if (this.solveRingMesh.visible) {
      this.solveRingMesh.rotation.y += dt * 4.5;
    }

    this.renderer.render(this.scene, this.camera);
  };
}
