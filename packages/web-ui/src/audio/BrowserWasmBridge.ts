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
  private fxModeEnabled = false;
  private fxSourceNode: AudioBufferSourceNode | null = null;
  private fxCustomBuffer: AudioBuffer | null = null;
  private pendingBank: SolvedMeshBundle | null = null;
  private pendingParams: SynthParamsJson | null = null;
  private pendingNoteEvents: Array<() => void> = [];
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

  async init(): Promise<{ presets: FactoryPresetItem[]; audioReady: boolean; pluginMode?: 'instrument' | 'fx' }> {
    const wasmBaseUrl = new URL('./wasm/', window.location.href).href;
    const presets = await this.callWorker<FactoryPresetItem[]>('get-presets', { wasmBaseUrl });
    return { presets, audioReady: false, pluginMode: 'instrument' };
  }

  async unlockAudio(): Promise<boolean> {
    if (!this.audioCtx) {
      const Ctx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
      this.audioCtx = new Ctx({ latencyHint: 'interactive' });
      const workletUrl = new URL('./worklets/formant-worklet-processor.js', window.location.href).href;
      await this.audioCtx.audioWorklet.addModule(workletUrl);

      this.workletNode = new AudioWorkletNode(this.audioCtx, 'formant-worklet-processor', {
        numberOfInputs: 1,
        numberOfOutputs: 1,
        channelCount: 2,
        outputChannelCount: [2]
      });

      this.workletNode.port.onmessage = (ev) => {
        const msg = ev.data;
        if (msg.type === 'ready') {
          this.workletReady = true;
          if (this.pendingBank) this.uploadBankToWorklet(this.pendingBank);
          if (this.pendingParams) this.applyAllParams(this.pendingParams);
          this.workletNode?.port.postMessage({ type: 'set-fx-mode', enabled: this.fxModeEnabled });
          if (this.pendingNoteEvents.length > 0) {
            const queued = this.pendingNoteEvents.splice(0);
            for (const fn of queued) fn();
          }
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

  private enqueueNoteEvent(fn: () => void): void {
    if (this.pendingNoteEvents.length >= 16) this.pendingNoteEvents.shift();
    this.pendingNoteEvents.push(fn);
  }

  noteOn(midiNote: number, velocity: number, vertexId = -1): void {
    const send = () => {
      this.workletNode?.port.postMessage({ type: 'note-on', note: midiNote, velocity, vertexId });
    };
    void this.unlockAudio();
    if (!this.workletNode || !this.workletReady) {
      this.enqueueNoteEvent(send);
      return;
    }
    send();
  }

  noteOff(midiNote: number): void {
    const send = () => {
      this.workletNode?.port.postMessage({ type: 'note-off', note: midiNote });
    };
    if (!this.workletNode || !this.workletReady) {
      if (this.pendingNoteEvents.length > 0) this.enqueueNoteEvent(send);
      return;
    }
    send();
  }

  strikeVertex(vertexId: number, velocity: number, midiNote = -1): void {
    const send = () => {
      this.workletNode?.port.postMessage({ type: 'strike-vertex', vertexId, velocity, midiNote });
    };
    void this.unlockAudio();
    if (!this.workletNode || !this.workletReady) {
      this.enqueueNoteEvent(send);
      return;
    }
    send();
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

  private stopFxSource(): void {
    if (this.fxSourceNode) {
      try {
        this.fxSourceNode.stop();
        this.fxSourceNode.disconnect();
      } catch {
        /* ignore */
      }
      this.fxSourceNode = null;
    }
  }

  private buildProceduralDrumLoop(ctx: AudioContext): AudioBuffer {
    const sr = ctx.sampleRate;
    const barSec = 2.0; // 120 BPM 1-bar stereo drum loop (8th-note grid)
    const len = Math.floor(sr * barSec);
    const buf = ctx.createBuffer(2, len, sr);
    const chL = buf.getChannelData(0);
    const chR = buf.getChannelData(1);

    const addKick = (tSec: number, amp: number) => {
      const start = Math.floor(tSec * sr);
      const dur = Math.floor(0.22 * sr);
      let phase = 0;
      for (let i = 0; i < dur && start + i < len; i++) {
        const t = i / sr;
        const freq = 46 + 115 * Math.exp(-t * 36);
        phase += (2 * Math.PI * freq) / sr;
        const env = Math.exp(-t * 14) * Math.min(1, t * 400);
        const s = (Math.sin(phase) + 0.25 * Math.sin(phase * 2)) * env * amp;
        chL[start + i] += s;
        chR[start + i] += s;
      }
    };

    const addSnare = (tSec: number, amp: number) => {
      const start = Math.floor(tSec * sr);
      const dur = Math.floor(0.18 * sr);
      let rng = 0x51A7E123;
      for (let i = 0; i < dur && start + i < len; i++) {
        const t = i / sr;
        rng ^= rng << 13;
        rng ^= rng >>> 17;
        rng ^= rng << 5;
        const noise = ((rng & 0xffff) / 32768 - 1) * Math.exp(-t * 20);
        const tone = Math.sin(2 * Math.PI * 195 * t) * Math.exp(-t * 28);
        const s = (noise * 0.7 + tone * 0.45) * amp;
        chL[start + i] += s * 0.96;
        chR[start + i] += s * 1.04;
      }
    };

    const addHat = (tSec: number, amp: number, pan: number, decayRate: number) => {
      const start = Math.floor(tSec * sr);
      const dur = Math.floor(0.11 * sr);
      let rng = 0x7A7C0DE5;
      let prev = 0;
      for (let i = 0; i < dur && start + i < len; i++) {
        const t = i / sr;
        rng ^= rng << 13;
        rng ^= rng >>> 17;
        rng ^= rng << 5;
        const w = (rng & 0xffff) / 32768 - 1;
        const hp = w - prev;
        prev = w;
        const s = hp * Math.exp(-t * decayRate) * amp;
        chL[start + i] += s * (1 - Math.max(0, pan));
        chR[start + i] += s * (1 + Math.min(0, pan));
      }
    };

    addKick(0.0, 0.78);
    addKick(0.75, 0.62);
    addKick(1.0, 0.76);
    addKick(1.625, 0.56);
    addSnare(0.5, 0.72);
    addSnare(1.5, 0.75);
    for (let step = 0; step < 8; step++) {
      addHat(step * 0.25, step % 2 === 0 ? 0.34 : 0.24, (step % 2 === 0 ? -0.25 : 0.25), step === 7 ? 16 : 48);
    }
    return buf;
  }

  async setFxMode(enabled: boolean): Promise<void> {
    this.fxModeEnabled = enabled;
    if (enabled) {
      await this.ensureWorkletReady();
    } else {
      this.stopFxSource();
    }
    if (this.workletNode && this.workletReady) {
      this.workletNode.port.postMessage({ type: 'set-fx-mode', enabled });
    }
  }

  async setFxTestSource(mode: 'off' | 'drums' | 'file', fileBuffer?: ArrayBuffer): Promise<boolean> {
    const ready = await this.ensureWorkletReady();
    if (!ready || !this.audioCtx || !this.workletNode) return false;
    this.stopFxSource();
    if (mode === 'off') return true;

    let buf: AudioBuffer | null = null;
    if (mode === 'drums') {
      buf = this.buildProceduralDrumLoop(this.audioCtx);
    } else if (mode === 'file') {
      if (fileBuffer) {
        this.fxCustomBuffer = await this.audioCtx.decodeAudioData(fileBuffer.slice(0));
      }
      buf = this.fxCustomBuffer;
    }
    if (!buf) return false;

    const src = this.audioCtx.createBufferSource();
    src.buffer = buf;
    src.loop = true;
    src.connect(this.workletNode);
    src.start();
    this.fxSourceNode = src;
    return true;
  }
}
