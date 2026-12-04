// Product version, read at build time from the root CMakeLists.txt `project(FormantForge VERSION x.y.z)`
// (see vite.config.ts), so the UI, the plugin binaries and the installer never disagree.
declare const __APP_VERSION__: string;

export const APP_VERSION: string = typeof __APP_VERSION__ === 'string' ? __APP_VERSION__ : 'dev';
