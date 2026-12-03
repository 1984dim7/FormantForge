import { InstrumentCategory, Lang, t } from '../config/i18n';

export interface PresetCatalogItem {
  key: string;
  slug: string;
  name: string;
  category: Exclude<InstrumentCategory, 'all' | 'exotic'>;
  isExotic: boolean;
  locked: boolean;
}

export interface PresetBrowserCallbacks {
  onSelect: (key: string) => void;
  onCategoryChange: (cat: InstrumentCategory) => void;
  onImportMesh: () => void;
}

function getSilhouetteSvg(slug: string, name: string): string {
  const s = `${slug} ${name}`.toLowerCase();
  if (s.includes('wine-glass') || s.includes('glass')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M7 3h10l-1 6.2c-.3 2.5-2 4.3-4 4.3s-3.7-1.8-4-4.3L7 3z"/><line x1="12" y1="13.5" x2="12" y2="20"/><line x1="8" y1="20" x2="16" y2="20"/></svg>`;
  }
  if (s.includes('skillet') || s.includes('pan')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><circle cx="10" cy="12" r="6"/><line x1="14.5" y1="12" x2="21.5" y2="12" stroke-width="2.2" stroke-linecap="round"/></svg>`;
  }
  if (s.includes('gong') || s.includes('tam-tam')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><circle cx="12" cy="12" r="8"/><circle cx="12" cy="12" r="2.6"/></svg>`;
  }
  if (s.includes('bowl')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M4 10c0 5 3.6 8.5 8 8.5s8-3.5 8-8.5H4z"/><ellipse cx="12" cy="10" rx="8" ry="2"/></svg>`;
  }
  if (s.includes('bell') || s.includes('chime') || s.includes('drum')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M8 18h8l-1.3-9.2A3 3 0 0 0 12 6a3 3 0 0 0-2.7 2.8L8 18z"/><path d="M6.5 18h11"/><circle cx="12" cy="4.2" r="1"/></svg>`;
  }
  if (s.includes('guitar')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M7.5 19c2.5 0 4.2-1.8 4-3.8-.2-1.4-.9-2-.3-3.1.6-1 2.2-1 2.6-2.8.3-1.4-.6-2.8-2-3.2-1.4-.4-2.8.5-3.2 2-.4 1.7.7 2.2.3 3.2-.5 1.1-1.9.9-2.8 2.4-.9 1.6-.6 5.3 1.4 5.3z"/><line x1="13" y1="8.5" x2="19.5" y2="3"/></svg>`;
  }
  if (s.includes('violin') || s.includes('cello')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M8.5 19.5c2 0 3.3-1.2 3.1-2.8-.2-1.2-1-1.8-.4-2.8.5-.9 1.8-.9 2.2-2.4.3-1.2-.5-2.4-1.7-2.7-1.2-.3-2.4.4-2.7 1.7-.4 1.5.5 2 .2 2.8-.4.9-1.5.8-2.2 2-.8 1.4-.3 4.2 1.5 4.2z"/><line x1="12.5" y1="9" x2="18" y2="3.5"/></svg>`;
  }
  if (s.includes('flute') || s.includes('clarinet') || s.includes('oboe') || s.includes('tubular')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><line x1="4" y1="16" x2="20" y2="8" stroke-width="2.4" stroke-linecap="round"/><circle cx="9.5" cy="13.2" r="0.8" fill="currentColor"/><circle cx="13" cy="11.5" r="0.8" fill="currentColor"/><circle cx="16.5" cy="9.8" r="0.8" fill="currentColor"/></svg>`;
  }
  if (s.includes('marimba') || s.includes('glockenspiel')) {
    return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><rect x="4" y="6" width="16" height="4" rx="1"/><rect x="6" y="13" width="12" height="4" rx="1"/></svg>`;
  }
  return `<svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M5 17c0-6 3-11 8.5-11C17 6 19 8.5 19 12c0 3-2 5-6 5H5z"/></svg>`;
}

function getMaterialSwatch(slug: string, name: string): string {
  const s = `${slug} ${name}`.toLowerCase();
  if (s.includes('gold')) return '#f4c855';
  if (s.includes('bronze') || s.includes('gong') || s.includes('bell')) return '#d49d56';
  if (s.includes('silver') || s.includes('titanium') || s.includes('iron') || s.includes('skillet')) return '#a8bdd4';
  if (s.includes('crystal') || s.includes('ice') || s.includes('sapphire') || s.includes('diamond')) return '#6be8ff';
  if (s.includes('obsidian') || s.includes('grenadilla')) return '#5d6d85';
  if (s.includes('rosewood')) return '#8f4f38';
  return '#d6a674';
}

function getJaSubtitle(slug: string): string {
  const map: Record<string, string> = {
    'grand-spruce-piano': 'グランドピアノ響板',
    'bronze-cathedral-bell': 'ブロンズ教会の鐘',
    'rosewood-arch-marimba': 'ローズウッド・マリンバ',
    'crystal-singing-bowl': 'クリスタルボウル',
    'braced-acoustic-harp': 'アコースティック・ハープ',
    '24k-gold-glockenspiel': '24金グロッケン',
    'volcanic-obsidian-flute': '黒曜石フルート',
    'dreadnought-acoustic-guitar': 'ドレッドノート・ギター',
    'spruce-cello': 'スプルース・チェロ',
    'classical-nylon-guitar': 'クラシックギター',
    'cremona-spruce-violin': 'クレモナ・バイオリン',
    'cryo-ice-harp': '氷のハープ響板',
    'diamond-cathedral-chime': 'ダイヤモンド・チャイム',
    'gold-resonator-guitar': '24金リゾネーターギター',
    'grenadilla-clarinet': 'クラリネット (グラナディラ)',
    'grenadilla-oboe': 'オーボエ (グラナディラ)',
    'obsidian-concert-flute': '黒曜石コンサートフルート',
    'obsidian-concert-violin': '黒曜石バイオリン',
    'rosewood-concert-marimba': 'コンサートマリンバ',
    'sapphire-tubular-bell': 'サファイア・チューブラーベル',
    'sterling-silver-flute': '純銀コンサートフルート',
    'titanium-tongue-drum': 'チタン製タングドラム',
    'crystal-wine-glass': 'クリスタル・ワイングラス',
    'orchestral-bronze-gong': 'オーケストラ・銅鑼 (ゴング)',
    'cast-iron-skillet': '鉄フライパン (スキレット)',
    'tibetan-singing-bowl': 'チベタン・シンギングボウル'
  };
  return map[slug] ?? '';
}

/**
 * Dark-themed visual preset browser popover replacing the native white <select> popup
 * while keeping #library-select synchronized for existing keyboard steppers and callers.
 */
export class PresetBrowser {
  private triggerBtn: HTMLButtonElement;
  private triggerIconEl: HTMLSpanElement;
  private triggerTextEl: HTMLSpanElement;
  private popoverEl: HTMLDivElement;
  private searchInput: HTMLInputElement;
  private tabsEl: HTMLDivElement;
  private gridEl: HTMLDivElement;
  private importBtn: HTMLButtonElement;

  private items: PresetCatalogItem[] = [];
  private activeKey = '';
  private activeCat: InstrumentCategory = 'all';
  private lang: Lang = 'en';
  private isOpen = false;
  private callbacks: PresetBrowserCallbacks;

  private readonly categories: Array<{ id: InstrumentCategory; i18nKey: Parameters<typeof t>[0] }> = [
    { id: 'all', i18nKey: 'catAll' },
    { id: 'everyday', i18nKey: 'catEveryday' },
    { id: 'strings', i18nKey: 'catStrings' },
    { id: 'percussion', i18nKey: 'catPercussion' },
    { id: 'winds', i18nKey: 'catWinds' },
    { id: 'exotic', i18nKey: 'catExotic' }
  ];

  constructor(hostContainer: HTMLElement, popoverRoot: HTMLElement, callbacks: PresetBrowserCallbacks) {
    this.callbacks = callbacks;

    this.triggerBtn = document.createElement('button');
    this.triggerBtn.type = 'button';
    this.triggerBtn.id = 'preset-trigger-btn';
    this.triggerBtn.className = 'ff-preset-trigger';
    this.triggerBtn.setAttribute('aria-haspopup', 'dialog');
    this.triggerBtn.setAttribute('aria-expanded', 'false');

    this.triggerIconEl = document.createElement('span');
    this.triggerIconEl.className = 'ff-preset-trigger-ico';
    this.triggerTextEl = document.createElement('span');
    this.triggerTextEl.className = 'ff-preset-trigger-label';
    this.triggerTextEl.textContent = 'Loading...';

    const chev = document.createElement('span');
    chev.className = 'ff-preset-trigger-chev';
    chev.textContent = '▾';
    this.triggerBtn.append(this.triggerIconEl, this.triggerTextEl, chev);
    hostContainer.appendChild(this.triggerBtn);

    this.popoverEl = document.createElement('div');
    this.popoverEl.id = 'preset-browser-popover';
    this.popoverEl.className = 'ff-preset-popover';
    this.popoverEl.setAttribute('role', 'dialog');
    this.popoverEl.hidden = true;

    const header = document.createElement('div');
    header.className = 'ff-pb-head';
    this.searchInput = document.createElement('input');
    this.searchInput.id = 'preset-search-input';
    this.searchInput.type = 'search';
    this.searchInput.className = 'ff-pb-search';
    header.appendChild(this.searchInput);

    this.tabsEl = document.createElement('div');
    this.tabsEl.className = 'ff-pb-tabs';

    this.gridEl = document.createElement('div');
    this.gridEl.className = 'ff-pb-grid';

    const footer = document.createElement('div');
    footer.className = 'ff-pb-foot';
    this.importBtn = document.createElement('button');
    this.importBtn.type = 'button';
    this.importBtn.id = 'pb-import-mesh-btn';
    this.importBtn.className = 'ff-btn ff-btn-sm';
    footer.appendChild(this.importBtn);

    this.popoverEl.append(header, this.tabsEl, this.gridEl, footer);
    popoverRoot.appendChild(this.popoverEl);

    this.bindEvents();
  }

  private bindEvents(): void {
    this.triggerBtn.addEventListener('click', (ev) => {
      ev.stopPropagation();
      this.setOpen(!this.isOpen);
    });

    this.searchInput.addEventListener('input', () => {
      this.renderGrid();
    });

    this.importBtn.addEventListener('click', () => {
      this.setOpen(false);
      this.callbacks.onImportMesh();
    });

    document.addEventListener('pointerdown', (ev) => {
      if (!this.isOpen) return;
      const target = ev.target as Node | null;
      if (target && (this.popoverEl.contains(target) || this.triggerBtn.contains(target))) return;
      this.setOpen(false);
    });

    window.addEventListener('keydown', (ev) => {
      if (this.isOpen && ev.key === 'Escape') {
        this.setOpen(false);
        this.triggerBtn.focus();
      }
    });
  }

  setOpen(open: boolean): void {
    this.isOpen = open;
    this.popoverEl.hidden = !open;
    this.triggerBtn.setAttribute('aria-expanded', open ? 'true' : 'false');
    this.triggerBtn.classList.toggle('open', open);
    if (open) {
      this.renderTabs();
      this.renderGrid();
      window.setTimeout(() => this.searchInput.focus(), 10);
    }
  }

  setLanguage(lang: Lang): void {
    this.lang = lang;
    this.searchInput.placeholder = t('pbSearchPlaceholder', lang);
    this.importBtn.textContent = t('pbImportMeshBtn', lang);
    this.updateTriggerLabel();
    if (this.isOpen) {
      this.renderTabs();
      this.renderGrid();
    }
  }

  setCatalog(items: PresetCatalogItem[], activeKey: string, category: InstrumentCategory): void {
    this.items = items;
    this.activeKey = activeKey;
    this.activeCat = category;
    this.updateTriggerLabel();
    if (this.isOpen) {
      this.renderTabs();
      this.renderGrid();
    }
  }

  setActiveKey(activeKey: string): void {
    this.activeKey = activeKey;
    this.updateTriggerLabel();
    if (this.isOpen) {
      this.renderGrid();
    }
  }

  setCategory(category: InstrumentCategory): void {
    this.activeCat = category;
    if (this.isOpen) {
      this.renderTabs();
      this.renderGrid();
    }
  }

  private updateTriggerLabel(): void {
    const active = this.items.find((i) => i.key === this.activeKey);
    if (!active) {
      this.triggerIconEl.innerHTML = getSilhouetteSvg('', '');
      this.triggerTextEl.textContent = t('selectInstrument', this.lang);
      return;
    }
    this.triggerIconEl.innerHTML = getSilhouetteSvg(active.slug, active.name);
    const jaSub = this.lang === 'ja' ? getJaSubtitle(active.slug) : '';
    this.triggerTextEl.textContent = jaSub || active.name;
  }

  private renderTabs(): void {
    this.tabsEl.innerHTML = '';
    for (const c of this.categories) {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `ff-pb-tab${c.id === this.activeCat ? ' active' : ''}`;
      btn.textContent = t(c.i18nKey, this.lang);
      btn.addEventListener('click', () => {
        this.activeCat = c.id;
        this.callbacks.onCategoryChange(c.id);
        this.renderTabs();
        this.renderGrid();
      });
      this.tabsEl.appendChild(btn);
    }
  }

  private renderGrid(): void {
    this.gridEl.innerHTML = '';
    const q = this.searchInput.value.trim().toLowerCase();

    const filtered = this.items.filter((e) => {
      if (this.activeCat === 'exotic' && !e.isExotic) return false;
      if (this.activeCat !== 'all' && this.activeCat !== 'exotic' && e.category !== this.activeCat) return false;
      if (!q) return true;
      const ja = getJaSubtitle(e.slug).toLowerCase();
      return e.name.toLowerCase().includes(q) || e.slug.toLowerCase().includes(q) || ja.includes(q);
    });

    if (filtered.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'ff-pb-empty';
      empty.textContent = t('pbNoMatch', this.lang);
      this.gridEl.appendChild(empty);
      return;
    }

    for (const item of filtered) {
      const card = document.createElement('button');
      card.type = 'button';
      card.className = `ff-pb-card${item.key === this.activeKey ? ' active' : ''}${item.locked ? ' locked' : ''}`;

      const ico = document.createElement('span');
      ico.className = 'ff-pb-card-ico';
      ico.innerHTML = getSilhouetteSvg(item.slug, item.name);

      const meta = document.createElement('span');
      meta.className = 'ff-pb-card-meta';

      const title = document.createElement('span');
      title.className = 'ff-pb-card-title';
      const ja = this.lang === 'ja' ? getJaSubtitle(item.slug) : '';
      title.textContent = ja || item.name;

      const sub = document.createElement('span');
      sub.className = 'ff-pb-card-sub';
      const dot = document.createElement('span');
      dot.className = 'ff-pb-mat-dot';
      dot.style.background = getMaterialSwatch(item.slug, item.name);
      const subText = document.createElement('span');
      subText.textContent = item.locked
        ? t('trialLockedOption', this.lang).replace(/[()（）]/g, '')
        : ja
          ? item.name
          : t(
              item.category === 'everyday'
                ? 'catEveryday'
                : item.category === 'winds'
                  ? 'catWinds'
                  : item.category === 'percussion'
                    ? 'catPercussion'
                    : 'catStrings',
              this.lang
            );
      sub.append(dot, subText);

      meta.append(title, sub);
      card.append(ico, meta);
      card.addEventListener('click', () => {
        this.setOpen(false);
        this.callbacks.onSelect(item.key);
      });
      this.gridEl.appendChild(card);
    }
  }
}
