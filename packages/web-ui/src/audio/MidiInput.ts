export interface MidiCallbacks {
  onNoteOn: (note: number, velocity: number) => void;
  onNoteOff: (note: number) => void;
  onSustain: (down: boolean) => void;
  /** Normalized -1..1 */
  onPitchBend: (value: number) => void;
  onStatus: (text: string, connected: boolean) => void;
}

type MidiNav = Navigator & { requestMIDIAccess?: () => Promise<MIDIAccess> };

/** Subscribes to all WebMIDI inputs. Never throws; silently no-ops when unsupported or denied. */
export async function startWebMidi(cb: MidiCallbacks): Promise<void> {
  try {
    const nav = navigator as MidiNav;
    if (typeof nav.requestMIDIAccess !== 'function') return;
    const access = await nav.requestMIDIAccess();

    const onMessage = (ev: MIDIMessageEvent) => {
      const d = ev.data;
      if (!d || d.length < 2) return;
      const status = d[0] & 0xf0;
      const d1 = d[1] & 0x7f;
      const d2 = d.length > 2 ? d[2] & 0x7f : 0;
      try {
        if (status === 0x90 && d2 > 0) cb.onNoteOn(d1, Math.max(0.02, d2 / 127));
        else if (status === 0x80 || status === 0x90) cb.onNoteOff(d1);
        else if (status === 0xb0 && d1 === 64) cb.onSustain(d2 >= 64);
        else if (status === 0xb0 && d1 === 123) cb.onSustain(false);
        else if (status === 0xe0) cb.onPitchBend(((d2 << 7) | d1) / 8192 - 1);
      } catch {
        /* never let a handler error break MIDI delivery */
      }
    };

    const refresh = () => {
      const names: string[] = [];
      access.inputs.forEach((input) => {
        input.onmidimessage = onMessage;
        if (input.state !== 'disconnected') names.push(input.name || 'MIDI');
      });
      cb.onStatus(names.length ? `MIDI: ${names.join(', ')}` : 'MIDI: no device', names.length > 0);
    };
    access.onstatechange = refresh;
    refresh();
  } catch {
    /* unsupported or permission denied: ignore */
  }
}
