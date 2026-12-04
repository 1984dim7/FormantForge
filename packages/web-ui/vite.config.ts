import { readFileSync } from 'node:fs';
import { defineConfig } from 'vite';

// Single source of the product version: the root CMakeLists.txt.
const cmake = readFileSync(new URL('../../CMakeLists.txt', import.meta.url), 'utf8');
const appVersion = /project\(FormantForge VERSION ([0-9.]+)/.exec(cmake)?.[1] ?? 'dev';

export default defineConfig({
  base: './',
  define: {
    __APP_VERSION__: JSON.stringify(appVersion)
  },
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    target: 'es2022',
    assetsInlineLimit: 0
  },
  worker: {
    format: 'es'
  },
  server: {
    headers: {
      'Cross-Origin-Opener-Policy': 'same-origin',
      'Cross-Origin-Embedder-Policy': 'require-corp'
    }
  }
});
