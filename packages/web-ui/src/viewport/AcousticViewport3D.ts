import * as THREE from 'three';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';
import { SolvedMeshBundle, VisualTelemetryFrame } from '../protocol/BridgeProtocol';
import {
  OUTLINE_COUNT,
  applyClayDrag,
  applyPenStroke,
  normalizeTheta,
  smoothOutline
} from '../workshop/OutlineMath';
import { prefersReducedMotion } from '../ui/motion';
import {
  buildBridgeMesh,
  buildCondenserMicMesh,
  buildDisplayBodyGeometry,
  buildRadiationLobeMesh,
  buildRibMesh,
  buildStringMesh,
  createStringShaderMaterial,
  loadCondenserMicModel
} from './BodyGeometryBuilder';
import { BodyMaterialUniforms, BodyVisMode, createBodyPbrMaterials } from './BodyMaterial';

export type CameraPreset = 'iso' | 'top' | 'side';

export class AcousticViewport3D {
  private container: HTMLElement;
  private renderer: THREE.WebGLRenderer;
  private scene: THREE.Scene;
  private camera: THREE.PerspectiveCamera;
  private raycaster = new THREE.Raycaster();
  private pointer = new THREE.Vector2();

  private instrumentGroup = new THREE.Group();
  private bodyMesh: THREE.Mesh | null = null;
  private bodyMaterial: THREE.MeshPhysicalMaterial;
  private bodyDepthMaterial: THREE.MeshDepthMaterial;
  private bodyUniforms: BodyMaterialUniforms;
  private ribMesh: THREE.InstancedMesh | null = null;
  private stringMesh: THREE.Mesh | null = null;
  private stringShaderMaterial: THREE.ShaderMaterial;
  private exciterGroup = new THREE.Group();
  private roomBoxLines: THREE.LineSegments | null = null;
  private roomBoxMaterial: THREE.LineBasicMaterial;
  private floorGrid: THREE.GridHelper;
  private shadowFloor: THREE.Mesh;
  private keyLight: THREE.DirectionalLight;

  private strikeMarker: THREE.Mesh;
  private bridgeMarker: THREE.Group;
  private bridgeMeshBodyType = -1;
  private baseBridgePos = new THREE.Vector3();
  private micLeftMarker: THREE.Group;
  private micRightMarker: THREE.Group;
  private radiationGroup: THREE.Group;
  private radiationUniforms: { uTime: { value: number }; uEnergy: { value: number } };
  private radiationVisible = false;

  // Physical grounding cradle & hand-contact damping visuals
  private supportStandGroup = new THREE.Group();
  private handGripMeshes: THREE.Mesh[] = [];
  private handDampingAmount = 0;
  private lastBodyType = 0;
  private lastBoundary = 0;
  private lastBodyBox: THREE.Box3 | null = null;

  // 3D Exciter rig meshes
  private hammerPivot = new THREE.Group();
  private hammerHeadMat: THREE.MeshStandardMaterial | null = null;
  private pluckPickGroup = new THREE.Group();
  private bowGroup = new THREE.Group();
  private bowHairMesh: THREE.Mesh | null = null;
  private airGroup = new THREE.Group();
  private airStreams: THREE.Mesh[] = [];
  private exciterType = 0;
  private exciterHardness = 0.6;
  private strikeAngleDeg = 12;
  private strikeAzimuthDeg = 0;
  private strikeU = 0.46;
  private strikeV = 0.48;
  private strikeTargetPos = new THREE.Vector3(0, 0.01, 0);
  private strikeAnimPhase = 0;
  private bowStrokePhase = 0;
  private stringBaseColor = new THREE.Color(0x92ecff);

  private visMode: BodyVisMode = 'material';
  private lastNonXrayMode: BodyVisMode = 'material';

  private currentBundle: SolvedMeshBundle | null = null;
  private bodyTriIndices: Uint32Array | null = null;
  private vertexSourceMap: Uint32Array | null = null;
  private modeFreqs: Float32Array = new Float32Array(0);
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

  // Damped orbit & multi-touch state
  private orbitYaw = 0.42;
  private orbitPitch = 0.56;
  private orbitRadius = 1.65;
  private targetYaw = 0.42;
  private targetPitch = 0.56;
  private targetRadius = 1.65;
  private orbitTarget = new THREE.Vector3(0, 0, 0);
  private targetLookAt = new THREE.Vector3(0, 0, 0);
  private activePointers = new Map<number, { x: number; y: number; mode: 'orbit' | 'bridge' | 'strike' | 'workshop' | 'aim' }>();
  private lastPinchDist: number | null = null;

  private onStrikeCallback: ((vertexId: number, u: number, v: number, velocity: number) => void) | null = null;
  private onBridgeMoveCallback: ((u: number, v: number) => void) | null = null;
  private onOutlineChangeCallback: ((radii: number[], committed: boolean) => void) | null = null;
  private onWorkshopStrikeCallback: ((vertexId: number) => void) | null = null;
  private onSigmaChangeCallback: ((sigma: number) => void) | null = null;
  private onCameraPresetChangeCallback: ((preset: CameraPreset | null) => void) | null = null;
  private onExciterDirectionChangeCallback: ((azimuthDeg: number, tiltDeg: number) => void) | null = null;
  private onHoverModeCouplingCallback: ((weights: Float32Array | null) => void) | null = null;
  private hoverWeightsBuf = new Float32Array(16);
  private wasHoveringBody = false;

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
    this.renderer.setSize(container.clientWidth, Math.max(container.clientHeight, 1));
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1.06;
    this.renderer.domElement.id = 'ff-three-canvas';
    container.appendChild(this.renderer.domElement);

    this.scene = new THREE.Scene();
    const pmrem = new THREE.PMREMGenerator(this.renderer);
    this.scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
    this.scene.environmentIntensity = 0.78;
    pmrem.dispose();

    this.camera = new THREE.PerspectiveCamera(42, container.clientWidth / Math.max(container.clientHeight, 1), 0.02, 40);
    this.updateCameraTransform();

    // Calibrated studio floor grid + real soft-shadow receiver plane
    this.floorGrid = new THREE.GridHelper(3.6, 26, 0x1c6b7a, 0x111a2b);
    this.floorGrid.position.y = -0.26;
    (this.floorGrid.material as THREE.Material).transparent = true;
    (this.floorGrid.material as THREE.Material).opacity = 0.28;
    this.scene.add(this.floorGrid);

    const floorGeo = new THREE.PlaneGeometry(6.0, 6.0);
    floorGeo.rotateX(-Math.PI / 2);
    this.shadowFloor = new THREE.Mesh(
      floorGeo,
      new THREE.ShadowMaterial({ color: 0x02050a, opacity: 0.46 })
    );
    this.shadowFloor.position.y = -0.258;
    this.shadowFloor.receiveShadow = true;
    this.scene.add(this.shadowFloor);

    this.scene.add(this.instrumentGroup);

    // Three-point studio lighting + shadow-casting key light
    const hemi = new THREE.HemisphereLight(0xd9ecff, 0x101828, 1.05);
    this.keyLight = new THREE.DirectionalLight(0xfff4e2, 2.05);
    this.keyLight.position.set(1.4, 2.1, 1.1);
    this.keyLight.castShadow = true;
    this.keyLight.shadow.mapSize.set(1024, 1024);
    this.keyLight.shadow.camera.near = 0.1;
    this.keyLight.shadow.camera.far = 8.0;
    this.keyLight.shadow.camera.left = -0.8;
    this.keyLight.shadow.camera.right = 0.8;
    this.keyLight.shadow.camera.top = 0.8;
    this.keyLight.shadow.camera.bottom = -0.8;
    this.keyLight.shadow.bias = -0.0005;
    this.keyLight.shadow.normalBias = 0.014;
    this.scene.add(this.keyLight.target);

    const fillLight = new THREE.DirectionalLight(0x4be8ff, 0.78);
    fillLight.position.set(-2.0, 1.1, 1.4);

    const rimLight = new THREE.DirectionalLight(0x6ae7ff, 0.65);
    rimLight.position.set(-1.3, 1.4, -1.9);

    this.scene.add(hemi, this.keyLight, fillLight, rimLight);

    this.roomBoxMaterial = new THREE.LineBasicMaterial({
      color: 0x3df2ff,
      transparent: true,
      opacity: 0.22
    });
    this.setRoomConfig(2, 1.0, 0.28);

    this.instrumentGroup.add(this.exciterGroup);
    this.buildExciterRig();

    const pbr = createBodyPbrMaterials();
    this.bodyMaterial = pbr.material;
    this.bodyDepthMaterial = pbr.depthMaterial;
    this.bodyUniforms = pbr.uniforms;

    this.stringShaderMaterial = createStringShaderMaterial();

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

    const markerGeo = new THREE.RingGeometry(0.014, 0.024, 24);
    markerGeo.rotateX(-Math.PI / 2);
    this.strikeMarker = new THREE.Mesh(
      markerGeo,
      new THREE.MeshBasicMaterial({ color: 0x3df2ff, side: THREE.DoubleSide, transparent: true, opacity: 0.9 })
    );
    this.strikeMarker.visible = false;
    this.instrumentGroup.add(this.strikeMarker);

    this.bridgeMarker = buildBridgeMesh();
    this.bridgeMarker.visible = false;
    this.instrumentGroup.add(this.bridgeMarker);

    this.micLeftMarker = buildCondenserMicMesh(0x3df2ff);
    this.micRightMarker = buildCondenserMicMesh(0xf4b860);
    this.micLeftMarker.visible = false;
    this.micRightMarker.visible = false;
    this.scene.add(this.micLeftMarker, this.micRightMarker);
    this.updateMicMarkers();

    void loadCondenserMicModel().then((template) => {
      if (!template) return;
      const attachGlb = (targetGroup: THREE.Group, accentHex: number) => {
        targetGroup.clear();
        targetGroup.add(template.clone(true));
        const ring = new THREE.Mesh(
          new THREE.TorusGeometry(0.024, 0.0018, 8, 28),
          new THREE.MeshBasicMaterial({
            color: accentHex,
            transparent: true,
            opacity: 0.55,
            depthWrite: false
          })
        );
        ring.position.set(0, 0, -0.02);
        targetGroup.add(ring);
      };
      attachGlb(this.micLeftMarker, 0x3df2ff);
      attachGlb(this.micRightMarker, 0xf4b860);
      this.updateMicMarkers();
    });

    const radLobe = buildRadiationLobeMesh();
    this.radiationGroup = radLobe.group;
    this.radiationUniforms = radLobe.uniforms;
    this.radiationGroup.visible = false;
    this.scene.add(this.radiationGroup);

    this.scene.add(this.supportStandGroup);

    this.bindEvents();
    this.animate();
  }

  onStrike(cb: (vertexId: number, u: number, v: number, velocity: number) => void): void {
    this.onStrikeCallback = cb;
  }

  onBridgeMove(cb: (u: number, v: number) => void): void {
    this.onBridgeMoveCallback = cb;
  }

  setHandDamping(amount: number): void {
    this.handDampingAmount = Math.max(0, Math.min(1, Number.isFinite(amount) ? amount : 0));
    if (this.lastBodyBox) {
      this.rebuildSupportCradle(this.lastBodyBox, this.lastBodyType, this.lastBoundary);
    }
  }

  setBoundary(boundary: number): void {
    this.lastBoundary = boundary;
    if (this.lastBodyBox) {
      this.rebuildSupportCradle(this.lastBodyBox, this.lastBodyType, this.lastBoundary);
    }
  }

  setBridgeEditMode(enabled: boolean): void {
    this.bridgeEditMode = enabled;
  }

  private clampBridgeUvForBody(u: number, v: number): [number, number] {
    if (this.lastBodyType === 8) {
      return [Math.max(0.18, Math.min(0.78, u)), Math.max(0.20, Math.min(0.80, v))];
    }
    if (this.lastBodyType === 7) {
      return [Math.max(0.15, Math.min(0.78, u)), Math.max(0.20, Math.min(0.80, v))];
    }
    return [Math.max(0.10, Math.min(0.90, u)), Math.max(0.10, Math.min(0.90, v))];
  }

  setBridgeUv(u: number, v: number, visible: boolean): void {
    const [cu, cv] = this.clampBridgeUvForBody(u, v);
    this.bridgeU = cu;
    this.bridgeV = cv;
    this.bridgeVisible = visible;
    this.updateBridgeMarkerPosition();
    this.updateVisualStringsToBridge();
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

  setShowRadiation(visible: boolean): void {
    this.radiationVisible = visible;
    this.radiationGroup.visible = visible && Boolean(this.currentBundle);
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

  onCameraPresetChange(cb: (preset: CameraPreset | null) => void): void {
    this.onCameraPresetChangeCallback = cb;
  }

  onExciterDirectionChange(cb: (azimuthDeg: number, tiltDeg: number) => void): void {
    this.onExciterDirectionChangeCallback = cb;
  }

  onHoverModeCoupling(cb: (weights: Float32Array | null) => void): void {
    this.onHoverModeCouplingCallback = cb;
  }

  setWorkshopMode(active: boolean): void {
    this.workshopMode = active;
    this.bodyUniforms.uWorkshopHeat.value = active ? 1.0 : 0.0;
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
    }
    this.syncBodyVisibility();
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
    const targetR = radius ?? this.targetRadius;
    this.targetYaw = yaw;
    this.targetPitch = pitch;
    this.targetRadius = targetR;
    if (prefersReducedMotion() || durationMs <= 0) {
      this.cameraTween = null;
      this.orbitYaw = yaw;
      this.orbitPitch = pitch;
      this.orbitRadius = targetR;
      this.orbitTarget.copy(this.targetLookAt);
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

  setCameraPreset(preset: CameraPreset): void {
    const defaultR = Math.max(0.85, this.meshSpan * 1.82);
    if (preset === 'top') {
      this.animateCameraTo(0.0, 1.44, defaultR * 1.04, 240);
    } else if (preset === 'side') {
      this.animateCameraTo(Math.PI * 0.5, 0.14, defaultR * 1.02, 240);
    } else {
      this.animateCameraTo(0.42, 0.56, defaultR, 240);
    }
    this.onCameraPresetChangeCallback?.(preset);
  }

  resetCameraView(): void {
    this.setCameraPreset('iso');
  }

  private syncBodyVisibility(): void {
    if (this.bodyMesh) this.bodyMesh.visible = true;
    this.bodyMaterial.wireframe = this.visMode === 'xray';
    if (this.ribMesh) this.ribMesh.visible = true;
    if (this.stringMesh) this.stringMesh.visible = true;
  }

  setVisMode(mode: BodyVisMode): void {
    this.visMode = mode;
    if (mode !== 'xray') {
      this.lastNonXrayMode = mode;
    }
    const modeIdx = mode === 'material' ? 0 : mode === 'heatmap' ? 1 : mode === 'chladni' ? 2 : 3;
    this.bodyUniforms.uVisMode.value = modeIdx;
    this.syncBodyVisibility();
  }

  setXRayMode(enabled: boolean): void {
    this.setVisMode(enabled ? 'xray' : this.lastNonXrayMode);
  }

  setRoomConfig(roomType: number, roomSize: number, roomMix: number, roomDecay = 0.45): void {
    if (this.roomBoxLines) {
      this.scene.remove(this.roomBoxLines);
      this.roomBoxLines.geometry.dispose();
      this.roomBoxLines = null;
    }
    if (roomType <= 0) return;

    const palette: Record<number, number> = {
      5: 0x5eead4, // Foam / Absorptive
      1: 0xf4b860, // Wood
      3: 0xf4b860, // Wood / Hall
      2: 0x3df2ff, // Studio
      7: 0x93b4d8, // Concrete
      4: 0xc4e8ff, // Stone
      6: 0xc4e8ff  // Ceramic Tile
    };
    const rSize = Math.max(0.5, Math.min(2.0, Number.isFinite(roomSize) ? roomSize : 1.0));
    const rDecay = Math.max(0.0, Math.min(1.0, Number.isFinite(roomDecay) ? roomDecay : 0.45));
    const sizeNorm = Math.max(0, Math.min(1, (rSize - 0.5) / 1.5));

    // Visual room wireframe scaled around the studio stage
    const w = 1.9 + sizeNorm * 5.2;
    const d = w * (0.76 + 0.14 * rDecay);
    const h = 1.45 + (w * 0.34) * (0.55 + 0.90 * rDecay);

    const box = new THREE.BoxGeometry(w, h, d);
    const edges = new THREE.EdgesGeometry(box);
    box.dispose();
    this.roomBoxMaterial.color.setHex(palette[Math.round(roomType)] ?? 0x3df2ff);
    this.roomBoxMaterial.opacity = Math.max(0.10, Math.min(0.46, 0.12 + roomMix * 0.24 + rDecay * 0.10));
    this.roomBoxLines = new THREE.LineSegments(edges, this.roomBoxMaterial);
    this.roomBoxLines.position.set(0, this.floorGrid.position.y + h * 0.5, 0);
    this.scene.add(this.roomBoxLines);
  }

  setStringAppearance(materialId: number, _gaugeMm: number): void {
    const palette: Record<number, number> = {
      0: 0x92ecff,
      1: 0xdbe9f6,
      2: 0xf4b860,
      3: 0xe6d4aa,
      4: 0xb7d0e8
    };
    this.stringBaseColor.setHex(palette[materialId] ?? 0x92ecff);
    (this.stringShaderMaterial.uniforms.uBaseColor.value as THREE.Color).copy(this.stringBaseColor);
  }

  setExciterVisual(
    excitation: number,
    hardness: number,
    _bowAngleDeg: number,
    strikeU: number,
    strikeV: number,
    strikeAngleDeg = 12,
    strikeAzimuthDeg = 0
  ): void {
    this.exciterType = excitation;
    this.exciterHardness = Math.max(0, Math.min(1, hardness));
    this.strikeAngleDeg = Math.max(0, Math.min(85, strikeAngleDeg));
    this.strikeAzimuthDeg = ((Number.isFinite(strikeAzimuthDeg) ? strikeAzimuthDeg : 0) % 360 + 360) % 360;
    this.strikeU = Math.max(0.05, Math.min(0.95, strikeU));
    this.strikeV = Math.max(0.05, Math.min(0.95, strikeV));
    if (this.hammerHeadMat) {
      // Soft felt mallet (warm ivory) -> bright steel hammer as hardness increases
      const felt = new THREE.Color(0xe6dcc8);
      const amber = new THREE.Color(0xf4b860);
      const steel = new THREE.Color(0xc5d8eb);
      if (this.exciterHardness < 0.5) {
        this.hammerHeadMat.color.copy(felt).lerp(amber, this.exciterHardness * 2.0);
        this.hammerHeadMat.metalness = 0.06;
        this.hammerHeadMat.roughness = 0.72 - this.exciterHardness * 0.4;
      } else {
        this.hammerHeadMat.color.copy(amber).lerp(steel, (this.exciterHardness - 0.5) * 2.0);
        this.hammerHeadMat.metalness = 0.15 + (this.exciterHardness - 0.5) * 1.4;
        this.hammerHeadMat.roughness = 0.35 - (this.exciterHardness - 0.5) * 0.25;
      }
    }
    this.updateStrikeTargetPosition();
    this.syncExciterVisibility();
  }

  triggerExciterStrike(): void {
    this.strikeAnimPhase = 1.0;
  }

  private buildExciterRig(): void {
    // 1. Hammer / Mallet with flanged head + tapered shaft + pommel
    this.hammerHeadMat = new THREE.MeshStandardMaterial({ color: 0xf4b860, roughness: 0.42, metalness: 0.25 });
    const malletHead = new THREE.Mesh(new THREE.SphereGeometry(0.017, 18, 14), this.hammerHeadMat);
    malletHead.castShadow = true;
    const malletCollar = new THREE.Mesh(
      new THREE.CylinderGeometry(0.0055, 0.006, 0.012, 12),
      new THREE.MeshStandardMaterial({ color: 0x9aaec4, roughness: 0.28, metalness: 0.8 })
    );
    malletCollar.rotation.z = Math.PI / 2;
    malletCollar.position.set(0.016, 0, 0);
    const malletShaft = new THREE.Mesh(
      new THREE.CylinderGeometry(0.0030, 0.0044, 0.20, 12),
      new THREE.MeshStandardMaterial({ color: 0x3b281c, roughness: 0.58 })
    );
    malletShaft.rotation.z = Math.PI / 2;
    malletShaft.position.set(0.116, 0, 0);
    malletShaft.castShadow = true;
    this.hammerPivot.add(malletHead, malletCollar, malletShaft);
    this.exciterGroup.add(this.hammerPivot);

    // 2. Pluck Pick (beveled cyan-amber plectrum)
    const pickGeo = new THREE.ConeGeometry(0.014, 0.024, 3);
    pickGeo.rotateX(Math.PI);
    const pickMat = new THREE.MeshStandardMaterial({
      color: 0x3df2ff,
      emissive: 0x0b4c5c,
      roughness: 0.28,
      metalness: 0.14
    });
    const pickMesh = new THREE.Mesh(pickGeo, pickMat);
    pickMesh.castShadow = true;
    this.pluckPickGroup.add(pickMesh);
    this.exciterGroup.add(this.pluckPickGroup);

    // 3. Bowed Stick + Tip + Frog + Horsehair Ribbon
    const bowLen = 0.42;
    const stick = new THREE.Mesh(
      new THREE.CylinderGeometry(0.0026, 0.0038, bowLen, 10),
      new THREE.MeshStandardMaterial({ color: 0x6b321d, roughness: 0.44, metalness: 0.1 })
    );
    stick.rotation.x = Math.PI / 2;
    stick.position.y = 0.016;
    stick.castShadow = true;
    const hair = new THREE.Mesh(
      new THREE.BoxGeometry(0.007, 0.002, bowLen * 0.92),
      new THREE.MeshStandardMaterial({ color: 0xf0ead8, emissive: 0x16222c, roughness: 0.72 })
    );
    hair.position.y = 0.002;
    const frog = new THREE.Mesh(
      new THREE.BoxGeometry(0.009, 0.014, 0.032),
      new THREE.MeshStandardMaterial({ color: 0x171b22, roughness: 0.38, metalness: 0.25 })
    );
    frog.position.set(0, 0.009, bowLen * 0.44);
    const tip = new THREE.Mesh(
      new THREE.BoxGeometry(0.005, 0.012, 0.016),
      new THREE.MeshStandardMaterial({ color: 0xdfd8c8, roughness: 0.35 })
    );
    tip.position.set(0, 0.011, -bowLen * 0.46);
    this.bowHairMesh = hair;
    this.bowGroup.add(stick, hair, frog, tip);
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

  private rebuildSupportCradle(box: THREE.Box3, bodyType: number, boundary = this.lastBoundary): void {
    while (this.supportStandGroup.children.length > 0) {
      const ch = this.supportStandGroup.children[0] as THREE.Mesh;
      this.supportStandGroup.remove(ch);
      if (ch.geometry) ch.geometry.dispose();
      if (ch.material && !Array.isArray(ch.material)) ch.material.dispose();
    }
    this.handGripMeshes = [];

    const floorY = this.floorGrid.position.y;
    const minY = box.min.y;
    const size = new THREE.Vector3();
    const center = new THREE.Vector3();
    box.getSize(size);
    box.getCenter(center);

    const standMat = new THREE.MeshStandardMaterial({
      color: 0x18212d,
      roughness: 0.45,
      metalness: 0.65
    });
    const feltMat = new THREE.MeshStandardMaterial({
      color: 0x2a2420,
      roughness: 0.92,
      metalness: 0.04
    });
    const ironClampMat = new THREE.MeshStandardMaterial({
      color: 0x262b34,
      roughness: 0.72,
      metalness: 0.38
    });
    const gripOpacity = Math.max(0.0, Math.min(0.85, this.handDampingAmount * 0.85));

    // Helper: slender studio cradle post between floorY and supportY
    const addPost = (px: number, pyTop: number, pz: number, cupRadius: number, cupAxisZ = false) => {
      const postH = Math.max(0.012, pyTop - floorY);
      const baseFoot = new THREE.Mesh(new THREE.CylinderGeometry(cupRadius * 1.4, cupRadius * 1.8, 0.008, 20), standMat.clone());
      baseFoot.position.set(px, floorY + 0.004, pz);
      baseFoot.receiveShadow = true;
      this.supportStandGroup.add(baseFoot);

      const stem = new THREE.Mesh(new THREE.CylinderGeometry(0.0038, 0.0048, postH, 12), standMat.clone());
      stem.position.set(px, floorY + postH * 0.5, pz);
      stem.castShadow = true;
      this.supportStandGroup.add(stem);

      const cupGeo = new THREE.TorusGeometry(cupRadius, 0.0038, 10, 20, Math.PI);
      const cup = new THREE.Mesh(cupGeo, feltMat.clone());
      cup.rotation.z = Math.PI;
      if (cupAxisZ) cup.rotation.y = Math.PI / 2;
      cup.position.set(px, pyTop + cupRadius * 0.45, pz);
      this.supportStandGroup.add(cup);
    };

    // FreeFree (2): completely free-floating without external clamps, stands, or pads
    if (boundary !== 2) {
      if (bodyType === 6) {
        // TubularBore: Twin studio cradle stands
        const spanX = Math.max(0.18, size.x * 0.30);
        const rTube = Math.max(0.012, Math.min(0.028, size.y * 0.52));
        addPost(center.x - spanX, minY, center.z, rTube * 1.15, true);
        addPost(center.x + spanX, minY, center.z, rTube * 1.15, true);
      } else if (bodyType === 2 && (boundary === 3 || boundary === 0 || boundary === 1)) {
        // ArchMarimbaBar: nodal cord rails at +-27.5% for MarimbaNodes (3) or end supports for ClampedRim
        const spanX = Math.max(0.10, size.x * (boundary === 3 ? 0.275 : 0.46));
        const padW = Math.max(0.025, size.z * 0.9);
        for (const sx of [-spanX, spanX]) {
          const postH = Math.max(0.014, minY - floorY);
          const leg = new THREE.Mesh(new THREE.CylinderGeometry(0.004, 0.005, postH, 10), standMat.clone());
          leg.position.set(center.x + sx, floorY + postH * 0.5, center.z);
          const rail = new THREE.Mesh(new THREE.BoxGeometry(0.009, 0.006, padW), feltMat.clone());
          rail.position.set(center.x + sx, minY - 0.003, center.z);
          this.supportStandGroup.add(leg, rail);
        }
      } else if ((bodyType === 0 || bodyType === 3 || bodyType === 9) && (boundary === 0 || boundary === 1)) {
        // Flat plates / soundboards / outline shells with ClampedRim (0) or PinnedEdges (1)
        const rimThick = boundary === 0 ? 0.010 : 0.0045;
        const rimH = Math.max(0.010, size.y + 0.006);
        const railN = new THREE.Mesh(new THREE.BoxGeometry(size.x + rimThick * 2, rimH, rimThick), ironClampMat.clone());
        railN.position.set(center.x, center.y, box.min.z - rimThick * 0.4);
        const railS = new THREE.Mesh(new THREE.BoxGeometry(size.x + rimThick * 2, rimH, rimThick), ironClampMat.clone());
        railS.position.set(center.x, center.y, box.max.z + rimThick * 0.4);
        const railW = new THREE.Mesh(new THREE.BoxGeometry(rimThick, rimH, size.z), ironClampMat.clone());
        railW.position.set(box.min.x - rimThick * 0.4, center.y, center.z);
        const railE = new THREE.Mesh(new THREE.BoxGeometry(rimThick, rimH, size.z), ironClampMat.clone());
        railE.position.set(box.max.x + rimThick * 0.4, center.y, center.z);
        this.supportStandGroup.add(railN, railS, railW, railE);
      } else if ((bodyType === 1 || bodyType === 10) && boundary === 4) {
        const isTallHungBell = bodyType === 1 && size.y >= Math.max(size.x, size.z) * 0.92;
        if (isTallHungBell) {
          // Crown suspension yoke at box.max.y
          const yoke = new THREE.Mesh(
            new THREE.TorusGeometry(Math.max(0.018, size.x * 0.09), 0.0045, 10, 24),
            standMat.clone()
          );
          yoke.position.set(center.x, box.max.y + 0.012, center.z);
          const rod = new THREE.Mesh(new THREE.CylinderGeometry(0.004, 0.004, 0.045, 12), standMat.clone());
          rod.position.set(center.x, box.max.y + 0.036, center.z);
          this.supportStandGroup.add(yoke, rod);
        } else {
          // Singing Bowl / Lathe vessel: cushioned felt ring resting on floor below vessel
          const padR = Math.max(0.045, Math.min(0.14, Math.min(size.x, size.z) * 0.34));
          const pad = new THREE.Mesh(new THREE.CylinderGeometry(padR, padR * 1.08, 0.012, 32), feltMat.clone());
          pad.position.set(center.x, floorY + 0.006, center.z);
          pad.receiveShadow = true;
          this.supportStandGroup.add(pad);
          if (minY - floorY > 0.022) {
            const stemH = minY - floorY - 0.012;
            const post = new THREE.Mesh(new THREE.CylinderGeometry(0.005, 0.007, stemH, 14), standMat.clone());
            post.position.set(center.x, floorY + 0.012 + stemH * 0.5, center.z);
            this.supportStandGroup.add(post);
          }
        }
      }
    }

    // Hand-contact damping cues remain visible whenever active regardless of boundary
    if (bodyType === 6) {
      const rTube = Math.max(0.012, Math.min(0.028, size.y * 0.52));
      const gripOffsets = [-0.10 * size.x, 0.14 * size.x];
      for (const gx of gripOffsets) {
        const cuff = new THREE.Mesh(
          new THREE.TorusGeometry(rTube * 1.08, 0.0032, 10, 24),
          new THREE.MeshBasicMaterial({
            color: 0xf4b860,
            transparent: true,
            opacity: Math.max(0.18, gripOpacity),
            depthWrite: false
          })
        );
        cuff.rotation.y = Math.PI / 2;
        cuff.position.set(center.x + gx, center.y, center.z);
        this.handGripMeshes.push(cuff);
        this.supportStandGroup.add(cuff);
      }
    }

    // Subtle warm amber contact-damping indicator ring when user applies Hand / Grip Mute on any body
    if (this.handDampingAmount > 0.04 && bodyType !== 6) {
      const ringR = Math.max(0.022, Math.min(0.11, Math.min(size.x, size.z) * 0.16));
      const padRing = new THREE.Mesh(
        new THREE.RingGeometry(ringR * 0.78, ringR, 32),
        new THREE.MeshBasicMaterial({
          color: 0xf4b860,
          transparent: true,
          opacity: gripOpacity * 0.72,
          side: THREE.DoubleSide,
          depthWrite: false
        })
      );
      padRing.rotation.x = -Math.PI / 2;
      padRing.position.set(center.x, box.max.y + 0.004, box.min.z + size.z * 0.08);
      this.supportStandGroup.add(padRing);
    }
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
    this.micLeftMarker.lookAt(this.meshCenter);

    this.micRightMarker.position.set(
      this.meshCenter.x + dist * Math.sin(rad),
      this.meshCenter.y + yOff,
      this.meshCenter.z + dist * Math.cos(rad)
    );
    this.micRightMarker.lookAt(this.meshCenter);
  }

  private updateBridgeMarkerPosition(): void {
    if (!this.bridgeVisible || !this.currentBundle || this.currentBundle.vertexCount === 0) {
      this.bridgeMarker.visible = false;
      return;
    }
    const [cu, cv] = this.clampBridgeUvForBody(this.bridgeU, this.bridgeV);
    const uvs = this.currentBundle.uvs;
    const pos = this.currentBundle.positions;
    const normals = this.currentBundle.normals;
    let bestTopV = -1;
    let bestTopD2 = 1e9;
    let bestAnyV = 0;
    let bestAnyD2 = 1e9;
    for (let i = 0; i < this.currentBundle.vertexCount; i++) {
      const du = uvs[i * 2] - cu;
      const dv = uvs[i * 2 + 1] - cv;
      const d2 = du * du + dv * dv;
      if (d2 < bestAnyD2) {
        bestAnyD2 = d2;
        bestAnyV = i;
      }
      if (normals[i * 3 + 1] > 0.12 && d2 < bestTopD2) {
        bestTopD2 = d2;
        bestTopV = i;
      }
    }
    const chosen = bestTopV >= 0 ? bestTopV : bestAnyV;
    const yLift = this.lastBodyType === 8 ? 0.004 : 0.009;
    this.bridgeMarker.position.set(pos[chosen * 3], pos[chosen * 3 + 1] + yLift, pos[chosen * 3 + 2]);
    this.bridgeMarker.visible = true;
  }

  private updateVisualStringsToBridge(): void {
    if (!this.currentBundle || !this.currentBundle.stringSegments || this.currentBundle.stringSegments.length < 6) {
      return;
    }
    const dx = this.bridgeMarker.position.x - this.baseBridgePos.x;
    const dy = this.bridgeMarker.position.y - this.baseBridgePos.y;
    const dz = this.bridgeMarker.position.z - this.baseBridgePos.z;
    if (dx * dx + dy * dy + dz * dz < 1e-8) return;

    const src = this.currentBundle.stringSegments;
    const moved = new Float32Array(src.length);
    moved.set(src);
    const bridgeBand = Math.max(0.05, this.meshSpan * 0.11);
    const segCount = Math.floor(src.length / 6);
    for (let s = 0; s < segCount; s++) {
      const o = s * 6;
      const d0 = Math.abs(src[o] - this.baseBridgePos.x);
      const d1 = Math.abs(src[o + 3] - this.baseBridgePos.x);
      if (d0 <= bridgeBand && d0 <= d1 + 0.015) {
        moved[o] += dx;
        moved[o + 1] += dy;
        moved[o + 2] += dz;
      }
      if (d1 <= bridgeBand && d1 <= d0 + 0.015) {
        moved[o + 3] += dx;
        moved[o + 4] += dy;
        moved[o + 5] += dz;
      }
    }

    if (this.stringMesh) {
      this.instrumentGroup.remove(this.stringMesh);
      this.stringMesh.geometry.dispose();
      this.stringMesh = null;
    }
    const rebuilt = buildStringMesh(
      moved,
      this.currentBundle.stringGaugeMm ?? 0.65,
      this.stringShaderMaterial
    );
    if (rebuilt) {
      this.stringMesh = rebuilt;
      this.instrumentGroup.add(this.stringMesh);
      this.syncBodyVisibility();
    }
  }

  setMeshBundle(
    bundle: SolvedMeshBundle,
    options?: { thicknessM?: number; ribHeightM?: number; bodyType?: number; boundary?: number }
  ): void {
    this.currentBundle = bundle;
    if (options?.bodyType !== undefined) {
      this.lastBodyType = options.bodyType;
    } else if (bundle.bodyType !== undefined) {
      this.lastBodyType = bundle.bodyType;
    }
    if (options?.boundary !== undefined) {
      this.lastBoundary = options.boundary;
    } else if (bundle.boundary !== undefined) {
      this.lastBoundary = bundle.boundary;
    }
    if (this.bridgeMeshBodyType !== this.lastBodyType) {
      const wasVisible = this.bridgeMarker.visible;
      this.instrumentGroup.remove(this.bridgeMarker);
      this.bridgeMarker.traverse((obj) => {
        const m = obj as THREE.Mesh;
        if (m.geometry) m.geometry.dispose();
        if (m.material && !Array.isArray(m.material)) m.material.dispose();
      });
      this.bridgeMarker = buildBridgeMesh(this.lastBodyType);
      this.bridgeMarker.visible = wasVisible;
      this.bridgeMeshBodyType = this.lastBodyType;
      this.instrumentGroup.add(this.bridgeMarker);
    }
    this.modeFreqs = bundle.modeFreqs ?? new Float32Array(0);

    if (this.bodyMesh) {
      this.instrumentGroup.remove(this.bodyMesh);
      this.bodyMesh.geometry.dispose();
    }
    if (this.ribMesh) {
      this.instrumentGroup.remove(this.ribMesh);
      this.ribMesh.geometry.dispose();
      (this.ribMesh.material as THREE.Material).dispose();
      this.ribMesh = null;
    }
    if (this.stringMesh) {
      this.instrumentGroup.remove(this.stringMesh);
      this.stringMesh.geometry.dispose();
      this.stringMesh = null;
    }

    const built = buildDisplayBodyGeometry(bundle, options?.thicknessM ?? 0.004);
    const geo = built.geometry;
    this.inspectAttr = built.inspectAttr;
    this.vertexSourceMap = built.vertexSourceMap;
    const idxAttr = geo.getIndex();
    this.bodyTriIndices = idxAttr ? (idxAttr.array as Uint32Array) : null;

    const sphere = geo.boundingSphere;
    const box = geo.boundingBox;
    if (sphere && sphere.radius > 1e-4) {
      this.meshSpan = Math.max(sphere.radius * 1.4, 0.35);
      this.meshCenter.copy(sphere.center);
      this.targetLookAt.copy(sphere.center);
      if (prefersReducedMotion()) {
        this.orbitTarget.copy(sphere.center);
      }
      if (!this.workshopMode && !this.dragState && !this.cameraTween) {
        this.targetRadius = Math.max(0.85, sphere.radius * 2.55);
        if (prefersReducedMotion()) {
          this.orbitRadius = this.targetRadius;
        }
        this.updateCameraTransform();
      }
      this.updateMicMarkers();
    }

    if (box) {
      this.lastBodyBox = box.clone();
      const floorY = Math.max(-0.55, Math.min(-0.14, box.min.y - 0.08));
      this.floorGrid.position.y = floorY;
      this.shadowFloor.position.y = floorY + 0.002;
      if (this.roomBoxLines) {
        const roomGeo = this.roomBoxLines.geometry;
        roomGeo.computeBoundingBox();
        const rh = roomGeo.boundingBox ? roomGeo.boundingBox.max.y - roomGeo.boundingBox.min.y : 2.0;
        this.roomBoxLines.position.y = floorY + rh * 0.5;
      }
      this.rebuildSupportCradle(box, this.lastBodyType, this.lastBoundary);
    }

    // Tighten directional shadow frustum to current instrument bounds
    const shadowHalf = Math.max(0.42, this.meshSpan * 1.35);
    this.keyLight.position.set(
      this.meshCenter.x + this.meshSpan * 1.5,
      this.meshCenter.y + this.meshSpan * 2.2,
      this.meshCenter.z + this.meshSpan * 1.1
    );
    this.keyLight.target.position.copy(this.meshCenter);
    this.keyLight.target.updateMatrixWorld();
    this.keyLight.shadow.camera.left = -shadowHalf;
    this.keyLight.shadow.camera.right = shadowHalf;
    this.keyLight.shadow.camera.top = shadowHalf;
    this.keyLight.shadow.camera.bottom = -shadowHalf;
    this.keyLight.shadow.camera.far = Math.max(4.0, this.meshSpan * 8.0);
    this.keyLight.shadow.camera.updateProjectionMatrix();

    this.radiationGroup.position.copy(this.meshCenter);
    const radScale = Math.max(0.45, this.meshSpan * 1.45);
    this.radiationGroup.scale.setScalar(radScale);
    this.radiationGroup.visible = this.radiationVisible;

    let safeDispScale = Math.min(0.016, this.meshSpan * 0.022);
    if (box) {
      const sz = new THREE.Vector3();
      box.getSize(sz);
      const dims = [sz.x, sz.y, sz.z].sort((a, b) => a - b);
      const crossSpan = dims[0] < 0.008 ? dims[1] : dims[0];
      safeDispScale = Math.min(safeDispScale, Math.max(0.0018, crossSpan * 0.085));
    }
    this.bodyUniforms.uDispScale.value = safeDispScale;
    this.bodyUniforms.uMeshSpan.value = this.meshSpan;

    this.bodyMesh = new THREE.Mesh(geo, this.bodyMaterial);
    this.bodyMesh.customDepthMaterial = this.bodyDepthMaterial;
    this.bodyMesh.castShadow = true;
    this.bodyMesh.receiveShadow = true;
    this.instrumentGroup.add(this.bodyMesh);

    const builtRibs = buildRibMesh(bundle.ribSegments, options?.ribHeightM ?? 0.012);
    if (builtRibs) {
      this.ribMesh = builtRibs;
      this.instrumentGroup.add(this.ribMesh);
    }

    const builtStrings = buildStringMesh(
      bundle.stringSegments,
      bundle.stringGaugeMm ?? 0.65,
      this.stringShaderMaterial
    );
    if (builtStrings) {
      this.stringMesh = builtStrings;
      this.instrumentGroup.add(this.stringMesh);
    }

    if (bundle.materialColor && bundle.materialColor.length === 3) {
      this.bodyUniforms.uBaseColor.value.setRGB(
        bundle.materialColor[0],
        bundle.materialColor[1],
        bundle.materialColor[2]
      );
    }
    const met = bundle.materialMetallic ?? 0.2;
    const rough = bundle.materialRoughness ?? 0.45;
    this.bodyUniforms.uMetallic.value = met;
    this.bodyUniforms.uRoughness.value = rough;
    this.bodyMaterial.metalness = met;
    this.bodyMaterial.roughness = rough;

    const mid = bundle.materialId ?? -1;
    let matClass = 0;
    if (mid === 0 || mid === 2 || mid === 11 || mid === 13 || mid === 14 || mid === 15 || mid === 25) matClass = 0;
    else if (mid === 1 || mid === 4 || mid === 5 || mid === 6 || mid === 10 || mid === 16 || mid === 17 || mid === 20 || mid === 22 || mid === 23 || mid === 24 || mid === 27 || mid === 38) matClass = 1;
    else if (mid === 3 || mid === 9 || mid === 21 || mid === 26) matClass = 2;
    else if (mid === 7 || mid === 28 || mid === 32) matClass = 3;
    else if (mid === 8) matClass = 4;
    else if (mid === 19 || mid === 36 || mid === 37) matClass = 5;
    else if (mid === 18) matClass = 6;
    else if (mid === 29) matClass = 7;
    else if (mid === 30) matClass = 8;
    else if (mid === 31) matClass = 9;
    else if (mid === 33) matClass = 10;
    else if (mid === 34) matClass = 11;
    else if (mid === 35) matClass = 12;
    else if (mid === 39) matClass = 13;
    else matClass = met >= 0.65 ? 1 : rough <= 0.16 ? 2 : 0;

    this.bodyUniforms.uMaterialClass.value = matClass;
    this.bodyMaterial.clearcoat =
      mid === 36 ? 0.04 : matClass === 0 || matClass === 5 ? 0.48 : matClass >= 2 && matClass !== 9 ? 0.92 : 0.1;
    this.bodyMaterial.clearcoatRoughness = matClass === 0 || matClass === 5 ? 0.22 : matClass >= 2 ? 0.08 : 0.35;
    this.bodyMaterial.iridescence = mid === 30 ? 0.85 : mid === 33 ? 0.55 : 0.0;

    this.scanProgress = 0.0;
    if (bundle.stringMaterial != null) {
      this.setStringAppearance(bundle.stringMaterial, bundle.stringGaugeMm ?? 0.65);
    }
    this.syncBodyVisibility();
    this.updateStrikeTargetPosition();
    this.syncExciterVisibility();
    this.refreshInspectAttribute();
    this.updateBridgeMarkerPosition();
    this.baseBridgePos.copy(this.bridgeMarker.position);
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
    const srcMap = this.vertexSourceMap;
    if (!attr || !bundle || !srcMap) {
      this.bodyUniforms.uInspectOn.value = 0;
      return;
    }
    const m = this.inspectedMode;
    if (m === null || m >= bundle.visModeCount) {
      this.bodyUniforms.uInspectOn.value = 0;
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
    const count = Math.min(dst.length, srcMap.length);
    for (let i = 0; i < count; i++) {
      dst[i] = src[srcMap[i]] / peak;
    }
    attr.needsUpdate = true;
    this.bodyUniforms.uInspectOn.value = 1;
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
    this.bodyUniforms.uStrikeWorldPos.value.copy(this.strikeTargetPos);
    this.strikeFlash = 1.0;
    this.strikeAnimPhase = 1.0;
  }

  private updateCameraTransform(): void {
    const x = this.orbitTarget.x + this.orbitRadius * Math.cos(this.orbitPitch) * Math.sin(this.orbitYaw);
    const y = this.orbitTarget.y + this.orbitRadius * Math.sin(this.orbitPitch);
    const z = this.orbitTarget.z + this.orbitRadius * Math.cos(this.orbitPitch) * Math.cos(this.orbitYaw);
    this.camera.position.set(x, y, z);
    this.camera.lookAt(this.orbitTarget);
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
      let bestD2 = 22 * 22;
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

    const upVec = new THREE.Vector3(0, 1, 0);
    const hitNormal = new THREE.Vector3();

    canvas.addEventListener('pointerdown', (ev) => {
      if (this.workshopMode && this.workshopRadii && (ev.button === 0 || ev.pointerType !== 'mouse')) {
        const outHit = hitTestOutlineScreen(ev.clientX, ev.clientY);
        const xz = raycastXzPlane(ev.clientX, ev.clientY);
        if (outHit && xz && this.workshopTool === 'clay') {
          this.savedOrbit = { yaw: this.targetYaw, pitch: this.targetPitch, radius: this.targetRadius };
          this.animateCameraTo(0, 1.48, Math.max(this.targetRadius, this.workshopLengthM * 1.45), 220);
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
          this.savedOrbit = { yaw: this.targetYaw, pitch: this.targetPitch, radius: this.targetRadius };
          this.animateCameraTo(0, 1.48, Math.max(this.targetRadius, this.workshopLengthM * 1.45), 220);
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

      if (!this.workshopMode && !wantsBridge && ev.altKey && (ev.button === 0 || ev.pointerType !== 'mouse')) {
        this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'aim' });
        canvas.style.cursor = 'crosshair';
        return;
      }

      if (hit && wantsBridge) {
        const [cu, cv] = this.clampBridgeUvForBody(hit.uv ? hit.uv.x : 0.5, hit.uv ? hit.uv.y : 0.5);
        this.bridgeU = cu;
        this.bridgeV = cv;
        this.updateBridgeMarkerPosition();
        this.updateVisualStringsToBridge();
        this.activePointers.set(ev.pointerId, { x: ev.clientX, y: ev.clientY, mode: 'bridge' });
        return;
      }

      if (
        hit &&
        hit.faceIndex != null &&
        this.currentBundle &&
        this.bodyTriIndices &&
        this.vertexSourceMap &&
        (ev.button === 0 || ev.pointerType !== 'mouse')
      ) {
        const dispVertIdx = this.bodyTriIndices[hit.faceIndex * 3];
        const vId = this.vertexSourceMap[dispVertIdx] ?? 0;
        const u = hit.uv ? hit.uv.x : 0.5;
        const v = hit.uv ? hit.uv.y : 0.5;
        const vel = ev.pressure > 0 && ev.pressure !== 0.5 ? Math.max(0.25, Math.min(1.0, 0.25 + 0.75 * ev.pressure)) : 0.88;
        this.triggerVisualStrikeAtUv(u, v);
        this.bodyUniforms.uStrikeWorldPos.value.copy(hit.point);
        if (hit.face) {
          hitNormal.copy(hit.face.normal).normalize();
          this.strikeMarker.quaternion.setFromUnitVectors(upVec, hitNormal);
          this.strikeMarker.position.copy(hit.point).addScaledVector(hitNormal, 0.005);
        } else {
          this.strikeMarker.quaternion.identity();
          this.strikeMarker.position.copy(hit.point).add(new THREE.Vector3(0, 0.006, 0));
        }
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
        } else if (
          this.onHoverModeCouplingCallback &&
          this.currentBundle &&
          this.bodyTriIndices &&
          this.vertexSourceMap
        ) {
          const rect = canvas.getBoundingClientRect();
          const inside =
            ev.clientX >= rect.left &&
            ev.clientX <= rect.right &&
            ev.clientY >= rect.top &&
            ev.clientY <= rect.bottom;
          const hit = inside ? raycastBody(ev.clientX, ev.clientY) : null;
          if (hit && hit.faceIndex != null) {
            const dispVertIdx = this.bodyTriIndices[hit.faceIndex * 3];
            const vId = this.vertexSourceMap[dispVertIdx] ?? 0;
            const nv = this.currentBundle.vertexCount;
            const numModes = Math.min(16, Math.floor(this.currentBundle.modeShapes.length / Math.max(nv, 1)));
            let maxW = 1e-6;
            for (let m = 0; m < numModes; m++) {
              const w = Math.abs(this.currentBundle.modeShapes[m * nv + vId] ?? 0);
              this.hoverWeightsBuf[m] = w;
              if (w > maxW) maxW = w;
            }
            for (let m = 0; m < numModes; m++) this.hoverWeightsBuf[m] /= maxW;
            for (let m = numModes; m < 16; m++) this.hoverWeightsBuf[m] = 0;
            this.wasHoveringBody = true;
            this.onHoverModeCouplingCallback(this.hoverWeightsBuf);
          } else if (this.wasHoveringBody) {
            this.wasHoveringBody = false;
            this.onHoverModeCouplingCallback(null);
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
          const [cu, cv] = this.clampBridgeUvForBody(hit.uv.x, hit.uv.y);
          this.bridgeU = cu;
          this.bridgeV = cv;
          this.updateBridgeMarkerPosition();
          this.updateVisualStringsToBridge();
        }
        return;
      }

      if (entry.mode === 'aim') {
        const dx = ev.clientX - entry.x;
        const dy = ev.clientY - entry.y;
        entry.x = ev.clientX;
        entry.y = ev.clientY;
        this.strikeAzimuthDeg = (((this.strikeAzimuthDeg + dx * 0.65) % 360) + 360) % 360;
        this.strikeAngleDeg = Math.max(0, Math.min(85, this.strikeAngleDeg + dy * 0.45));
        this.syncExciterVisibility();
        this.onExciterDirectionChangeCallback?.(this.strikeAzimuthDeg, this.strikeAngleDeg);
        return;
      }

      if (entry.mode === 'orbit') {
        this.onCameraPresetChangeCallback?.(null);
        this.cameraTween = null;
        const orbitPtrs = Array.from(this.activePointers.values()).filter((p) => p.mode === 'orbit');
        if (orbitPtrs.length === 2) {
          entry.x = ev.clientX;
          entry.y = ev.clientY;
          const dist = Math.hypot(orbitPtrs[0].x - orbitPtrs[1].x, orbitPtrs[0].y - orbitPtrs[1].y);
          if (this.lastPinchDist !== null) {
            this.targetRadius = Math.max(0.45, Math.min(4.2, this.targetRadius - (dist - this.lastPinchDist) * 0.004));
            if (prefersReducedMotion()) {
              this.orbitRadius = this.targetRadius;
              this.updateCameraTransform();
            }
          }
          this.lastPinchDist = dist;
          return;
        }
        const dx = ev.clientX - entry.x;
        const dy = ev.clientY - entry.y;
        entry.x = ev.clientX;
        entry.y = ev.clientY;
        this.targetYaw -= dx * 0.008;
        this.targetPitch = Math.max(-1.1, Math.min(1.44, this.targetPitch + dy * 0.008));
        if (prefersReducedMotion()) {
          this.orbitYaw = this.targetYaw;
          this.orbitPitch = this.targetPitch;
          this.updateCameraTransform();
        }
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
      } else if (entry?.mode === 'aim') {
        canvas.style.cursor = 'default';
      }
      this.activePointers.delete(ev.pointerId);
      this.lastPinchDist = null;
    };
    window.addEventListener('pointerup', endPointer);
    window.addEventListener('pointercancel', endPointer);
    canvas.addEventListener('pointerleave', () => {
      if (this.wasHoveringBody && this.onHoverModeCouplingCallback) {
        this.wasHoveringBody = false;
        this.onHoverModeCouplingCallback(null);
      }
    });

    canvas.addEventListener(
      'wheel',
      (ev) => {
        ev.preventDefault();
        if (this.workshopMode && this.hoveringOutline && this.workshopTool === 'clay' && !this.dragState) {
          this.workshopSigma = Math.max(0.12, Math.min(0.60, this.workshopSigma - Math.sign(ev.deltaY) * 0.03));
          if (this.onSigmaChangeCallback) this.onSigmaChangeCallback(this.workshopSigma);
          return;
        }
        this.cameraTween = null;
        this.targetRadius = Math.max(0.45, Math.min(4.2, this.targetRadius + ev.deltaY * 0.0012));
        if (prefersReducedMotion()) {
          this.orbitRadius = this.targetRadius;
          this.updateCameraTransform();
        }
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

    this.strikeFlash = Math.max(0, this.strikeFlash - dt * 1.45);
    this.activeGlow = Math.max(0, this.activeGlow * Math.pow(0.05, dt));

    const f0 = this.modeFreqs.length > 0 && this.modeFreqs[0] > 1 ? this.modeFreqs[0] : 110;
    const arr = this.bodyUniforms.uModeWeights.value;
    for (let m = 0; m < 8; m++) {
      this.modeWeights[m] += (this.targetWeights[m] - this.modeWeights[m]) * 0.35;
      const fm = m < this.modeFreqs.length && this.modeFreqs[m] > 1 ? this.modeFreqs[m] : f0 * (1 + m * 0.65);
      const omega = Math.max(8.0, Math.min(95.0, 14.0 * Math.pow(fm / f0, 0.55)));
      const osc = Math.sin(t * omega + m * 0.7);
      arr[m] = Math.min(0.45, this.modeWeights[m] * 5.0) * osc;
    }

    this.bodyUniforms.uTime.value = t;
    this.bodyUniforms.uInspectPhase.value = 0.85 * Math.sin(t * 4.2);
    this.bodyUniforms.uStrikeFlash.value = this.strikeFlash;
    this.bodyUniforms.uActiveGlow.value = this.activeGlow;
    this.bodyUniforms.uScanProgress.value = this.scanProgress;

    this.stringShaderMaterial.uniforms.uTime.value = t;
    this.stringShaderMaterial.uniforms.uActiveGlow.value = this.activeGlow;
    this.stringShaderMaterial.uniforms.uStrikeFlash.value = this.strikeFlash;

    if (this.radiationGroup.visible) {
      this.radiationUniforms.uTime.value = t;
      this.radiationUniforms.uEnergy.value = Math.min(1.0, this.activeGlow * 1.2 + this.strikeFlash * 0.7 + 0.15);
    }

    // Animate 3D Exciter rig (Hammer / Pluck Pick / 360-deg Bow / AirJet Streamlines)
    this.strikeAnimPhase = Math.max(0, this.strikeAnimPhase - dt * 4.5);
    const strikeTiltRad = THREE.MathUtils.degToRad(this.strikeAngleDeg);
    const azRad = THREE.MathUtils.degToRad(this.strikeAzimuthDeg);
    if (this.hammerPivot.visible) {
      const impact = Math.sin(this.strikeAnimPhase * Math.PI);
      const restLift = 0.055;
      const yLift = restLift * (1.0 - impact) + 0.012;
      this.hammerPivot.position.set(this.strikeTargetPos.x, this.strikeTargetPos.y + yLift, this.strikeTargetPos.z);
      this.hammerPivot.rotation.order = 'YXZ';
      this.hammerPivot.rotation.set(strikeTiltRad * 0.65, -azRad, -0.32 * (1.0 - impact));
    }
    if (this.pluckPickGroup.visible) {
      const sweep = Math.sin(this.strikeAnimPhase * Math.PI) * 0.032 - 0.01;
      this.pluckPickGroup.position.set(
        this.strikeTargetPos.x + Math.sin(azRad) * sweep,
        this.strikeTargetPos.y + 0.022,
        this.strikeTargetPos.z + Math.cos(azRad) * sweep
      );
      this.pluckPickGroup.rotation.order = 'YXZ';
      this.pluckPickGroup.rotation.set(0.35 * (sweep + 0.01) * 12 + strikeTiltRad * 0.45, -azRad, 0);
    }
    if (this.bowGroup.visible) {
      const strokeSpeed = 2.8 + this.activeGlow * 7.0;
      this.bowStrokePhase += dt * strokeSpeed;
      const strokeAmp = 0.015 + 0.065 * Math.min(1, this.activeGlow * 1.4 + (this.strikeFlash > 0.1 ? 0.5 : 0));
      const slide = Math.sin(this.bowStrokePhase) * strokeAmp;
      this.bowGroup.rotation.order = 'YXZ';
      this.bowGroup.rotation.set(strikeTiltRad * 0.25, -azRad, 0);
      this.bowGroup.position.set(
        this.strikeTargetPos.x - Math.sin(azRad) * slide,
        this.strikeTargetPos.y + 0.018,
        this.strikeTargetPos.z + Math.cos(azRad) * slide
      );
      if (this.bowHairMesh) {
        const m = this.bowHairMesh.material as THREE.MeshStandardMaterial;
        m.emissive.setRGB(
          0.08 + 0.16 * this.activeGlow,
          0.25 + 0.45 * this.activeGlow,
          0.32 + 0.5 * this.activeGlow
        );
      }
    }
    if (this.airGroup.visible) {
      const flowSpeed = 3.2 + this.activeGlow * 10.0;
      const jetTilt = (this.exciterHardness - 0.5) * 0.45;
      this.airGroup.position.set(this.strikeTargetPos.x, this.strikeTargetPos.y + 0.012, this.strikeTargetPos.z);
      this.airGroup.rotation.order = 'YXZ';
      this.airGroup.rotation.set(0, -azRad, jetTilt);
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
      this.orbitTarget.lerp(this.targetLookAt, ease);
      this.updateCameraTransform();
      if (rawT >= 1) this.cameraTween = null;
    } else {
      const damp = prefersReducedMotion() ? 1.0 : 1 - Math.exp(-dt * 14);
      this.orbitYaw += (this.targetYaw - this.orbitYaw) * damp;
      this.orbitPitch += (this.targetPitch - this.orbitPitch) * damp;
      this.orbitRadius += (this.targetRadius - this.orbitRadius) * damp;
      this.orbitTarget.lerp(this.targetLookAt, damp);
      this.updateCameraTransform();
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
