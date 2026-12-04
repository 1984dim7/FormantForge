export interface HoleSpecJson {
  u: number;
  v: number;
  radiusM: number;
}

export interface RibSpecJson {
  uStart: number;
  vStart: number;
  uEnd: number;
  vEnd: number;
  width: number;
  height: number;
}

export interface SupportSpecJson {
  mode: 0 | 1 | 2;
  points: Array<{ u: number; v: number; radiusM: number }>;
}

export interface InstrumentSpecJson {
  presetId: number;
  presetName?: string;
  bodyType: number;
  boundary: number;
  lengthM: number;
  widthM: number;
  thicknessM: number;
  archHeightM: number;
  undercutDepth: number;
  waistCurve?: number;
  edgeTaperRatio?: number;
  micDistanceRatio?: number;
  micAngleDeg?: number;
  micHeightRatio?: number;
  ribCount: number;
  ribStiffnessScale: number;
  ribHeightM: number;
  materialId: number;
  youngsModulusGPa: number;
  anisotropyRatio: number;
  poissonRatio: number;
  densityKgM3: number;
  rayleighAlpha: number;
  grainAngleDeg: number;
  cavityEnabled: boolean;
  soundholeRadiusM: number;
  stringsEnabled: boolean;
  stringCount?: number;
  stringMaterial?: number;
  stringGaugeMm?: number;
  stringTensionN?: number;
  bridgeU: number;
  bridgeV: number;
  outline?: number[];
  outlineMirror?: boolean;
  lathe?: number[];
  latheOpenAngleRad?: number;
  wallThicknessM?: number;
  holes?: HoleSpecJson[];
  ribs?: RibSpecJson[];
  support?: SupportSpecJson;
}

export interface SynthParamsJson {
  excitation: number;
  pitchTracked: boolean;
  strikeU: number;
  strikeV: number;
  hammerHardness: number;
  dampingScale: number;
  brightness: number;
  stringMix: number;
  inharmonicity: number;
  unisonDetune: number;
  nonlinearity: number;
  stereoWidth: number;
  masterGain: number;
  rollRate: number;
  roomType?: number;
  roomMix?: number;
  roomSize?: number;
  roomDecay?: number;
  playMode?: number;
  samplerRoot?: number;
  samplerAttack?: number;
  samplerRelease?: number;
  samplerLoop?: boolean;
  strikeAngle?: number;
  strikeAzimuth?: number;
  surfaceTexture?: number;
  handDamping?: number;
  fxMix?: number;
  fxInputGain?: number;
  fxInputHpf?: number;
  physicsMode?: boolean;
}

export interface FactoryPresetItem {
  id: number;
  slug: string;
  name: string;
  spec: InstrumentSpecJson;
  synth: SynthParamsJson;
}

export interface SolvedMeshBundle {
  positions: Float32Array;
  normals: Float32Array;
  uvs: Float32Array;
  triIndices: Uint32Array;
  ribSegments: Float32Array;
  stringSegments: Float32Array;
  modeShapes: Float32Array;
  visModeCount: number;
  vertexCount: number;
  dspF32: Float32Array;
  dspU16: Uint16Array;
  numModes: number;
  numVertices: number;
  numSpatialSlots: number;
  bridgeSlot: number;
  meanFreqHz: number;
  solveTimeMs: number;
  dofCount: number;
  femModeCount: number;
  tailModeCount: number;
  helmholtzFreqHz: number;
  modeFreqs: Float32Array;
  materialColor: number[];
  materialMetallic: number;
  materialRoughness: number;
  materialId?: number;
  bodyType?: number;
  boundary?: number;
  presetName?: string;
  stringMaterial?: number;
  stringGaugeMm?: number;
  error?: string;
}

export interface VisualTelemetryFrame {
  modeEnergy: Float32Array;
  activeModeCount: number;
  lastStrikeVertex: number;
  strikeFlash: number;
  peakLevel: number;
  waveform?: Float32Array;
}

export const PARAM_ID_MAP: Record<keyof SynthParamsJson, number> = {
  excitation: 0,
  strikeU: 1,
  strikeV: 2,
  hammerHardness: 3,
  dampingScale: 4,
  brightness: 5,
  stringMix: 6,
  inharmonicity: 7,
  unisonDetune: 8,
  nonlinearity: 9,
  stereoWidth: 10,
  masterGain: 11,
  pitchTracked: 12,
  rollRate: 13,
  roomType: 14,
  roomMix: 15,
  roomSize: 16,
  playMode: 17,
  samplerRoot: 18,
  samplerAttack: 19,
  samplerRelease: 20,
  samplerLoop: 21,
  strikeAngle: 22,
  surfaceTexture: 23,
  fxMix: 24,
  fxInputGain: 25,
  fxInputHpf: 26,
  physicsMode: 27,
  strikeAzimuth: 28,
  handDamping: 29,
  roomDecay: 30
};

export interface CaptureResult {
  frames: number;
  sampleRate: number;
  rootNote: number;
  durationSec: number;
}

export interface LicenseStatus {
  required: boolean;
  licensed: boolean;
  email?: string;
  keyMasked?: string;
  checkoutUrl?: string;
  error?: string;
}

export interface FormantBridge {
  readonly backendKind: 'browser-wasm' | 'native-host';
  init(): Promise<{
    presets: FactoryPresetItem[];
    audioReady: boolean;
    pluginMode?: 'instrument' | 'fx';
    license?: LicenseStatus;
    currentParams?: Partial<SynthParamsJson>;
    currentSpec?: InstrumentSpecJson;
    compareSlotsJson?: string;
  }>;
  unlockAudio(): Promise<boolean>;
  solveSpec(spec: InstrumentSpecJson): Promise<SolvedMeshBundle>;
  solveCustomMesh(bytes: Uint8Array, filename: string, spec: InstrumentSpecJson): Promise<SolvedMeshBundle>;
  setParam(key: keyof SynthParamsJson, value: number | boolean): void;
  beginParamGesture?(key: keyof SynthParamsJson): void;
  endParamGesture?(key: keyof SynthParamsJson): void;
  applyAllParams(synth: SynthParamsJson): void;
  noteOn(midiNote: number, velocity: number, vertexId?: number): void;
  noteOff(midiNote: number): void;
  strikeVertex(vertexId: number, velocity: number, midiNote?: number): void;
  setSustain(down: boolean): void;
  allNotesOff(): void;
  captureSweetSpot?(rootNote: number, velocity?: number): Promise<CaptureResult>;
  exportCapturedWav?(): Promise<{ blob: Blob; sampleRate: number; frames: number } | null>;
  setFxMode?(enabled: boolean): Promise<void>;
  setFxTestSource?(mode: 'off' | 'drums' | 'file', fileBuffer?: ArrayBuffer): Promise<boolean>;
  requestWindowSize?(width: number, height: number): void;
  onTelemetry(cb: (frame: VisualTelemetryFrame) => void): void;
  onSolvedFromHost?(cb: (bundle: SolvedMeshBundle) => void): void;
  onHostParamSync?(cb: (params: Partial<SynthParamsJson>) => void): void;
  onHostSpecSync?(cb: (spec: InstrumentSpecJson) => void): void;
  saveCompareSlots?(json: string): void;
  activateLicense?(key: string): Promise<LicenseStatus>;
  deactivateLicense?(): Promise<LicenseStatus>;
  openExternalUrl?(url: string): void;
  /** Browser-only stereo recorder. Absent on native hosts. */
  readonly canRecord?: boolean;
  startRecording?(): Promise<boolean>;
  stopRecording?(): { blob: Blob; seconds: number; sampleRate: number } | null;
}

export interface InstrumentManifestEntry {
  file: string;
  slug: string;
  name: string;
}
