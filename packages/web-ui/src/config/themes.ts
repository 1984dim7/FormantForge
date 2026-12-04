export type ThemeId = 'cyan' | 'amber' | 'emerald' | 'graphite';

export interface ThemePreset {
  id: ThemeId;
  labelEn: string;
  labelJa: string;
  swatch: string;
  vars: Record<string, string>;
}

export const THEMES: ThemePreset[] = [
  {
    id: 'cyan',
    labelEn: 'Abyss Cyan',
    labelJa: 'アビス・シアン',
    swatch: '#38e8f8',
    vars: {
      '--wave-cyan': '#38e8f8',
      '--accent-exciter': '#38e8f8',
      '--wave-cyan-dim': 'rgba(56, 232, 248, 0.14)',
      '--wave-cyan-glow': 'rgba(56, 232, 248, 0.36)',
      '--border-active': 'rgba(56, 232, 248, 0.42)',
      '--frame-teal': '#245a68'
    }
  },
  {
    id: 'amber',
    labelEn: 'Analog Amber',
    labelJa: 'アナログ・アンバー',
    swatch: '#eba84e',
    vars: {
      '--wave-cyan': '#eba84e',
      '--accent-exciter': '#eba84e',
      '--wave-cyan-dim': 'rgba(235, 168, 78, 0.16)',
      '--wave-cyan-glow': 'rgba(235, 168, 78, 0.38)',
      '--border-active': 'rgba(235, 168, 78, 0.45)',
      '--frame-teal': '#6c4b1e'
    }
  },
  {
    id: 'emerald',
    labelEn: 'Emerald Lab',
    labelJa: 'エメラルド・ラボ',
    swatch: '#34e89e',
    vars: {
      '--wave-cyan': '#34e89e',
      '--accent-exciter': '#34e89e',
      '--wave-cyan-dim': 'rgba(52, 232, 158, 0.15)',
      '--wave-cyan-glow': 'rgba(52, 232, 158, 0.36)',
      '--border-active': 'rgba(52, 232, 158, 0.42)',
      '--frame-teal': '#1a5941'
    }
  },
  {
    id: 'graphite',
    labelEn: 'Studio Graphite',
    labelJa: 'スタジオ・シルバー',
    swatch: '#b8d0f0',
    vars: {
      '--wave-cyan': '#b8d0f0',
      '--accent-exciter': '#b8d0f0',
      '--wave-cyan-dim': 'rgba(184, 208, 240, 0.16)',
      '--wave-cyan-glow': 'rgba(184, 208, 240, 0.32)',
      '--border-active': 'rgba(184, 208, 240, 0.42)',
      '--frame-teal': '#425269'
    }
  }
];

const THEME_STORAGE_KEY = 'ff-theme';

export function getInitialTheme(): ThemeId {
  try {
    const saved = localStorage.getItem(THEME_STORAGE_KEY) as ThemeId | null;
    if (saved && THEMES.some((th) => th.id === saved)) return saved;
  } catch {
    /* ignore */
  }
  return 'cyan';
}

export function applyTheme(id: ThemeId): void {
  const found = THEMES.find((th) => th.id === id) ?? THEMES[0];
  const root = document.documentElement;
  for (const [k, v] of Object.entries(found.vars)) {
    root.style.setProperty(k, v);
  }
  try {
    localStorage.setItem(THEME_STORAGE_KEY, found.id);
  } catch {
    /* ignore */
  }
}
