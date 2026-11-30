import { encodeStereoWavFloat32, WavRecorder } from './WavRecorder';
import {
  CaptureResult,
  FactoryPresetItem,
  FormantBridge,
  InstrumentSpecJson,
  PARAM_ID_MAP,
  SolvedMeshBundle,
  SynthParamsJson,
  VisualTelemetryFrame
} from '../protocol/BridgeProtocol';

export class BrowserWasmBridge implements FormantBridge {
  readonly backendKind = 'browser-wasm' as const;

  private worker: Worker;
  private reqId = 1;
  private pending = new Map<number, { resolve: (v: any) => void; reject: (e: any) => void }>();
  private workletPending = new Map<number, { resolve: (v: any) => void; reject: (e: any) => void }>();

  private audioCtx: AudioContext | null = null;
  private workletNode: AudioWorkletNode | null = null;
  private workletReady = false;
  private pendingBank: SolvedMeshBundle | null = null;
  private pendingParams: SynthParamsJson | null = null;
  private recorder: WavRecorder | null = null;
  readonly canRecord = true;
  private telemetryCb: ((frame: VisualTelemetryFrame) => void) | null = null;

  constructor() {
    this.worker = new Worker(new URL('./fem.worker.ts', import.meta.url), { type: 'module' });
    this.worker.onmessage = (ev) => {
      const { id, ok, result, error } = ev.data;
      const p = this.pending.get(id);
      if (!p) return;
      this.pending.delete(id);
      if (ok) p.resolve(result);
      else p.reject(new Error(error || 'FEM worker error'));
    };
  }

  private callWorker<T>(type: string, payload?: unknown): Promise<T> {
    return new Promise((resolve, reject) => {
      const id = this.reqId++;
      this.pending.set(id, { resolve, reject });
      this.worker.postMessage({ id, type, payload });
    });
  }

  async init(): Promise<{ presets: FactoryPresetItem[]; audioReady: boolean }> {
    const wasmBaseUrl = new URL('./wasm/', window.location.href).href;
    const presets = await this.callWorker<FactoryPresetItem[]>('get-presets', { wasmBaseUrl });
    return { presets, audioReady: false };
  }

  async unlockAudio(): Promise<boolean> {
    if (!this.audioCtx) {
      const Ctx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
      this.audioCtx = new Ctx({ latencyHint: 'interactive' });
      const workletUrl = new URL('./worklets/formant-worklet-processor.js', window.location.href).href;
      await this.audioCtx.audioWorklet.addModule(workletUrl);

      this.workletNode = new AudioWorkletNode(this.audioCtx, 'formant-worklet-processor', {
        numberOfInputs: 0,
        numberOfOutputs: 1,
        outputChannelCount: [2]
      });

      this.workletNode.port.onmessage = (ev) => {
        const msg = ev.data;
        if (msg.type === 'ready') {
          this.workletReady = true;
          if (this.pendingBank) this.uploadBankToWorklet(this.pendingBank);
          if (this.pendingParams) this.applyAllParams(this.pendingParams);
        } else if (msg.type === 'telemetry' && this.telemetryCb) {
          this.telemetryCb({
            modeEnergy: msg.modeEnergy,
            activeModeCount: msg.activeModeCount,
            lastStrikeVertex: msg.lastStrikeVertex,
            strikeFlash: msg.strikeFlash,
            peakLevel: msg.peakLevel,
            waveform: msg.waveform
          });
        } else if (msg.type === 'capture-result' || msg.type === 'sampler-pcm') {
          const waiter = this.workletPending.get(msg.requestId);
          if (waiter) {
            this.workletPending.delete(msg.requestId);
            waiter.resolve(msg);
          }
        }
      };

      this.workletNode.connect(this.audioCtx.destination);
      try {
        await this.audioCtx.audioWorklet.addModule(new URL('./worklets/ff-recorder-processor.js', window.location.href).href);
        const tap = new AudioWorkletNode(this.audioCtx, 'ff-recorder-processor', {
          numberOfInputs: 1,
          numberOfOutputs: 0,
          channelCount: 2,
          channelCountMode: 'explicit'
        });
        this.workletNode.connect(tap);
        this.recorder = new WavRecorder(tap, this.audioCtx.sampleRate);
      } catch {
        this.recorder = null;
      }
      const wasmUrl = new URL('./wasm/formant_dsp.wasm', window.location.href).href;
      const wasmBytes = await (await fetch(wasmUrl)).arrayBuffer();
      this.workletNode.port.postMessage({ type: 'init-wasm', wasmBytes }, [wasmBytes]);
    }

    if (this.audioCtx.state === 'suspended') {
      await this.audioCtx.resume();
    }
    return this.audioCtx.state === 'running';
  }

  private uploadBankToWorklet(bundle: SolvedMeshBundle): void {
    this.pendingBank = bundle;
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({
      type: 'load-bank',
      f32: bundle.dspF32,
      u16: bundle.dspU16,
      numModes: bundle.numModes,
      numVertices: bundle.numVertices,
      numSpatialSlots: bundle.numSpatialSlots,
      bridgeSlot: bundle.bridgeSlot,
      meanFreqHz: bundle.meanFreqHz
    });
  }

  async solveSpec(spec: InstrumentSpecJson): Promise<SolvedMeshBundle> {
    const res = await this.callWorker<SolvedMeshBundle>('solve-spec', { spec });
    if (!res.error) this.uploadBankToWorklet(res);
    return res;
  }

  async solveCustomMesh(bytes: Uint8Array, filename: string, spec: InstrumentSpecJson): Promise<SolvedMeshBundle> {
    const res = await this.callWorker<SolvedMeshBundle>('solve-custom-mesh', { bytes, filename, spec });
    if (!res.error) this.uploadBankToWorklet(res);
    return res;
  }

  setParam(key: keyof SynthParamsJson, value: number | boolean): void {
    const id = PARAM_ID_MAP[key];
    const numVal = typeof value === 'boolean' ? (value ? 1 : 0) : value;
    if (this.pendingParams) {
      (this.pendingParams as unknown as Record<string, number | boolean>)[key] = value;
    }
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({ type: 'param', id, value: numVal });
  }

  applyAllParams(synth: SynthParamsJson): void {
    this.pendingParams = { ...synth };
    (Object.keys(PARAM_ID_MAP) as Array<keyof SynthParamsJson>).forEach((k) => {
      const val = synth[k];
      if (val !== undefined) this.setParam(k, val);
    });
  }

  noteOn(midiNote: number, velocity: number, vertexId = -1): void {
    void this.unlockAudio();
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({ type: 'note-on', note: midiNote, velocity, vertexId });
  }

  noteOff(midiNote: number): void {
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({ type: 'note-off', note: midiNote });
  }

  strikeVertex(vertexId: number, velocity: number, midiNote = -1): void {
    void this.unlockAudio();
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({ type: 'strike-vertex', vertexId, velocity, midiNote });
  }

  setSustain(down: boolean): void {
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({ type: 'sustain', down });
  }

  allNotesOff(): void {
    if (!this.workletNode || !this.workletReady) return;
    this.workletNode.port.postMessage({ type: 'all-notes-off' });
  }

  private async ensureWorkletReady(): Promise<boolean> {
    await this.unlockAudio();
    if (this.workletReady) return true;
    for (let i = 0; i < 80; i++) {
      await new Promise((r) => setTimeout(r, 25));
      if (this.workletReady) return true;
    }
    return this.workletReady;
  }

  async captureSweetSpot(rootNote: number, velocity = 0.92): Promise<CaptureResult> {
    const ready = await this.ensureWorkletReady();
    if (!ready || !this.workletNode) {
      return { frames: 0, sampleRate: 48000, rootNote, durationSec: 0 };
    }
    const requestId = this.reqId++;
    const msg = await new Promise<any>((resolve, reject) => {
      this.workletPending.set(requestId, { resolve, reject });
      this.workletNode!.port.postMessage({ type: 'capture-sweet-spot', requestId, rootNote, velocity });
    });
    const sr = Number(msg.sampleRate) || 48000;
    const frames = Number(msg.numFrames) || 0;
    return {
      frames,
      sampleRate: sr,
      rootNote: Number(msg.rootNote) || rootNote,
      durationSec: sr > 0 ? frames / sr : 0
    };
  }

  async exportCapturedWav(): Promise<{ blob: Blob; sampleRate: number; frames: number } | null> {
    if (!this.workletNode || !this.workletReady) return null;
    const requestId = this.reqId++;
    const msg = await new Promise<any>((resolve, reject) => {
      this.workletPending.set(requestId, { resolve, reject });
      this.workletNode!.port.postMessage({ type: 'export-sampler-wav', requestId });
    });
    if (!msg.numFrames || !msg.left || !msg.right) return null;
    const sr = Number(msg.sampleRate) || 48000;
    const blob = encodeStereoWavFloat32([new Float32Array(msg.left)], [new Float32Array(msg.right)], sr);
    return { blob, sampleRate: sr, frames: Number(msg.numFrames) };
  }

  async startRecording(): Promise<boolean> {
    await this.unlockAudio();
    if (!this.recorder) return false;
    this.recorder.start();
    return true;
  }

  stopRecording(): { blob: Blob; seconds: number; sampleRate: number } | null {
    return this.recorder ? this.recorder.stop() : null;
  }

  onTelemetry(cb: (frame: VisualTelemetryFrame) => void): void {
    this.telemetryCb = cb;
  }
}
