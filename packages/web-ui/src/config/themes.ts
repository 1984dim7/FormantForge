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
    swatch: '#3df2ff',
    vars: {
      '--wave-cyan': '#3df2ff',
      '--wave-cyan-dim': 'rgba(61, 242, 255, 0.14)',
      '--wave-cyan-glow': 'rgba(61, 242, 255, 0.42)',
      '--border-active': '#2b6b7d',
      '--frame-teal': '#1c6b7a'
    }
  },
  {
    id: 'amber',
    labelEn: 'Analog Amber',
    labelJa: 'アナログ・アンバー',
    swatch: '#f5a638',
    vars: {
      '--wave-cyan': '#f5a638',
      '--wave-cyan-dim': 'rgba(245, 166, 56, 0.16)',
      '--wave-cyan-glow': 'rgba(245, 166, 56, 0.42)',
      '--border-active': '#8a5d22',
      '--frame-teal': '#7a521c'
    }
  },
  {
    id: 'emerald',
    labelEn: 'Emerald Lab',
    labelJa: 'エメラルド・ラボ',
    swatch: '#34e89e',
    vars: {
      '--wave-cyan': '#34e89e',
      '--wave-cyan-dim': 'rgba(52, 232, 158, 0.15)',
      '--wave-cyan-glow': 'rgba(52, 232, 158, 0.40)',
      '--border-active': '#257054',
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
      '--wave-cyan-dim': 'rgba(184, 208, 240, 0.16)',
      '--wave-cyan-glow': 'rgba(184, 208, 240, 0.36)',
      '--border-active': '#536783',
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
