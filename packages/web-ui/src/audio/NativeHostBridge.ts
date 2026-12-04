import {
  CaptureResult,
  FactoryPresetItem,
  FormantBridge,
  InstrumentSpecJson,
  LicenseStatus,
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
  private hostParamSyncCb: ((params: Partial<SynthParamsJson>) => void) | null = null;
  private hostSpecSyncCb: ((spec: InstrumentSpecJson) => void) | null = null;
  private pendingInitResolve: ((res: {
    presets: FactoryPresetItem[];
    audioReady: boolean;
    pluginMode?: 'instrument' | 'fx';
    license?: LicenseStatus;
    currentParams?: Partial<SynthParamsJson>;
    currentSpec?: InstrumentSpecJson;
    compareSlotsJson?: string;
  }) => void) | null = null;
  private nextSolveReqId = 1;
  private pendingSolveResolvers = new Map<number, (bundle: SolvedMeshBundle) => void>();
  private pendingCaptureResolve: ((res: CaptureResult) => void) | null = null;
  private pendingWavResolve: ((res: { blob: Blob; sampleRate: number; frames: number } | null) => void) | null = null;
  private pendingLicenseResolve: ((res: LicenseStatus) => void) | null = null;

  /** Desktop hosts can resize their window; on iOS the system owns the size, so this stays undefined. */
  readonly requestWindowSize?: (width: number, height: number) => void;
  readonly activateLicense?: (key: string) => Promise<LicenseStatus>;
  readonly deactivateLicense?: () => Promise<LicenseStatus>;
  readonly openExternalUrl?: (url: string) => void;

  constructor(hostPlatform: HostPlatform) {
    if (hostPlatform !== 'ios') {
      this.requestWindowSize = (width, height) => this.sendToHost('resize-window', { width, height });
      this.activateLicense = (key: string) =>
        new Promise((resolve) => {
          this.pendingLicenseResolve = resolve;
          this.sendToHost('license-activate', { key });
        });
      this.deactivateLicense = () =>
        new Promise((resolve) => {
          this.pendingLicenseResolve = resolve;
          this.sendToHost('license-deactivate', {});
        });
      this.openExternalUrl = (url: string) => this.sendToHost('open-external-url', { url });
    }
  }

  private sendToHost(type: string, payload: unknown): void {
    if (window.__JUCE__?.backend) {
      window.__JUCE__.backend.emitEvent('formantMsg', { type, payload });
    } else if (window.webkit?.messageHandlers?.formantHost) {
      window.webkit.messageHandlers.formantHost.postMessage({ type, payload });
    }
  }

  async init(): Promise<{
    presets: FactoryPresetItem[];
    audioReady: boolean;
    pluginMode?: 'instrument' | 'fx';
    license?: LicenseStatus;
    currentParams?: Partial<SynthParamsJson>;
    currentSpec?: InstrumentSpecJson;
    compareSlotsJson?: string;
  }> {
    window.__formantReceiveNative = (msg) => {
      if (msg.type === 'init-response' && this.pendingInitResolve) {
        this.pendingInitResolve({
          presets: msg.payload.presets,
          audioReady: true,
          pluginMode: msg.payload.pluginMode === 'fx' ? 'fx' : 'instrument',
          license: msg.payload.license as LicenseStatus | undefined,
          currentParams: msg.payload.currentParams as Partial<SynthParamsJson> | undefined,
          currentSpec: msg.payload.currentSpec as InstrumentSpecJson | undefined,
          compareSlotsJson: typeof msg.payload.compareSlotsJson === 'string' ? msg.payload.compareSlotsJson : undefined
        });
        this.pendingInitResolve = null;
      } else if (msg.type === 'solved-mesh') {
        const bundle = this.hydrateBundle(msg.payload);
        const rawReqId = Number(msg.payload?.reqId || 0);
        if (rawReqId > 0 && this.pendingSolveResolvers.has(rawReqId)) {
          const resolveFn = this.pendingSolveResolvers.get(rawReqId)!;
          this.pendingSolveResolvers.delete(rawReqId);
          // Supersede any older in-flight solve requests so Promises never leak.
          for (const [id, staleResolve] of Array.from(this.pendingSolveResolvers.entries())) {
            if (id < rawReqId) {
              this.pendingSolveResolvers.delete(id);
              staleResolve(bundle);
            }
          }
          resolveFn(bundle);
        } else if (this.pendingSolveResolvers.size > 0 && rawReqId === 0) {
          for (const [id, rFn] of Array.from(this.pendingSolveResolvers.entries())) {
            this.pendingSolveResolvers.delete(id);
            rFn(bundle);
          }
        }
        if (this.solvedCb) this.solvedCb(bundle);
      } else if (msg.type === 'sync-params' && this.hostParamSyncCb && msg.payload) {
        this.hostParamSyncCb(msg.payload as Partial<SynthParamsJson>);
      } else if (msg.type === 'sync-spec' && this.hostSpecSyncCb && msg.payload) {
        this.hostSpecSyncCb(msg.payload as InstrumentSpecJson);
      } else if (msg.type === 'telemetry' && this.telemetryCb) {
        this.telemetryCb({
          modeEnergy: new Float32Array(msg.payload.modeEnergy || []),
          activeModeCount: msg.payload.activeModeCount || 0,
          lastStrikeVertex: msg.payload.lastStrikeVertex || 0,
          strikeFlash: msg.payload.strikeFlash || 0,
          peakLevel: msg.payload.peakLevel || 0,
          waveform: msg.payload.waveform ? new Float32Array(msg.payload.waveform) : undefined
        });
      } else if (msg.type === 'capture-result' && this.pendingCaptureResolve) {
        const res = msg.payload || {};
        this.pendingCaptureResolve({
          frames: Number(res.frames) || 0,
          sampleRate: Number(res.sampleRate) || 48000,
          rootNote: Number(res.rootNote) || 60,
          durationSec: Number(res.durationSec) || 0
        });
        this.pendingCaptureResolve = null;
      } else if (msg.type === 'sampler-wav' && this.pendingWavResolve) {
        const res = msg.payload || {};
        if (res.ok && typeof res.wavBase64 === 'string' && res.wavBase64.length > 0) {
          const bin = atob(res.wavBase64);
          const bytes = new Uint8Array(bin.length);
          for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
          this.pendingWavResolve({
            blob: new Blob([bytes], { type: 'audio/wav' }),
            sampleRate: Number(res.sampleRate) || 48000,
            frames: Number(res.frames) || 0
          });
        } else {
          this.pendingWavResolve(null);
        }
        this.pendingWavResolve = null;
      } else if (msg.type === 'license-result' && this.pendingLicenseResolve) {
        const res = msg.payload || {};
        this.pendingLicenseResolve({
          required: Boolean(res.required),
          licensed: Boolean(res.licensed),
          email: typeof res.email === 'string' ? res.email : '',
          keyMasked: typeof res.keyMasked === 'string' ? res.keyMasked : '',
          checkoutUrl: typeof res.checkoutUrl === 'string' ? res.checkoutUrl : '',
          error: typeof res.error === 'string' ? res.error : ''
        });
        this.pendingLicenseResolve = null;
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
    const reqId = this.nextSolveReqId++;
    return new Promise((resolve) => {
      this.pendingSolveResolvers.set(reqId, resolve);
      this.sendToHost('solve-spec', { spec, reqId });
    });
  }

  async solveCustomMesh(bytes: Uint8Array, filename: string, spec: InstrumentSpecJson): Promise<SolvedMeshBundle> {
    let bin = '';
    for (let i = 0; i < bytes.length; i += 0x8000) {
      bin += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
    }
    const b64 = btoa(bin);
    const reqId = this.nextSolveReqId++;
    return new Promise((resolve) => {
      this.pendingSolveResolvers.set(reqId, resolve);
      this.sendToHost('solve-custom-mesh', { bytesBase64: b64, filename, spec, reqId });
    });
  }

  setParam(key: keyof SynthParamsJson, value: number | boolean): void {
    const id = PARAM_ID_MAP[key];
    const numVal = typeof value === 'boolean' ? (value ? 1 : 0) : value;
    this.sendToHost('set-param', { id, key, value: numVal });
  }

  beginParamGesture(key: keyof SynthParamsJson): void {
    const id = PARAM_ID_MAP[key];
    this.sendToHost('param-gesture-begin', { id, key });
  }

  endParamGesture(key: keyof SynthParamsJson): void {
    const id = PARAM_ID_MAP[key];
    this.sendToHost('param-gesture-end', { id, key });
  }

  onHostParamSync(cb: (params: Partial<SynthParamsJson>) => void): void {
    this.hostParamSyncCb = cb;
  }

  onHostSpecSync(cb: (spec: InstrumentSpecJson) => void): void {
    this.hostSpecSyncCb = cb;
  }

  saveCompareSlots(json: string): void {
    this.sendToHost('set-compare-slots', { json });
  }

  applyAllParams(synth: SynthParamsJson): void {
    (Object.keys(PARAM_ID_MAP) as Array<keyof SynthParamsJson>).forEach((k) => {
      const val = synth[k];
      if (val !== undefined) this.setParam(k, val);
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

  async captureSweetSpot(rootNote: number, velocity = 0.92): Promise<CaptureResult> {
    return new Promise((resolve) => {
      this.pendingCaptureResolve = resolve;
      this.sendToHost('capture-sweet-spot', { rootNote, velocity });
    });
  }

  async exportCapturedWav(): Promise<{ blob: Blob; sampleRate: number; frames: number } | null> {
    return new Promise((resolve) => {
      this.pendingWavResolve = resolve;
      this.sendToHost('export-sampler-wav', {});
    });
  }

  onTelemetry(cb: (frame: VisualTelemetryFrame) => void): void {
    this.telemetryCb = cb;
  }

  onSolvedFromHost(cb: (bundle: SolvedMeshBundle) => void): void {
    this.solvedCb = cb;
  }
}
