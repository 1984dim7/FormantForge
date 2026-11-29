import {
  FactoryPresetItem,
  FormantBridge,
  InstrumentSpecJson,
  PARAM_ID_MAP,
  SolvedMeshBundle,
  SynthParamsJson,
  VisualTelemetryFrame
} from '../protocol/BridgeProtocol';
import { HostPlatform } from '../config/platform';

declare global {
  interface Window {
    __JUCE__?: {
      backend?: {
        emitEvent: (eventId: string, payload: unknown) => void;
        addEventListener: (eventId: string, cb: (payload: unknown) => void) => void;
      };
    };
    webkit?: {
      messageHandlers?: {
        formantHost?: {
          postMessage: (msg: unknown) => void;
        };
      };
    };
    __formantReceiveNative?: (msg: { type: string; payload: any }) => void;
  }
}

export function hasNativeHostBridge(): boolean {
  return Boolean(window.__JUCE__?.backend || window.webkit?.messageHandlers?.formantHost);
}

export class NativeHostBridge implements FormantBridge {
  readonly backendKind = 'native-host' as const;

  private telemetryCb: ((frame: VisualTelemetryFrame) => void) | null = null;
  private solvedCb: ((bundle: SolvedMeshBundle) => void) | null = null;
  private pendingInitResolve: ((res: { presets: FactoryPresetItem[]; audioReady: boolean }) => void) | null = null;
  private pendingSolveResolve: ((bundle: SolvedMeshBundle) => void) | null = null;

  /** Desktop hosts can resize their window; on iOS the system owns the size, so this stays undefined. */
  readonly requestWindowSize?: (width: number, height: number) => void;

  constructor(hostPlatform: HostPlatform) {
    if (hostPlatform !== 'ios') {
      this.requestWindowSize = (width, height) => this.sendToHost('resize-window', { width, height });
    }
  }

  private sendToHost(type: string, payload: unknown): void {
    if (window.__JUCE__?.backend) {
      window.__JUCE__.backend.emitEvent('formantMsg', { type, payload });
    } else if (window.webkit?.messageHandlers?.formantHost) {
      window.webkit.messageHandlers.formantHost.postMessage({ type, payload });
    }
  }

  async init(): Promise<{ presets: FactoryPresetItem[]; audioReady: boolean }> {
    window.__formantReceiveNative = (msg) => {
      if (msg.type === 'init-response' && this.pendingInitResolve) {
        this.pendingInitResolve({ presets: msg.payload.presets, audioReady: true });
        this.pendingInitResolve = null;
      } else if (msg.type === 'solved-mesh') {
        const bundle = this.hydrateBundle(msg.payload);
        if (this.pendingSolveResolve) {
          this.pendingSolveResolve(bundle);
          this.pendingSolveResolve = null;
        }
        if (this.solvedCb) this.solvedCb(bundle);
      } else if (msg.type === 'telemetry' && this.telemetryCb) {
        this.telemetryCb({
          modeEnergy: new Float32Array(msg.payload.modeEnergy || []),
          activeModeCount: msg.payload.activeModeCount || 0,
          lastStrikeVertex: msg.payload.lastStrikeVertex || 0,
          strikeFlash: msg.payload.strikeFlash || 0,
          peakLevel: msg.payload.peakLevel || 0
        });
      }
    };

    if (window.__JUCE__?.backend) {
      window.__JUCE__.backend.addEventListener('formantHostEvent', (payload: unknown) => {
        if (window.__formantReceiveNative && typeof payload === 'object' && payload !== null) {
          window.__formantReceiveNative(payload as { type: string; payload: any });
        }
      });
    }

    return new Promise((resolve) => {
      this.pendingInitResolve = resolve;
      this.sendToHost('init-request', {});
    });
  }

  private hydrateBundle(raw: any): SolvedMeshBundle {
    return {
      ...raw,
      positions: new Float32Array(raw.positions || []),
      normals: new Float32Array(raw.normals || []),
      uvs: new Float32Array(raw.uvs || []),
      triIndices: new Uint32Array(raw.triIndices || []),
      ribSegments: new Float32Array(raw.ribSegments || []),
      stringSegments: new Float32Array(raw.stringSegments || []),
      modeShapes: new Float32Array(raw.modeShapes || []),
      dspF32: new Float32Array(0),
      dspU16: new Uint16Array(0),
      modeFreqs: new Float32Array(raw.modeFreqs || [])
    };
  }

  async unlockAudio(): Promise<boolean> {
    return true;
  }

  async solveSpec(spec: InstrumentSpecJson): Promise<SolvedMeshBundle> {
    return new Promise((resolve) => {
      this.pendingSolveResolve = resolve;
      this.sendToHost('solve-spec', { spec });
    });
  }

  async solveCustomMesh(bytes: Uint8Array, filename: string, spec: InstrumentSpecJson): Promise<SolvedMeshBundle> {
    const b64 = btoa(String.fromCharCode(...bytes));
    return new Promise((resolve) => {
      this.pendingSolveResolve = resolve;
      this.sendToHost('solve-custom-mesh', { bytesBase64: b64, filename, spec });
    });
  }

  setParam(key: keyof SynthParamsJson, value: number | boolean): void {
    const id = PARAM_ID_MAP[key];
    const numVal = typeof value === 'boolean' ? (value ? 1 : 0) : value;
    this.sendToHost('set-param', { id, key, value: numVal });
  }

  applyAllParams(synth: SynthParamsJson): void {
    (Object.keys(PARAM_ID_MAP) as Array<keyof SynthParamsJson>).forEach((k) => {
      this.setParam(k, synth[k]);
    });
  }

  noteOn(midiNote: number, velocity: number, vertexId = -1): void {
    this.sendToHost('note-on', { note: midiNote, velocity, vertexId });
  }

  noteOff(midiNote: number): void {
    this.sendToHost('note-off', { note: midiNote });
  }

  strikeVertex(vertexId: number, velocity: number, midiNote = -1): void {
    this.sendToHost('strike-vertex', { vertexId, velocity, midiNote });
  }

  setSustain(down: boolean): void {
    this.sendToHost('sustain', { down });
  }

  allNotesOff(): void {
    this.sendToHost('all-notes-off', {});
  }

  onTelemetry(cb: (frame: VisualTelemetryFrame) => void): void {
    this.telemetryCb = cb;
  }

  onSolvedFromHost(cb: (bundle: SolvedMeshBundle) => void): void {
    this.solvedCb = cb;
  }
}
