/**
 * Offline 24x24 bespoke SVG icon registry (FormantForge studio vector language).
 * Unified stroke-width="1.6", optical corner radii, and subtle fill-opacity="0.14" depth planes.
 */
export type IconName =
  | 'undo'
  | 'redo'
  | 'reset-view'
  | 'trash'
  | 'copy'
  | 'rename'
  | 'shelf'
  | 'close'
  | 'play'
  | 'pause'
  | 'maximize'
  | 'settings'
  | 'lock'
  | 'lab'
  | 'perform'
  | 'workshop'
  | 'clay'
  | 'pen'
  | 'lathe'
  | 'hole'
  | 'rib'
  | 'support'
  | 'material'
  | 'strike'
  | 'save-shelf'
  | 'capture-sampler'
  | 'mirror'
  | 'exc-mallet'
  | 'exc-pick'
  | 'exc-bow'
  | 'exc-wind'
  | 'exc-reed'
  | 'vis-pbr'
  | 'vis-phase'
  | 'vis-chladni'
  | 'vis-wire'
  | 'cam-iso'
  | 'cam-top'
  | 'cam-side'
  | 'gizmo-360'
  | 'tutorial'
  | 'shape'
  | 'presets'
  | 'save-preset'
  | 'panel-right';

const ICON_PATHS: Record<IconName, string> = {
  undo: '<path d="M4 8v5h5"/><path d="M20 17a8.5 8.5 0 0 0-8.5-8.5c-3.1 0-5.8 1.6-7.3 4.2"/>',
  redo: '<path d="M20 8v5h-5"/><path d="M4 17a8.5 8.5 0 0 1 8.5-8.5c3.1 0 5.8 1.6 7.3 4.2"/>',
  'reset-view': '<path d="M20.5 12A8.5 8.5 0 1 1 18 6l2.5 2.5"/><path d="M20.5 3.5v5h-5"/>',
  trash: '<path d="M4 6.5h16"/><path d="M18.5 6.5V19a2 2 0 0 1-2 2h-9a2 2 0 0 1-2-2V6.5"/><path d="M9 6.5v-2A1.5 1.5 0 0 1 10.5 3h3A1.5 1.5 0 0 1 15 4.5v2"/><path d="M10 11v5.5M14 11v5.5"/>',
  copy: '<rect width="13" height="13" x="8.5" y="8.5" rx="2" fill="currentColor" fill-opacity="0.12"/><rect width="13" height="13" x="8.5" y="8.5" rx="2"/><path d="M5.5 15.5H4a1.5 1.5 0 0 1-1.5-1.5V4A1.5 1.5 0 0 1 4 2.5h10A1.5 1.5 0 0 1 15.5 4v1.5"/>',
  rename: '<path d="M12.5 20.5h8.5"/><path d="m16.2 3.8 4 4L7.8 20.2 3 21l.8-4.8Z" fill="currentColor" fill-opacity="0.12"/><path d="m16.2 3.8 4 4L7.8 20.2 3 21l.8-4.8Z"/>',
  shelf: '<rect width="7.5" height="7.5" x="3" y="3" rx="1.6" fill="currentColor" fill-opacity="0.14"/><rect width="7.5" height="7.5" x="3" y="3" rx="1.6"/><rect width="7.5" height="7.5" x="13.5" y="3" rx="1.6"/><rect width="7.5" height="7.5" x="13.5" y="13.5" rx="1.6" fill="currentColor" fill-opacity="0.14"/><rect width="7.5" height="7.5" x="13.5" y="13.5" rx="1.6"/><rect width="7.5" height="7.5" x="3" y="13.5" rx="1.6"/>',
  close: '<path d="M17.5 6.5 6.5 17.5"/><path d="m6.5 6.5 11 11"/>',
  play: '<polygon points="6.5 4 19.5 12 6.5 20 6.5 4" fill="currentColor" fill-opacity="0.18"/>',
  pause: '<rect x="6" y="4.5" width="4.2" height="15" rx="1.2" fill="currentColor" fill-opacity="0.16"/><rect x="13.8" y="4.5" width="4.2" height="15" rx="1.2" fill="currentColor" fill-opacity="0.16"/>',
  maximize: '<path d="M8.5 3.5H5A1.5 1.5 0 0 0 3.5 5v3.5M20.5 8.5V5A1.5 1.5 0 0 0 19 3.5h-3.5M3.5 15.5V19A1.5 1.5 0 0 0 5 20.5h3.5M15.5 20.5H19a1.5 1.5 0 0 0 1.5-1.5v-3.5"/>',
  settings:
    '<path d="M10.3 3.2h3.4l.6 2.1c.5.18.98.42 1.42.72l2.06-.66 1.7 2.94-1.56 1.5c.08.5.08 1.06 0 1.56l1.56 1.5-1.7 2.94-2.06-.66c-.44.3-.92.54-1.42.72l-.6 2.1h-3.4l-.6-2.1a5.8 5.8 0 0 1-1.42-.72l-2.06.66-1.7-2.94 1.56-1.5a5.6 5.6 0 0 1 0-1.56l-1.56-1.5 1.7-2.94 2.06.66c.44-.3.92-.54 1.42-.72l.6-2.1Z" fill="currentColor" fill-opacity="0.14"/>' +
    '<path d="M10.3 3.2h3.4l.6 2.1c.5.18.98.42 1.42.72l2.06-.66 1.7 2.94-1.56 1.5c.08.5.08 1.06 0 1.56l1.56 1.5-1.7 2.94-2.06-.66c-.44.3-.92.54-1.42.72l-.6 2.1h-3.4l-.6-2.1a5.8 5.8 0 0 1-1.42-.72l-2.06.66-1.7-2.94 1.56-1.5a5.6 5.6 0 0 1 0-1.56l-1.56-1.5 1.7-2.94 2.06.66c.44-.3.92-.54 1.42-.72l.6-2.1Z"/>' +
    '<circle cx="12" cy="12" r="3"/>',
  lock: '<rect width="17" height="10.5" x="3.5" y="10.5" rx="2.2" fill="currentColor" fill-opacity="0.14"/><rect width="17" height="10.5" x="3.5" y="10.5" rx="2.2"/><path d="M7.5 10.5V7a4.5 4.5 0 0 1 9 0v3.5"/>',
  lab: '<path d="M9.5 3v6.5L4.5 19a1.2 1.2 0 0 0 1.1 1.8h12.8a1.2 1.2 0 0 0 1.1-1.8L14.5 9.5V3"/><path d="M8 3h8"/><path d="M6.8 15.5h10.4" fill="currentColor" fill-opacity="0.14"/>',
  perform: '<path d="M9 17.5V5.2l11-2V15.5"/><circle cx="6.2" cy="17.5" r="2.8" fill="currentColor" fill-opacity="0.16"/><circle cx="17.2" cy="15.5" r="2.8" fill="currentColor" fill-opacity="0.16"/>',
  workshop: '<path d="M6.5 14.5C4.5 14.5 3 12.6 3 10.2C3 7 6.5 4 12 4C17.5 4 21 7 21 10.2C21 12.6 19.5 14.5 17.5 14.5C15.8 14.5 15.2 16 15.2 17.6C15.2 19.3 13.8 20.5 12 20.5C10.2 20.5 8.8 19.3 8.8 17.6C8.8 16 8.2 14.5 6.5 14.5Z" fill="currentColor" fill-opacity="0.12"/><circle cx="12" cy="11" r="2"/>',
  clay: '<path d="M4 16c3.5 0 4.5-6 8-6s4.5 6 8 6"/><path d="M12 3v4"/><path d="m9.5 5.5 2.5 2.5 2.5-2.5"/><path d="M5 20h14"/>',
  pen: '<path d="M17 3a2.83 2.83 0 1 1 4 4L7.5 20.5 2 22l1.5-5.5Z"/><path d="M3 19c3-3 7 2 11-1"/>',
  lathe: '<ellipse cx="12" cy="18.5" rx="7" ry="2.2" fill="currentColor" fill-opacity="0.14"/><path d="M8 18c.5-4.5 2.2-7.5 1.8-12.5h4.4C13.8 10.5 15.5 13.5 16 18"/><path d="M12 3v15.5"/>',
  hole: '<rect x="3.5" y="4.5" width="17" height="15" rx="3" fill="currentColor" fill-opacity="0.1"/><circle cx="12" cy="12" r="3.8"/>',
  rib: '<rect x="3.5" y="4.5" width="17" height="15" rx="2.5"/><path d="M6.5 16.5 17.5 7.5"/><path d="M11 17 17.5 11.5"/>',
  support: '<path d="M5 17h14"/><path d="M7 17v3M17 17v3"/><path d="M6 12c2.5-4 9.5-4 12 0"/><circle cx="7.5" cy="14.5" r="1.5"/><circle cx="16.5" cy="14.5" r="1.5"/>',
  material: '<path d="M4 8.5 12 4l8 4.5v7L12 20l-8-4.5Z" fill="currentColor" fill-opacity="0.12"/><path d="M4 8.5 12 13l8-4.5"/><path d="M12 13v7"/>',
  shape:
    '<path d="M12 3.5 19.5 7.8v8.4L12 20.5l-7.5-4.3V7.8L12 3.5Z" fill="currentColor" fill-opacity="0.14"/>' +
    '<path d="M12 3.5 19.5 7.8v8.4L12 20.5l-7.5-4.3V7.8L12 3.5Z"/>' +
    '<path d="M4.5 7.8 12 12l7.5-4.2M12 12v8.5" opacity="0.72"/>',
  presets:
    '<rect x="3.5" y="4" width="7" height="7" rx="1.6" fill="currentColor" fill-opacity="0.18"/>' +
    '<rect x="3.5" y="4" width="7" height="7" rx="1.6"/>' +
    '<rect x="13.5" y="4" width="7" height="7" rx="1.6"/>' +
    '<rect x="3.5" y="13" width="7" height="7" rx="1.6"/>' +
    '<rect x="13.5" y="13" width="7" height="7" rx="1.6" fill="currentColor" fill-opacity="0.14"/>' +
    '<rect x="13.5" y="13" width="7" height="7" rx="1.6"/>',
  strike: '<path d="m14.5 9.5-8 8"/><circle cx="16.5" cy="7.5" r="3" fill="currentColor" fill-opacity="0.2"/><path d="M6 18.5 4 20.5"/><path d="M11 20c3-1 7-1 9-4"/>',
  'save-shelf': '<path d="M4 15v3a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-3"/><path d="M12 4v10"/><path d="m8 10 4 4 4-4"/>',
  'capture-sampler': '<rect x="3" y="13" width="18" height="7" rx="1.5" fill="currentColor" fill-opacity="0.12"/><path d="M7.5 13v4M12 13v4M16.5 13v4M12 4v6"/><circle cx="12" cy="4" r="2"/>',
  mirror: '<path d="M12 3v18"/><path d="M8 7 3 12l5 5V7Z" fill="currentColor" fill-opacity="0.14"/><path d="M16 7l5 5-5 5V7Z"/>',

  // Exciter Mode Custom Icons (24x24 optical grid)
  'exc-mallet':
    '<circle cx="17" cy="6.5" r="3.4" fill="currentColor" fill-opacity="0.26"/>' +
    '<circle cx="17" cy="6.5" r="3.4"/>' +
    '<path d="M14.4 9.1 5.2 18.3a1.2 1.2 0 0 0 1.7 1.7l9.2-9.2"/>' +
    '<path d="M11.2 3.2c2.4-1 5-.8 7 .5" opacity="0.72"/>' +
    '<path d="M13 18.2c2.3-1 4.8-1 7 0" opacity="0.58"/>',
  'exc-pick':
    '<path d="M12 3.8c4.1 0 7.2 2.2 6.8 5.6-.4 4.2-3.9 8.4-6.8 10.8-2.9-2.4-6.4-6.6-6.8-10.8C4.8 6 7.9 3.8 12 3.8Z" fill="currentColor" fill-opacity="0.2"/>' +
    '<path d="M12 3.8c4.1 0 7.2 2.2 6.8 5.6-.4 4.2-3.9 8.4-6.8 10.8-2.9-2.4-6.4-6.6-6.8-10.8C4.8 6 7.9 3.8 12 3.8Z"/>' +
    '<path d="M9.4 8.2h5.2M10.2 10.8h3.6" opacity="0.78"/>' +
    '<path d="M3 16.8c2-.9 3.8.9 5.6 0M15.4 16.8c1.8.9 3.6-.9 5.6 0" opacity="0.65"/>',
  'exc-bow':
    '<path d="M4.5 18.8 19.2 4.1" stroke-width="1.85"/>' +
    '<path d="M6.4 19.8 20.1 6.1" stroke-width="1.05" opacity="0.82"/>' +
    '<path d="M19.2 4.1c1.1-.7 2-.3 1.9.7-.1.8-.8 1.5-1.3 1.2" fill="currentColor" fill-opacity="0.22"/>' +
    '<path d="m4.2 18.4 1.8 1.8 2-.9-1.8-1.8Z" fill="currentColor" fill-opacity="0.34"/>' +
    '<path d="M4 10c2.7 1.3 4.8 3.4 6 6" opacity="0.58" stroke-dasharray="2 2"/>',
  'exc-wind':
    '<path d="M3 8.2h11.4a2.6 2.6 0 1 0-2.4-3.6"/>' +
    '<path d="M3 12h15.5a2.4 2.4 0 1 1-2.2 3.3"/>' +
    '<path d="M4.5 15.8h7.8a2 2 0 1 1-1.8 2.8"/>' +
    '<path d="M3 12c2.2-1.6 3.8-1.6 6 0" opacity="0.52"/>',
  'exc-reed':
    '<path d="M6.2 4.2 15.8 10.4c1.2.8 1.8 2 1.5 3.3l-.7 2.8a1.4 1.4 0 0 1-1.8 1L4.8 14.3Z" fill="currentColor" fill-opacity="0.18"/>' +
    '<path d="M6.2 4.2 15.8 10.4c1.2.8 1.8 2 1.5 3.3l-.7 2.8a1.4 1.4 0 0 1-1.8 1L4.8 14.3Z"/>' +
    '<path d="m6 14.6 8.5 2.6"/>' +
    '<path d="M18.6 8.4c1.2 1.4 1.7 3.2 1.3 5M21 6.8c1.6 2.2 2.1 5 1.5 7.8" opacity="0.72"/>',

  // Viewport Dock Icons (7 unmistakable 17px silhouettes)
  'vis-pbr':
    '<circle cx="12" cy="12" r="8" fill="currentColor" fill-opacity="0.14"/>' +
    '<circle cx="12" cy="12" r="8"/>' +
    '<path d="M8.4 7.6a5.2 5.2 0 0 1 6.2-.2" stroke-width="1.85"/>' +
    '<circle cx="9" cy="9" r="1.4" fill="currentColor" stroke="none"/>' +
    '<path d="M7.5 16.2c2.8 1.8 6.4 1.8 9-.3" opacity="0.45"/>',
  'vis-phase':
    '<path d="M3 12h18" opacity="0.32"/>' +
    '<path d="M3.5 12c2.2-6.5 5.8-6.5 8.5 0 2.7 6.5 6.3 6.5 8.5 0" fill="currentColor" fill-opacity="0.18"/>' +
    '<path d="M3.5 12c2.2-6.5 5.8-6.5 8.5 0 2.7 6.5 6.3 6.5 8.5 0" stroke-width="1.8"/>' +
    '<path d="M7.75 7.2v2.4M6.55 8.4h2.4M15.1 15.6h2.4" stroke-width="1.45"/>',
  'vis-chladni':
    '<rect x="4" y="4" width="16" height="16" rx="2.4" fill="currentColor" fill-opacity="0.1"/>' +
    '<rect x="4" y="4" width="16" height="16" rx="2.4"/>' +
    '<path d="M5.5 6c3.8 3.2 3.8 8.8 0 12M18.5 6c-3.8 3.2-3.8 8.8 0 12"/>' +
    '<path d="M12 4.5v15M4.5 12h15" opacity="0.5"/>',
  'vis-wire':
    '<path d="M4 17 9.5 5l10.5 3.5L15 19.5Z" fill="currentColor" fill-opacity="0.1"/>' +
    '<path d="M4 17 9.5 5l10.5 3.5L15 19.5Z"/>' +
    '<path d="M9.5 5 15 19.5M4 17l16-8.5M7 11h11"/>',
  'cam-iso':
    '<path d="M12 3.8 19.2 8v8L12 20.2 4.8 16V8Z" fill="currentColor" fill-opacity="0.14"/>' +
    '<path d="M12 3.8 19.2 8v8L12 20.2 4.8 16V8Z"/>' +
    '<path d="M4.8 8 12 12.2 19.2 8M12 12.2v8"/>',
  'cam-top':
    '<circle cx="12" cy="12" r="7.8" fill="currentColor" fill-opacity="0.12"/>' +
    '<circle cx="12" cy="12" r="7.8"/>' +
    '<circle cx="12" cy="12" r="2.8"/>' +
    '<path d="M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3" stroke-width="1.6"/>',
  'cam-side':
    '<path d="M3.5 17.5h17" stroke-width="1.8"/>' +
    '<path d="M4.5 14.5c2.2-5 5.2-7 7.5-7s5.3 2 7.5 7Z" fill="currentColor" fill-opacity="0.22"/>' +
    '<path d="M4.5 14.5c2.2-5 5.2-7 7.5-7s5.3 2 7.5 7Z"/>' +
    '<path d="M12 7.5V4M9.8 5.2 12 3l2.2 2.2" opacity="0.68"/>',

  'save-preset':
    '<path d="M5 3.5h10.8L19.5 7.2V19a1.5 1.5 0 0 1-1.5 1.5H5A1.5 1.5 0 0 1 3.5 19V5A1.5 1.5 0 0 1 5 3.5Z" fill="currentColor" fill-opacity="0.14"/>' +
    '<path d="M5 3.5h10.8L19.5 7.2V19a1.5 1.5 0 0 1-1.5 1.5H5A1.5 1.5 0 0 1 3.5 19V5A1.5 1.5 0 0 1 5 3.5Z"/>' +
    '<path d="M7.5 3.5v4.8h7.5V3.5M7 20.5v-6.5h10v6.5"/>',
  'panel-right':
    '<rect x="3.5" y="4.5" width="17" height="15" rx="2.2" fill="currentColor" fill-opacity="0.1"/>' +
    '<rect x="3.5" y="4.5" width="17" height="15" rx="2.2"/>' +
    '<path d="M14.5 4.5v15"/><path d="M16.8 9.2h1.7M16.8 12.2h1.7M16.8 15.2h1.7" opacity="0.72"/>',

  // On-object 360-deg Exciter Orientation Gizmo & Tutorials
  'gizmo-360':
    '<ellipse cx="12" cy="13.5" rx="8.5" ry="3.6" fill="currentColor" fill-opacity="0.12"/>' +
    '<path d="M20.5 13.5c0 2-3.8 3.6-8.5 3.6s-8.5-1.6-8.5-3.6c0-1.6 2.5-3 6-3.4"/>' +
    '<path d="M12 13.5V4.2M9.4 6.8 12 4.2l2.6 2.6"/>' +
    '<path d="m17.5 10.6 2.8 1.2-1.2 2.8"/>' +
    '<circle cx="12" cy="13.5" r="2" fill="currentColor" stroke="none"/>',
  tutorial:
    '<rect x="3" y="4.5" width="18" height="13.5" rx="2.2" fill="currentColor" fill-opacity="0.12"/>' +
    '<rect x="3" y="4.5" width="18" height="13.5" rx="2.2"/>' +
    '<polygon points="10.2 8.5 15.8 11.2 10.2 14 10.2 8.5" fill="currentColor" fill-opacity="0.45"/>' +
    '<path d="M7.5 20.5h9"/>'
};

export function iconSvg(name: IconName, size = 15): string {
  return `<svg class="ff-icon" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${ICON_PATHS[name]}</svg>`;
}

export function createIconEl(name: IconName, size = 15): SVGSVGElement {
  const wrap = document.createElement('div');
  wrap.innerHTML = iconSvg(name, size);
  return wrap.firstElementChild as SVGSVGElement;
}
