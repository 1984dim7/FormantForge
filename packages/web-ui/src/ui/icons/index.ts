/**
 * Offline 24x24 SVG icon registry (Lucide ISC + FormantForge custom tool icons).
 * All strokes are unified at stroke-width="1.75" without external CDNs or OS emojis.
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
  | 'mirror';

const ICON_PATHS: Record<IconName, string> = {
  // Lucide common icons
  undo: '<path d="M3 7v6h6"/><path d="M21 17a9 9 0 0 0-9-9 9 9 0 0 0-6 2.3L3 13"/>',
  redo: '<path d="M21 7v6h-6"/><path d="M3 17a9 9 0 0 1 9-9 9 9 0 0 1 6 2.3l3 2.7"/>',
  'reset-view': '<path d="M21 12a9 9 0 1 1-9-9c2.52 0 4.93 1 6.74 2.74L21 8"/><path d="M21 3v5h-5"/>',
  trash: '<path d="M3 6h18"/><path d="M19 6v14c0 1-1 2-2 2H7c-1 0-2-1-2-2V6"/><path d="M8 6V4c0-1 1-2 2-2h4c1 0 2 1 2 2v2"/>',
  copy: '<rect width="14" height="14" x="8" y="8" rx="2" ry="2"/><path d="M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2"/>',
  rename: '<path d="M12 20h9"/><path d="M16.5 3.5a2.12 2.12 0 0 1 3 3L7 19l-4 1 1-4Z"/>',
  shelf: '<rect width="7" height="7" x="3" y="3" rx="1"/><rect width="7" height="7" x="14" y="3" rx="1"/><rect width="7" height="7" x="14" y="14" rx="1"/><rect width="7" height="7" x="3" y="14" rx="1"/>',
  close: '<path d="M18 6 6 18"/><path d="m6 6 12 12"/>',
  play: '<polygon points="6 3 20 12 6 21 6 3"/>',
  pause: '<rect x="6" y="4" width="4" height="16" rx="1"/><rect x="14" y="4" width="4" height="16" rx="1"/>',
  maximize: '<path d="M8 3H5a2 2 0 0 0-2 2v3"/><path d="M21 8V5a2 2 0 0 0-2-2h-3"/><path d="M3 16v3a2 2 0 0 0 2 2h3"/><path d="M16 21h3a2 2 0 0 0 2-2v-3"/>',
  settings: '<path d="M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2v-.18a2 2 0 0 1 1-1.73l.43-.25a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74v-.5a2 2 0 0 1 1-1.74l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2z"/><circle cx="12" cy="12" r="3"/>',
  lock: '<rect width="18" height="11" x="3" y="11" rx="2" ry="2"/><path d="M7 11V7a5 5 0 0 1 10 0v4"/>',
  lab: '<path d="M10 2v7.527a2 2 0 0 1-.211.896L4.72 20.55a1 1 0 0 0 .9 1.45h12.76a1 1 0 0 0 .9-1.45l-5.069-10.127A2 2 0 0 1 14 9.527V2"/><path d="M8.5 2h7"/><path d="M7 16h10"/>',
  perform: '<path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/>',

  // Custom FormantForge Shape Workshop icons (24x24 physical tool motifs)
  workshop: '<path d="M6.5 14.5C4.5 14.5 3 12.6 3 10.2C3 7 6.5 4 12 4C17.5 4 21 7 21 10.2C21 12.6 19.5 14.5 17.5 14.5C15.8 14.5 15.2 16 15.2 17.6C15.2 19.3 13.8 20.5 12 20.5C10.2 20.5 8.8 19.3 8.8 17.6C8.8 16 8.2 14.5 6.5 14.5Z"/><circle cx="12" cy="11" r="2"/>',
  clay: '<path d="M4 16c3.5 0 4.5-6 8-6s4.5 6 8 6"/><path d="M12 3v4"/><path d="m9.5 5.5 2.5 2.5 2.5-2.5"/><path d="M5 20h14"/>',
  pen: '<path d="M17 3a2.83 2.83 0 1 1 4 4L7.5 20.5 2 22l1.5-5.5Z"/><path d="M3 19c3-3 7 2 11-1"/>',
  lathe: '<ellipse cx="12" cy="18.5" rx="7" ry="2.2"/><path d="M8 18c.5-4.5 2.2-7.5 1.8-12.5h4.4C13.8 10.5 15.5 13.5 16 18"/><path d="M12 3v15.5"/>',
  hole: '<rect x="3.5" y="4.5" width="17" height="15" rx="3"/><circle cx="12" cy="12" r="3.8"/>',
  rib: '<rect x="3.5" y="4.5" width="17" height="15" rx="2.5"/><path d="M6.5 16.5 17.5 7.5"/><path d="M11 17 17.5 11.5"/>',
  support: '<path d="M5 17h14"/><path d="M7 17v3"/><path d="M17 17v3"/><path d="M6 12c2.5-4 9.5-4 12 0"/><circle cx="7.5" cy="14.5" r="1.5"/><circle cx="16.5" cy="14.5" r="1.5"/>',
  material: '<path d="M4 8.5 12 4l8 4.5v7L12 20l-8-4.5Z"/><path d="M4 8.5 12 13l8-4.5"/><path d="M12 13v7"/>',
  strike: '<path d="m14.5 9.5-8 8"/><circle cx="16.5" cy="7.5" r="3"/><path d="M6 18.5 4 20.5"/><path d="M11 20c3-1 7-1 9-4"/>',
  'save-shelf': '<path d="M4 15v3a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-3"/><path d="M12 4v10"/><path d="m8 10 4 4 4-4"/>',
  'capture-sampler': '<rect x="3" y="13" width="18" height="7" rx="1.5"/><path d="M7.5 13v4"/><path d="M12 13v4"/><path d="M16.5 13v4"/><path d="m12 4 0 6"/><circle cx="12" cy="4" r="2"/>',
  mirror: '<path d="M12 3v18"/><path d="M8 7 3 12l5 5V7Z"/><path d="M16 7l5 5-5 5V7Z"/>'
};

export function iconSvg(name: IconName, size = 15): string {
  return `<svg class="ff-icon" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${ICON_PATHS[name]}</svg>`;
}

export function createIconEl(name: IconName, size = 15): SVGSVGElement {
  const wrap = document.createElement('div');
  wrap.innerHTML = iconSvg(name, size);
  return wrap.firstElementChild as SVGSVGElement;
}
