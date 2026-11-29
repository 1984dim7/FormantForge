export interface KeyboardCallbacks {
  onNoteOn: (midiNote: number, velocity: number) => void;
  onNoteOff: (midiNote: number) => void;
}

const WHITE_OFFSETS = [0, 2, 4, 5, 7, 9, 11];
const BLACK_MAP: Record<number, number> = { 0: 1, 1: 3, 3: 6, 4: 8, 5: 10 };
const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];

const QWERTY_MAP: Record<string, number> = {
  KeyZ: 0, KeyS: 1, KeyX: 2, KeyD: 3, KeyC: 4, KeyV: 5, KeyG: 6, KeyB: 7, KeyH: 8, KeyN: 9, KeyJ: 10, KeyM: 11,
  KeyQ: 12, Digit2: 13, KeyW: 14, Digit3: 15, KeyE: 16, KeyR: 17, Digit5: 18, KeyT: 19, Digit6: 20, KeyY: 21, Digit7: 22, KeyU: 23, KeyI: 24
};

export class PianoKeyboard {
  private container: HTMLElement;
  private cb: KeyboardCallbacks;
  private baseOctave = 3; // C3 = MIDI 48
  /** Full octaves shown before the trailing C–G fifth (2 on desktop, 1 on phones). */
  private numOctaves = 2;
  private keyEls = new Map<number, HTMLElement>();
  private noteRefCounts = new Map<number, number>();
  private pointerNotes = new Map<number, number>();
  private octaveLabelEl: HTMLElement | null = null;

  constructor(container: HTMLElement, cb: KeyboardCallbacks) {
    this.container = container;
    this.cb = cb;
    this.render();
    this.bindGlobalInputs();
  }

  setOctaveLabel(el: HTMLElement): void {
    this.octaveLabelEl = el;
    this.updateOctaveLabel();
  }

  shiftOctave(delta: number): void {
    this.releaseAll();
    this.baseOctave = Math.max(1, Math.min(6, this.baseOctave + delta));
    this.render();
    this.updateOctaveLabel();
  }

  /** Compact (phone) layout shows one octave + a fifth so keys stay finger-sized. */
  setCompact(compact: boolean): void {
    const span = compact ? 1 : 2;
    if (span === this.numOctaves) return;
    this.releaseAll();
    this.numOctaves = span;
    this.render();
    this.updateOctaveLabel();
  }

  private updateOctaveLabel(): void {
    if (this.octaveLabelEl) {
      this.octaveLabelEl.textContent = `C${this.baseOctave}–G${this.baseOctave + this.numOctaves}`;
    }
  }

  render(): void {
    this.container.innerHTML = '';
    this.keyEls.clear();

    const startMidi = (this.baseOctave + 1) * 12; // C3 = 48
    const whiteCount = this.numOctaves * 7 + 5; // Up to G of the last octave

    const whiteNotes: number[] = [];
    for (let i = 0; i < whiteCount; i++) {
      const oct = Math.floor(i / 7);
      const deg = i % 7;
      const midi = startMidi + oct * 12 + WHITE_OFFSETS[deg];
      whiteNotes.push(midi);

      const el = document.createElement('div');
      el.className = 'ff-key-white';
      el.dataset.midi = String(midi);
      const noteName = NOTE_NAMES[midi % 12];
      const octNum = Math.floor(midi / 12) - 1;
      el.textContent = noteName === 'C' ? `C${octNum}` : '';
      this.attachKeyEvents(el, midi);
      this.container.appendChild(el);
      this.keyEls.set(midi, el);
    }

    // Black keys overlaid accurately
    for (let i = 0; i < whiteCount - 1; i++) {
      const deg = i % 7;
      const semi = BLACK_MAP[deg];
      if (semi === undefined) continue;
      const oct = Math.floor(i / 7);
      const midi = startMidi + oct * 12 + semi;
      const el = document.createElement('div');
      el.className = 'ff-key-black';
      el.dataset.midi = String(midi);

      const leftPct = ((i + 0.68) / whiteCount) * 100;
      const widthPct = (0.64 / whiteCount) * 100;
      el.style.left = `${leftPct}%`;
      el.style.width = `${widthPct}%`;
      this.attachKeyEvents(el, midi);
      this.container.appendChild(el);
      this.keyEls.set(midi, el);
    }
  }

  private attachKeyEvents(el: HTMLElement, midi: number): void {
    el.addEventListener('pointerdown', (ev) => {
      ev.preventDefault();
      const prev = this.pointerNotes.get(ev.pointerId);
      if (prev !== undefined && prev !== midi) {
        this.triggerNoteOff(prev);
      }
      const rect = el.getBoundingClientRect();
      const relY = Math.max(0.25, Math.min(1.0, (ev.clientY - rect.top) / Math.max(rect.height, 1)));
      const pressure = ev.pressure > 0 && ev.pressure !== 0.5 ? ev.pressure : relY;
      this.pointerNotes.set(ev.pointerId, midi);
      this.triggerNoteOn(midi, Math.max(0.25, Math.min(1.0, 0.35 + 0.65 * pressure)));
    });

    el.addEventListener('pointerenter', (ev) => {
      if (!this.pointerNotes.has(ev.pointerId)) return;
      const prev = this.pointerNotes.get(ev.pointerId);
      if (prev === midi) return;
      if (prev !== undefined) this.triggerNoteOff(prev);
      this.pointerNotes.set(ev.pointerId, midi);
      this.triggerNoteOn(midi, 0.78);
    });
  }

  triggerNoteOn(midi: number, velocity: number): void {
    const count = this.noteRefCounts.get(midi) ?? 0;
    this.noteRefCounts.set(midi, count + 1);
    if (count === 0) {
      this.keyEls.get(midi)?.classList.add('active');
      this.cb.onNoteOn(midi, velocity);
    }
  }

  triggerNoteOff(midi: number): void {
    const count = this.noteRefCounts.get(midi) ?? 0;
    if (count <= 0) return;
    if (count === 1) {
      this.noteRefCounts.delete(midi);
      this.keyEls.get(midi)?.classList.remove('active');
      this.cb.onNoteOff(midi);
    } else {
      this.noteRefCounts.set(midi, count - 1);
    }
  }

  releaseAll(): void {
    this.pointerNotes.clear();
    for (const n of Array.from(this.noteRefCounts.keys())) {
      this.noteRefCounts.delete(n);
      this.keyEls.get(n)?.classList.remove('active');
      this.cb.onNoteOff(n);
    }
  }

  private bindGlobalInputs(): void {
    const releasePointer = (ev: PointerEvent) => {
      const midi = this.pointerNotes.get(ev.pointerId);
      if (midi !== undefined) {
        this.pointerNotes.delete(ev.pointerId);
        this.triggerNoteOff(midi);
      }
    };
    window.addEventListener('pointerup', releasePointer);
    window.addEventListener('pointercancel', releasePointer);

    window.addEventListener('keydown', (ev) => {
      if (ev.repeat || ev.target instanceof HTMLInputElement || ev.target instanceof HTMLSelectElement) return;
      const offset = QWERTY_MAP[ev.code];
      if (offset !== undefined) {
        const midi = (this.baseOctave + 1) * 12 + offset;
        this.triggerNoteOn(midi, 0.85);
      }
    });

    window.addEventListener('keyup', (ev) => {
      const offset = QWERTY_MAP[ev.code];
      if (offset !== undefined) {
        const midi = (this.baseOctave + 1) * 12 + offset;
        this.triggerNoteOff(midi);
      }
    });
  }
}
