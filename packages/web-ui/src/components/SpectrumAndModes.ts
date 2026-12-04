import { VisualTelemetryFrame } from '../protocol/BridgeProtocol';

export type SpectrumViewMode = 'modes' | 'wave' | 'both';

export class SpectrumAndModes {
  private canvas: HTMLCanvasElement;
  private ctx: CanvasRenderingContext2D;
  private modeFreqs: Float32Array = new Float32Array(0);
  private ghostFreqs: Float32Array | null = null;
  private energy: Float32Array = new Float32Array(64);
  private waveform: Float32Array = new Float32Array(128);
  private viewMode: SpectrumViewMode = 'both';
  private lang: 'en' | 'ja' = 'en';
  private selectedMode: number | null = null;
  private hoverMode: number | null = null;
  private hoverCoupling: Float32Array | null = null;
  private waveEnvGain = 1.0;
  private hoverCb: ((text: string) => void) | null = null;
  private selectCb: ((modeIndex: number | null) => void) | null = null;
  private static readonly MIN_LOG = Math.log10(25);
  private static readonly MAX_LOG = Math.log10(18000);

  constructor(canvas: HTMLCanvasElement) {
    this.canvas = canvas;
    const ctx = canvas.getContext('2d');
    if (!ctx) throw new Error('2D canvas unavailable');
    this.ctx = ctx;

    canvas.style.cursor = 'default';
    canvas.addEventListener('pointermove', (ev) => {
      const hit = this.hitTest(ev);
      if (hit !== this.hoverMode) {
        this.hoverMode = hit;
        canvas.style.cursor = hit !== null && hit < 16 ? 'pointer' : 'default';
        canvas.title = hit !== null ? this.modeLabel(hit) : '';
        this.emitHeader();
        this.draw();
      }
    });
    canvas.addEventListener('pointerleave', () => {
      this.hoverMode = null;
      canvas.title = '';
      this.emitHeader();
      this.draw();
    });
    canvas.addEventListener('click', (ev) => {
      const hit = this.hitTest(ev);
      if (hit === null || hit >= 16) return;
      this.selectMode(this.selectedMode === hit ? null : hit);
    });

    const ro = new ResizeObserver(() => this.resize());
    ro.observe(canvas);
    this.resize();
    this.draw();
  }

  private resize(): void {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.max(100, this.canvas.clientWidth);
    const h = Math.max(40, this.canvas.clientHeight);
    this.canvas.width = Math.floor(w * dpr);
    this.canvas.height = Math.floor(h * dpr);
    this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  /** Header text callback: receives hover/selection description, or '' when idle. */
  onHeaderText(cb: (text: string) => void): void {
    this.hoverCb = cb;
    this.emitHeader();
  }

  onSelectMode(cb: (modeIndex: number | null) => void): void {
    this.selectCb = cb;
  }

  selectMode(modeIndex: number | null): void {
    this.selectedMode = modeIndex;
    this.emitHeader();
    this.draw();
    if (this.selectCb) this.selectCb(modeIndex);
  }

  getSelectedMode(): number | null {
    return this.selectedMode;
  }

  getModeFrequency(modeIndex: number): number | null {
    return modeIndex >= 0 && modeIndex < this.modeFreqs.length ? this.modeFreqs[modeIndex] : null;
  }

  setLanguage(lang: 'en' | 'ja'): void {
    this.lang = lang;
    this.canvas.title = this.hoverMode !== null ? this.modeLabel(this.hoverMode) : '';
    this.emitHeader();
  }

  private modeLabel(i: number): string {
    const prefix = this.lang === 'ja' ? 'モード' : 'Mode';
    return `${prefix} #${i} · ${this.modeFreqs[i].toFixed(1)} Hz`;
  }

  private emitHeader(): void {
    if (!this.hoverCb) return;
    const i = this.hoverMode ?? this.selectedMode;
    if (i === null || i >= this.modeFreqs.length) {
      this.hoverCb('');
      return;
    }
    const inspectLabel = this.lang === 'ja' ? ' · 節線表示' : ' · Inspect';
    this.hoverCb(this.modeLabel(i) + (this.hoverMode === null || this.hoverMode === this.selectedMode ? inspectLabel : ''));
  }

  private barX(i: number, w: number): number {
    const f = Math.max(25, Math.min(18000, this.modeFreqs[i]));
    const { MIN_LOG, MAX_LOG } = SpectrumAndModes;
    return ((Math.log10(f) - MIN_LOG) / (MAX_LOG - MIN_LOG)) * (w - 16) + 8;
  }

  /** Nearest bar within 7px horizontally; prefers lowest index (inspectable) on ties. */
  private hitTest(ev: MouseEvent): number | null {
    const rect = this.canvas.getBoundingClientRect();
    const px = ev.clientX - rect.left;
    const w = this.canvas.clientWidth || 300;
    const n = Math.min(this.modeFreqs.length, 64);
    let best: number | null = null;
    let bestD = 7;
    for (let i = 0; i < n; i++) {
      const d = Math.abs(this.barX(i, w) - px);
      if (d < bestD) {
        bestD = d;
        best = i;
      }
    }
    return best;
  }

  setModeFrequencies(freqs: Float32Array): void {
    this.modeFreqs = freqs;
    if (this.selectedMode !== null && this.selectedMode >= freqs.length) {
      this.selectedMode = null;
      if (this.selectCb) this.selectCb(null);
    }
    this.hoverMode = null;
    this.emitHeader();
    this.draw();
  }

  setGhostFrequencies(freqs: Float32Array | null): void {
    this.ghostFreqs = freqs && freqs.length > 0 ? new Float32Array(freqs) : null;
    this.draw();
  }

  setHoverCoupling(weights: Float32Array | null): void {
    this.hoverCoupling = weights && weights.length > 0 ? new Float32Array(weights) : null;
    this.draw();
  }

  setViewMode(mode: SpectrumViewMode): void {
    this.viewMode = mode;
    this.draw();
  }

  getViewMode(): SpectrumViewMode {
    return this.viewMode;
  }

  updateTelemetry(frame: VisualTelemetryFrame): void {
    for (let i = 0; i < 64; i++) {
      const target = i < frame.activeModeCount ? frame.modeEnergy[i] : 0;
      this.energy[i] = Math.max(target, this.energy[i] * 0.86);
    }
    if (frame.waveform && frame.waveform.length > 0) {
      const n = Math.min(this.waveform.length, frame.waveform.length);
      for (let i = 0; i < n; i++) {
        this.waveform[i] = frame.waveform[i];
      }
    }
    this.draw();
  }

  private draw(): void {
    const w = this.canvas.clientWidth || 300;
    const h = this.canvas.clientHeight || 96;
    const ctx = this.ctx;
    const accent = getComputedStyle(document.documentElement).getPropertyValue('--wave-cyan').trim() || '#3df2ff';

    ctx.clearRect(0, 0, w, h);
    ctx.fillStyle = '#070b11';
    ctx.fillRect(0, 0, w, h);

    const drawModes = this.viewMode !== 'wave';
    const drawWave = this.viewMode !== 'modes';

    if (drawModes) {
      // Subtle log frequency grid lines (100Hz, 500Hz, 1kHz, 5kHz, 10kHz)
      const minLog = Math.log10(25);
      const maxLog = Math.log10(18000);
      const gridFreqs = [100, 500, 1000, 5000, 10000];
      ctx.strokeStyle = this.viewMode === 'both' ? 'rgba(30, 43, 66, 0.45)' : 'rgba(30, 43, 66, 0.7)';
      ctx.lineWidth = 1;
      for (const f of gridFreqs) {
        const x = ((Math.log10(f) - minLog) / (maxLog - minLog)) * (w - 16) + 8;
        ctx.beginPath();
        ctx.moveTo(x, 4);
        ctx.lineTo(x, h - 15);
        ctx.stroke();
      }

      const n = Math.min(this.modeFreqs.length, 64);

      // Ghost overtone comparison overlay for Workshop shape editing (§8.3)
      if (this.ghostFreqs && this.ghostFreqs.length > 0) {
        const ng = Math.min(this.ghostFreqs.length, 64);
        ctx.strokeStyle = 'rgba(148, 163, 184, 0.30)';
        ctx.lineWidth = 1.5;
        for (let i = 0; i < ng; i++) {
          const gf = Math.max(25, Math.min(18000, this.ghostFreqs[i]));
          const gx = ((Math.log10(gf) - minLog) / (maxLog - minLog)) * (w - 16) + 8;
          ctx.beginPath();
          ctx.moveTo(gx, h - 15);
          ctx.lineTo(gx, Math.max(8, h - 15 - (h - 23) * 0.58));
          ctx.stroke();
        }
      }

      // Permanent subtle full-height eigenfrequency reference guide lines
      ctx.strokeStyle = 'rgba(115, 137, 168, 0.16)';
      ctx.lineWidth = 1;
      for (let i = 0; i < n; i++) {
        const f = Math.max(25, Math.min(18000, this.modeFreqs[i]));
        const x = ((Math.log10(f) - minLog) / (maxLog - minLog)) * (w - 16) + 8;
        ctx.beginPath();
        ctx.moveTo(x, 4);
        ctx.lineTo(x, h - 15);
        ctx.stroke();
      }

      if (this.hoverCoupling && this.hoverCoupling.length > 0) {
        const nh = Math.min(n, this.hoverCoupling.length);
        ctx.strokeStyle = 'rgba(56, 232, 248, 0.34)';
        ctx.lineWidth = 3.6;
        for (let i = 0; i < nh; i++) {
          const hw = Math.max(0, Math.min(1, this.hoverCoupling[i]));
          if (hw < 0.04) continue;
          const x = this.barX(i, w);
          const barH = Math.max(5, (h - 23) * (0.14 + 0.78 * hw));
          ctx.beginPath();
          ctx.moveTo(x, h - 15);
          ctx.lineTo(x, h - 15 - barH);
          ctx.stroke();
        }
      }

      ctx.globalAlpha = this.viewMode === 'both' ? 0.80 : 1.0;
      for (let i = 0; i < n; i++) {
        const f = Math.max(25, Math.min(18000, this.modeFreqs[i]));
        const x = ((Math.log10(f) - minLog) / (maxLog - minLog)) * (w - 16) + 8;
        const e = Math.min(1.0, this.energy[i] * 6.5);
        const baseBar = Math.max(6, (h - 23) * (0.14 + 0.86 * e));

        const selected = i === this.selectedMode;
        const hovered = i === this.hoverMode;
        const inspectable = i < 16;
        if (selected) {
          ctx.fillStyle = 'rgba(244, 184, 96, 0.14)';
          ctx.fillRect(x - 5, 2, 10, h - 17);
        }
        ctx.strokeStyle = selected
          ? '#f4b860'
          : e > 0.08
            ? accent
            : hovered && inspectable
              ? accent
              : inspectable
                ? 'rgba(28, 107, 122, 0.9)'
                : 'rgba(28, 107, 122, 0.45)';
        ctx.lineWidth = selected || hovered ? 2.8 : e > 0.08 ? 2.2 : 1.3;
        ctx.beginPath();
        ctx.moveTo(x, h - 15);
        ctx.lineTo(x, h - 15 - baseBar);
        ctx.stroke();
      }
      ctx.globalAlpha = 1.0;

      ctx.fillStyle = '#7389a8';
      ctx.font = '9px "IBM Plex Sans", sans-serif';
      ctx.fillText('100Hz', 28, h - 4);
      ctx.fillText('1kHz', w * 0.56, h - 4);
      ctx.fillText('10kHz', w - 38, h - 4);
    }

    if (drawWave) {
      const topPad = 8;
      const botPad = drawModes ? 17 : 8;
      const plotH = Math.max(20, h - topPad - botPad);
      const midY = topPad + plotH * 0.5;

      // Center zero-axis
      ctx.strokeStyle = 'rgba(115, 137, 168, 0.25)';
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(6, midY);
      ctx.lineTo(w - 6, midY);
      ctx.stroke();

      // Smooth auto-gain oscilloscope trace with quadratic interpolation & soft edge fade
      const len = this.waveform.length;
      if (len > 1) {
        let blockMax = 0;
        for (let i = 0; i < len; i++) {
          const a = Math.abs(this.waveform[i]);
          if (a > blockMax) blockMax = a;
        }
        const targetGain = blockMax > 1e-4 ? Math.min(6.0, 0.88 / blockMax) : 1.0;
        this.waveEnvGain += (targetGain - this.waveEnvGain) * (targetGain < this.waveEnvGain ? 0.45 : 0.14);

        const grad = ctx.createLinearGradient(6, 0, w - 6, 0);
        const waveCol = this.viewMode === 'both' ? 'rgba(235, 168, 78, 0.95)' : accent;
        grad.addColorStop(0.0, 'rgba(235, 168, 78, 0.05)');
        grad.addColorStop(0.08, waveCol);
        grad.addColorStop(0.92, waveCol);
        grad.addColorStop(1.0, 'rgba(235, 168, 78, 0.05)');

        ctx.save();
        ctx.strokeStyle = this.viewMode === 'both' ? grad : accent;
        ctx.lineWidth = 1.65;
        ctx.lineJoin = 'round';
        ctx.lineCap = 'round';
        ctx.shadowColor = this.viewMode === 'both' ? 'rgba(235, 168, 78, 0.35)' : accent;
        ctx.shadowBlur = 4;

        const ptX = (idx: number) => 6 + (idx / (len - 1)) * (w - 12);
        const ptY = (idx: number) => {
          const s = Math.max(-1, Math.min(1, this.waveform[idx] * this.waveEnvGain));
          return midY - s * (plotH * 0.44);
        };

        ctx.beginPath();
        ctx.moveTo(ptX(0), ptY(0));
        for (let i = 1; i < len - 1; i++) {
          const x1 = ptX(i);
          const y1 = ptY(i);
          const mx = 0.5 * (x1 + ptX(i + 1));
          const my = 0.5 * (y1 + ptY(i + 1));
          ctx.quadraticCurveTo(x1, y1, mx, my);
        }
        ctx.lineTo(ptX(len - 1), ptY(len - 1));
        ctx.stroke();
        ctx.restore();
      }

      if (!drawModes) {
        ctx.fillStyle = '#7389a8';
        ctx.font = '9px "IBM Plex Sans", sans-serif';
        ctx.fillText('0.0 dBFS', 8, 13);
        ctx.fillText('ZERO-CROSS SCOPE', w - 92, h - 4);
      }
    }
  }
}
