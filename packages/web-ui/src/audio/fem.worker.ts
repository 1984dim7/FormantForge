let femModulePromise: Promise<any> | null = null;
let wasmBaseUrl = '/wasm/';

async function getFemModule() {
  if (!femModulePromise) {
    const jsUrl = `${wasmBaseUrl}formant_fem.js`;
    const mod = await import(/* @vite-ignore */ jsUrl);
    const factory = mod.default || mod;
    femModulePromise = factory({
      locateFile: (path: string) => `${wasmBaseUrl}${path}`
    });
  }
  return femModulePromise;
}

self.onmessage = async (event: MessageEvent) => {
  const { id, type, payload } = event.data;
  try {
    if (payload?.wasmBaseUrl) {
      wasmBaseUrl = payload.wasmBaseUrl;
    }
    const fem = await getFemModule();
    if (type === 'get-presets') {
      const jsonStr: string = fem.getFactoryPresetsJson();
      self.postMessage({ id, ok: true, result: JSON.parse(jsonStr) });
    } else if (type === 'solve-spec') {
      const res = fem.solveParametricSpec(JSON.stringify(payload.spec));
      self.postMessage({ id, ok: true, result: res });
    } else if (type === 'solve-custom-mesh') {
      const res = fem.solveCustomMeshBuffer(
        payload.bytes,
        payload.filename,
        JSON.stringify(payload.spec)
      );
      self.postMessage({ id, ok: true, result: res });
    }
  } catch (err) {
    self.postMessage({ id, ok: false, error: String(err) });
  }
};
