// Pass-through-free tap: receives the synth output as input and forwards PCM chunks to the main thread.
class FormantRecorderProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.recording = false;
    this.port.onmessage = (ev) => {
      if (ev.data.type === 'start') this.recording = true;
      else if (ev.data.type === 'stop') {
        this.recording = false;
        this.port.postMessage({ type: 'stopped' });
      }
    };
  }

  process(inputs) {
    if (!this.recording) return true;
    const input = inputs[0];
    if (!input || input.length === 0) return true;
    const l = input[0];
    const r = input[1] || input[0];
    const outL = new Float32Array(l.length);
    const outR = new Float32Array(l.length);
    outL.set(l);
    outR.set(r);
    this.port.postMessage({ type: 'chunk', l: outL, r: outR }, [outL.buffer, outR.buffer]);
    return true;
  }
}

registerProcessor('ff-recorder-processor', FormantRecorderProcessor);
