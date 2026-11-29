export interface WavRecording {
  blob: Blob;
  seconds: number;
  sampleRate: number;
}

/** Encodes stereo float32 PCM into a RIFF/WAVE blob (IEEE float, format 3). */
export function encodeStereoWavFloat32(left: Float32Array[], right: Float32Array[], sampleRate: number): Blob {
  let frames = 0;
  for (const c of left) frames += c.length;
  const dataBytes = frames * 2 * 4;
  const buf = new ArrayBuffer(44 + dataBytes);
  const dv = new DataView(buf);
  const writeStr = (off: number, s: string) => {
    for (let i = 0; i < s.length; i++) dv.setUint8(off + i, s.charCodeAt(i));
  };
  writeStr(0, 'RIFF');
  dv.setUint32(4, 36 + dataBytes, true);
  writeStr(8, 'WAVE');
  writeStr(12, 'fmt ');
  dv.setUint32(16, 16, true);
  dv.setUint16(20, 3, true); // IEEE float
  dv.setUint16(22, 2, true);
  dv.setUint32(24, sampleRate, true);
  dv.setUint32(28, sampleRate * 2 * 4, true);
  dv.setUint16(32, 8, true);
  dv.setUint16(34, 32, true);
  writeStr(36, 'data');
  dv.setUint32(40, dataBytes, true);

  let off = 44;
  for (let c = 0; c < left.length; c++) {
    const l = left[c];
    const r = right[c];
    for (let i = 0; i < l.length; i++) {
      dv.setFloat32(off, l[i], true);
      dv.setFloat32(off + 4, r[i], true);
      off += 8;
    }
  }
  return new Blob([buf], { type: 'audio/wav' });
}

/** Captures stereo PCM from an AudioWorklet tap node. */
export class WavRecorder {
  private left: Float32Array[] = [];
  private right: Float32Array[] = [];
  private frames = 0;
  private active = false;

  constructor(private node: AudioWorkletNode, private sampleRate: number) {
    node.port.onmessage = (ev) => {
      if (ev.data.type === 'chunk' && this.active) {
        this.left.push(ev.data.l as Float32Array);
        this.right.push(ev.data.r as Float32Array);
        this.frames += (ev.data.l as Float32Array).length;
      }
    };
  }

  get isRecording(): boolean {
    return this.active;
  }

  get elapsedSeconds(): number {
    return this.frames / this.sampleRate;
  }

  start(): void {
    this.left = [];
    this.right = [];
    this.frames = 0;
    this.active = true;
    this.node.port.postMessage({ type: 'start' });
  }

  stop(): WavRecording | null {
    if (!this.active) return null;
    this.active = false;
    this.node.port.postMessage({ type: 'stop' });
    if (this.frames === 0) return null;
    const blob = encodeStereoWavFloat32(this.left, this.right, this.sampleRate);
    const seconds = this.frames / this.sampleRate;
    this.left = [];
    this.right = [];
    this.frames = 0;
    return { blob, seconds, sampleRate: this.sampleRate };
  }
}
