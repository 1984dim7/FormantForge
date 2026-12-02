class FormantWorkletProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.wasm = null;
    this.memory = null;
    this.ready = false;
    this.fxEnabled = false;
    this.visCounter = 0;

    this.port.onmessage = async (event) => {
      const msg = event.data;
      if (msg.type === 'init-wasm') {
        try {
          const imports = {
            wasi_snapshot_preview1: {
              proc_exit: () => {},
              fd_write: () => 0,
              fd_close: () => 0,
              fd_seek: () => 0,
              environ_sizes_get: () => 0,
              environ_get: () => 0
            },
            env: {
              emscripten_notify_memory_growth: () => {}
            }
          };
          const { instance } = await WebAssembly.instantiate(msg.wasmBytes, imports);
          this.wasm = instance.exports;
          this.memory = this.wasm.memory;
          this.wasm.wasm_dsp_init(sampleRate);
          this.ready = true;
          this.port.postMessage({ type: 'ready' });
        } catch (err) {
          this.port.postMessage({ type: 'error', message: String(err) });
        }
      } else if (!this.ready) {
        return;
      } else if (msg.type === 'load-bank') {
        const f32Ptr = this.wasm.wasm_dsp_get_upload_f32_ptr();
        const u16Ptr = this.wasm.wasm_dsp_get_upload_u16_ptr();
        const heapF32 = new Float32Array(this.memory.buffer, f32Ptr, msg.f32.length);
        const heapU16 = new Uint16Array(this.memory.buffer, u16Ptr, msg.u16.length);
        heapF32.set(msg.f32);
        heapU16.set(msg.u16);
        this.wasm.wasm_dsp_commit_bank(
          msg.numModes,
          msg.numVertices,
          msg.numSpatialSlots,
          msg.bridgeSlot,
          msg.meanFreqHz
        );
      } else if (msg.type === 'param') {
        this.wasm.wasm_dsp_set_param(msg.id, msg.value);
      } else if (msg.type === 'note-on') {
        this.wasm.wasm_dsp_note_on(msg.note, msg.velocity, msg.vertexId ?? -1);
      } else if (msg.type === 'note-off') {
        this.wasm.wasm_dsp_note_off(msg.note);
      } else if (msg.type === 'strike-vertex') {
        this.wasm.wasm_dsp_strike_vertex(msg.vertexId, msg.velocity, msg.midiNote ?? -1);
      } else if (msg.type === 'sustain') {
        this.wasm.wasm_dsp_sustain(msg.down ? 1 : 0);
      } else if (msg.type === 'all-notes-off') {
        this.wasm.wasm_dsp_all_notes_off();
      } else if (msg.type === 'set-fx-mode') {
        this.fxEnabled = Boolean(msg.enabled);
      } else if (msg.type === 'capture-sweet-spot') {
        const ok = this.wasm.wasm_dsp_capture_sweet_spot(msg.rootNote ?? 60, msg.velocity ?? 0.92);
        const numFrames = ok ? this.wasm.wasm_dsp_get_sampler_frames() : 0;
        const rootNote = ok ? this.wasm.wasm_dsp_get_sampler_root() : (msg.rootNote ?? 60);
        const sr = this.wasm.wasm_dsp_get_sampler_sr() || sampleRate;
        this.port.postMessage({
          type: 'capture-result',
          requestId: msg.requestId,
          ok: ok === 1,
          numFrames,
          sampleRate: sr,
          rootNote
        });
      } else if (msg.type === 'export-sampler-wav') {
        const numFrames = this.wasm.wasm_dsp_get_sampler_frames();
        const lPtr = this.wasm.wasm_dsp_get_sampler_l_ptr();
        const rPtr = this.wasm.wasm_dsp_get_sampler_r_ptr();
        const sr = this.wasm.wasm_dsp_get_sampler_sr() || sampleRate;
        const rootNote = this.wasm.wasm_dsp_get_sampler_root();
        if (numFrames > 0 && lPtr && rPtr) {
          const heap = new Float32Array(this.wasm.memory.buffer);
          const lCopy = heap.slice(lPtr >> 2, (lPtr >> 2) + numFrames);
          const rCopy = heap.slice(rPtr >> 2, (rPtr >> 2) + numFrames);
          this.port.postMessage({
            type: 'sampler-pcm',
            requestId: msg.requestId,
            left: lCopy.buffer,
            right: rCopy.buffer,
            numFrames,
            sampleRate: sr,
            rootNote
          }, [lCopy.buffer, rCopy.buffer]);
        } else {
          this.port.postMessage({
            type: 'sampler-pcm',
            requestId: msg.requestId,
            numFrames: 0,
            sampleRate: sr,
            rootNote
          });
        }
      }
    };
  }

  process(inputs, outputs) {
    const output = outputs[0];
    if (!output || output.length === 0) return true;
    const chL = output[0];
    const chR = output[1] || output[0];
    const numFrames = chL.length;

    if (!this.ready || !this.wasm) {
      chL.fill(0);
      if (chR !== chL) chR.fill(0);
      return true;
    }

    if (this.fxEnabled && this.wasm.wasm_dsp_process_fx) {
      const inPtrL = this.wasm.wasm_dsp_get_in_l_ptr();
      const inPtrR = this.wasm.wasm_dsp_get_in_r_ptr();
      const inViewL = new Float32Array(this.memory.buffer, inPtrL, numFrames);
      const inViewR = new Float32Array(this.memory.buffer, inPtrR, numFrames);
      const inBus = inputs[0];
      if (inBus && inBus.length > 0 && inBus[0]) {
        inViewL.set(inBus[0].subarray(0, numFrames));
        const srcR = inBus[1] || inBus[0];
        inViewR.set(srcR.subarray(0, numFrames));
      } else {
        inViewL.fill(0);
        inViewR.fill(0);
      }
      this.wasm.wasm_dsp_process_fx(numFrames);
    } else {
      this.wasm.wasm_dsp_process(numFrames);
    }
    const ptrL = this.wasm.wasm_dsp_get_out_l_ptr();
    const ptrR = this.wasm.wasm_dsp_get_out_r_ptr();
    const viewL = new Float32Array(this.memory.buffer, ptrL, numFrames);
    const viewR = new Float32Array(this.memory.buffer, ptrR, numFrames);
    chL.set(viewL);
    if (chR !== chL) chR.set(viewR);

    // Emit visual telemetry at ~60 Hz (every ~6 audio blocks at 48kHz/128)
    this.visCounter++;
    if (this.visCounter >= 6) {
      this.visCounter = 0;
      const visPtr = this.wasm.wasm_dsp_get_visual_ptr();
      const visArr = new Float32Array(this.memory.buffer, visPtr, 196);
      const modeEnergy = visArr.slice(0, 64);
      const waveform = visArr.slice(68, 196);
      this.port.postMessage(
        {
          type: 'telemetry',
          modeEnergy,
          activeModeCount: visArr[64] | 0,
          lastStrikeVertex: visArr[65] | 0,
          strikeFlash: visArr[66],
          peakLevel: visArr[67],
          waveform
        },
        [modeEnergy.buffer, waveform.buffer]
      );
    }
    return true;
  }
}

registerProcessor('formant-worklet-processor', FormantWorkletProcessor);
