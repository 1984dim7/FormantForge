import { Lang, t } from '../config/i18n';
import { PresetPreviewRenderer, PreviewTargetMeta } from './PresetPreviewRenderer';

export type WorkbenchTab = 'shape' | 'material';
export type MaterialCategoryFilter = 'all' | 'wood' | 'metal' | 'glass' | 'exotic';

export interface PresetCatalogItem {
  key: string;
  slug: string;
  name: string;
  category: string;
  shapeFamily: number;
  isExotic: boolean;
  locked: boolean;
}

export interface ShapeOptionItem {
  value: number;
  labelEn: string;
  labelJa: string;
}

export interface MaterialOptionItem {
  value: number;
  labelEn: string;
  labelJa: string;
  descEn: string;
  descJa: string;
  swatch: string;
  group: 'wood' | 'metal' | 'glass' | 'exotic';
  speedMs: number;
  hasTripo?: boolean;
}

export interface PresetBrowserCallbacks {
  onSelect: (key: string) => void;
  onSelectShape: (bodyType: number) => void;
  onSelectMaterial: (materialId: number) => void;
  onImportMesh: () => void;
}

export function getJaSubtitle(slug: string): string {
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

export function getLocalizedPresetName(slug: string | null | undefined, fallbackName: string, lang: Lang): string {
  if (lang === 'ja' && slug) {
    const ja = getJaSubtitle(slug);
    if (ja) return ja;
  }
  return fallbackName;
}

function getShortLabel(raw: string): string {
  return raw.replace(/\s*\([^)]*\)\s*/g, '').trim() || raw;
}

/**
 * 2-Step Guided Instrument Workbench:
 * Step 1: Shape Family (3D preview) -> Default Base Shape + Recreated Presets
 * Step 2: Physical Material (Tripo 3D CG models & procedural specimens)
 */
export class PresetBrowser {
  private capsuleEl: HTMLDivElement;
  private triggerBtn: HTMLButtonElement;
  private capThumbCanvas: HTMLCanvasElement;
  private triggerTextEl: HTMLSpanElement;
  private matChipBtn: HTMLButtonElement;
  private matChipDot: HTMLSpanElement;
  private matChipLabel: HTMLSpanElement;
  private shapeChipBtn: HTMLButtonElement;
  private shapeChipLabel: HTMLSpanElement;

  private popoverEl: HTMLDivElement;
  private wbTabsBar: HTMLDivElement;
  private wbTabBtns: Record<WorkbenchTab, HTMLButtonElement>;
  private closeBtn: HTMLButtonElement;

  // Step 1: Shape & Presets
  private shapePane: HTMLDivElement;
  private shapeGroupLbl: HTMLDivElement;
  private shapeGridEl: HTMLDivElement;
  private shapeImportBtn: HTMLButtonElement;
  private presetGroupLbl: HTMLDivElement;
  private presetGridEl: HTMLDivElement;
  private dimDetails: HTMLDetailsElement;
  private dimSummaryEl: HTMLElement;
  public readonly dimMountEl: HTMLDivElement;

  // Step 2: Material & Physics (3D CG)
  private materialPane: HTMLDivElement;
  private matHeadRow: HTMLDivElement;
  private matBackBtn: HTMLButtonElement;
  private matFilterBar: HTMLDivElement;
  private matGridEl: HTMLDivElement;
  private matDetails: HTMLDetailsElement;
  private matSummaryEl: HTMLElement;
  public readonly matPhysicsMountEl: HTMLDivElement;

  private previewRenderer = new PresetPreviewRenderer();

  private items: PresetCatalogItem[] = [];
  private shapeOptions: ShapeOptionItem[] = [];
  private materialOptions: MaterialOptionItem[] = [];
  private activeKey = '';
  private selectedShapeFamily = 1;
  private activeBodyType = 1;
  private activeMaterialId = 1;
  private activeMatFilter: MaterialCategoryFilter = 'all';
  private activeTab: WorkbenchTab = 'shape';
  private lang: Lang = 'en';
  private isOpen = false;
  private callbacks: PresetBrowserCallbacks;

  private readonly matFilters: Array<{ id: MaterialCategoryFilter; key: Parameters<typeof t>[0] }> = [
    { id: 'all', key: 'wbMatAll' },
    { id: 'wood', key: 'matGroupWood' },
    { id: 'metal', key: 'matGroupMetal' },
    { id: 'glass', key: 'matGroupGlass' },
    { id: 'exotic', key: 'matGroupExotic' }
  ];

  constructor(hostContainer: HTMLElement, popoverRoot: HTMLElement, callbacks: PresetBrowserCallbacks) {
    this.callbacks = callbacks;

    this.capsuleEl = document.createElement('div');
    this.capsuleEl.className = 'ff-inst-capsule';

    this.triggerBtn = document.createElement('button');
    this.triggerBtn.type = 'button';
    this.triggerBtn.id = 'preset-trigger-btn';
    this.triggerBtn.className = 'ff-cap-main';
    this.triggerBtn.setAttribute('aria-haspopup', 'dialog');
    this.triggerBtn.setAttribute('aria-expanded', 'false');

    this.capThumbCanvas = document.createElement('canvas');
    this.capThumbCanvas.className = 'ff-cap-thumb';
    this.capThumbCanvas.width = 48;
    this.capThumbCanvas.height = 34;

    this.triggerTextEl = document.createElement('span');
    this.triggerTextEl.className = 'ff-cap-preset-name';
    this.triggerTextEl.textContent = 'Loading...';
    this.triggerBtn.append(this.capThumbCanvas, this.triggerTextEl);

    const sepA = document.createElement('span');
    sepA.className = 'ff-cap-sep';

    this.shapeChipBtn = document.createElement('button');
    this.shapeChipBtn.type = 'button';
    this.shapeChipBtn.id = 'wb-shape-chip';
    this.shapeChipBtn.className = 'ff-cap-chip';
    this.shapeChipLabel = document.createElement('span');
    this.shapeChipLabel.className = 'ff-cap-chip-lbl';
    this.shapeChipBtn.append(this.shapeChipLabel);

    const dotSep = document.createElement('span');
    dotSep.className = 'ff-cap-dot-sep';
    dotSep.textContent = '→';

    this.matChipBtn = document.createElement('button');
    this.matChipBtn.type = 'button';
    this.matChipBtn.id = 'wb-mat-chip';
    this.matChipBtn.className = 'ff-cap-chip';
    this.matChipDot = document.createElement('span');
    this.matChipDot.className = 'ff-topbar-mat-dot';
    this.matChipLabel = document.createElement('span');
    this.matChipLabel.className = 'ff-cap-chip-lbl';
    const chev = document.createElement('span');
    chev.className = 'ff-cap-chev';
    chev.textContent = '▾';
    this.matChipBtn.append(this.matChipDot, this.matChipLabel, chev);

    this.capsuleEl.append(this.triggerBtn, sepA, this.shapeChipBtn, dotSep, this.matChipBtn);
    hostContainer.appendChild(this.capsuleEl);

    // Popover Shell (2-Step Guided Workbench)
    this.popoverEl = document.createElement('div');
    this.popoverEl.id = 'preset-browser-popover';
    this.popoverEl.className = 'ff-preset-popover';
    this.popoverEl.setAttribute('role', 'dialog');
    this.popoverEl.hidden = true;

    const wbHead = document.createElement('div');
    wbHead.className = 'ff-wb-head';
    this.wbTabsBar = document.createElement('div');
    this.wbTabsBar.className = 'ff-wb-tabs ff-wb-tabs-2';
    this.wbTabBtns = {
      shape: this.makeTabBtn('shape', 'wbStep1Shape'),
      material: this.makeTabBtn('material', 'wbStep2Material')
    };
    this.wbTabsBar.append(this.wbTabBtns.shape, this.wbTabBtns.material);

    this.closeBtn = document.createElement('button');
    this.closeBtn.type = 'button';
    this.closeBtn.className = 'ff-btn ff-btn-circle ff-wb-close';
    this.closeBtn.innerHTML = '×';
    this.closeBtn.setAttribute('aria-label', 'Close');
    wbHead.append(this.wbTabsBar, this.closeBtn);

    // Step 1 Pane: Shape Families (3D preview) -> Default + Presets in selected Shape Family -> Dimensions disclosure
    this.shapePane = document.createElement('div');
    this.shapePane.className = 'ff-wb-pane ff-wb-scroll';

    const shapeHdrRow = document.createElement('div');
    shapeHdrRow.className = 'ff-wb-section-row';
    this.shapeGroupLbl = document.createElement('div');
    this.shapeGroupLbl.className = 'ff-wb-section-lbl';
    this.shapeImportBtn = document.createElement('button');
    this.shapeImportBtn.type = 'button';
    this.shapeImportBtn.id = 'pb-import-mesh-btn';
    this.shapeImportBtn.className = 'ff-btn ff-btn-sm';
    shapeHdrRow.append(this.shapeGroupLbl, this.shapeImportBtn);

    this.shapeGridEl = document.createElement('div');
    this.shapeGridEl.className = 'ff-wb-shape-strip';

    this.presetGroupLbl = document.createElement('div');
    this.presetGroupLbl.className = 'ff-wb-section-lbl';
    this.presetGridEl = document.createElement('div');
    this.presetGridEl.className = 'ff-pb-grid ff-pb-grid-compact';

    this.dimDetails = document.createElement('details');
    this.dimDetails.className = 'ff-wb-disclosure';
    this.dimSummaryEl = document.createElement('summary');
    this.dimMountEl = document.createElement('div');
    this.dimMountEl.className = 'ff-wb-mount';
    this.dimDetails.append(this.dimSummaryEl, this.dimMountEl);

    this.shapePane.append(
      shapeHdrRow,
      this.shapeGridEl,
      this.presetGroupLbl,
      this.presetGridEl,
      this.dimDetails
    );

    // Step 2 Pane: Material 3D CG Selection + Physics disclosure
    this.materialPane = document.createElement('div');
    this.materialPane.className = 'ff-wb-pane ff-wb-scroll';

    this.matHeadRow = document.createElement('div');
    this.matHeadRow.className = 'ff-wb-mat-headrow';
    this.matBackBtn = document.createElement('button');
    this.matBackBtn.type = 'button';
    this.matBackBtn.className = 'ff-btn ff-btn-sm ff-wb-back-btn';
    this.matBackBtn.addEventListener('click', () => this.openTab('shape'));
    this.matFilterBar = document.createElement('div');
    this.matFilterBar.className = 'ff-pb-tabs ff-wb-mat-filters';
    this.matHeadRow.append(this.matBackBtn, this.matFilterBar);

    this.matGridEl = document.createElement('div');
    this.matGridEl.className = 'ff-mat-grid-3d';

    this.matDetails = document.createElement('details');
    this.matDetails.className = 'ff-wb-disclosure';
    this.matSummaryEl = document.createElement('summary');
    this.matPhysicsMountEl = document.createElement('div');
    this.matPhysicsMountEl.className = 'ff-wb-mount';
    this.matDetails.append(this.matSummaryEl, this.matPhysicsMountEl);

    this.materialPane.append(this.matHeadRow, this.matGridEl, this.matDetails);

    this.popoverEl.append(wbHead, this.shapePane, this.materialPane);
    popoverRoot.appendChild(this.popoverEl);

    this.bindEvents();
    this.setLanguage('en');
  }

  private makeTabBtn(tab: WorkbenchTab, key: Parameters<typeof t>[0]): HTMLButtonElement {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'ff-wb-tab';
    btn.dataset.wbTab = tab;
    btn.textContent = t(key, this.lang);
    btn.addEventListener('click', () => this.openTab(tab));
    return btn;
  }

  private bindEvents(): void {
    this.triggerBtn.addEventListener('click', (ev) => {
      ev.stopPropagation();
      if (this.isOpen && this.activeTab === 'shape') this.setOpen(false);
      else this.openTab('shape');
    });

    this.shapeChipBtn.addEventListener('click', (ev) => {
      ev.stopPropagation();
      if (this.isOpen && this.activeTab === 'shape') this.setOpen(false);
      else this.openTab('shape');
    });

    this.matChipBtn.addEventListener('click', (ev) => {
      ev.stopPropagation();
      if (this.isOpen && this.activeTab === 'material') this.setOpen(false);
      else this.openTab('material');
    });

    this.closeBtn.addEventListener('click', () => this.setOpen(false));
    this.shapeImportBtn.addEventListener('click', () => {
      this.setOpen(false);
      this.callbacks.onImportMesh();
    });

    const onScrubStart = (ev: Event) => {
      const target = ev.target as HTMLElement | null;
      if (target instanceof HTMLInputElement && target.type === 'range') {
        this.popoverEl.classList.add('is-scrubbing');
      }
    };
    const onScrubEnd = () => {
      this.popoverEl.classList.remove('is-scrubbing');
    };
    this.popoverEl.addEventListener('pointerdown', onScrubStart);
    window.addEventListener('pointerup', onScrubEnd);
    window.addEventListener('pointercancel', onScrubEnd);

    document.addEventListener('pointerdown', (ev) => {
      if (!this.isOpen) return;
      const target = ev.target as Node;
      if (!this.popoverEl.contains(target) && !this.capsuleEl.contains(target)) {
        this.setOpen(false);
      }
    });

    window.addEventListener('keydown', (ev) => {
      if (ev.key === 'Escape' && this.isOpen) {
        this.setOpen(false);
      }
    });
  }

  openTab(tab: WorkbenchTab): void {
    this.activeTab = tab;
    this.setOpen(true);
  }

  setOpen(open: boolean): void {
    this.isOpen = open;
    this.popoverEl.hidden = !open;
    this.popoverEl.classList.toggle('is-workbench', open);
    this.triggerBtn.setAttribute('aria-expanded', open ? 'true' : 'false');
    this.capsuleEl.classList.toggle('open', open);
    (Object.keys(this.wbTabBtns) as WorkbenchTab[]).forEach((k) => {
      this.wbTabBtns[k].classList.toggle('active', open && k === this.activeTab);
    });

    this.shapePane.hidden = this.activeTab !== 'shape';
    this.materialPane.hidden = this.activeTab !== 'material';

    if (open) {
      if (this.activeTab === 'shape') {
        this.renderShapeGrid();
        this.renderPresetFamilyGrid();
      } else {
        this.renderMaterialFilters();
        this.renderMaterialGrid();
      }
      this.previewRenderer.start();
    } else {
      this.previewRenderer.stop();
    }
  }

  setShapeOptions(shapes: ShapeOptionItem[]): void {
    this.shapeOptions = shapes;
    this.updateCapsuleMeta();
    if (this.isOpen && this.activeTab === 'shape') {
      this.renderShapeGrid();
      this.renderPresetFamilyGrid();
    }
  }

  setMaterialOptions(materials: MaterialOptionItem[]): void {
    this.materialOptions = materials;
    this.updateCapsuleMeta();
    if (this.isOpen && this.activeTab === 'material') {
      this.renderMaterialFilters();
      this.renderMaterialGrid();
    }
  }

  setCurrentSpecMeta(bodyType: number, materialId: number): void {
    this.activeBodyType = bodyType;
    if (this.shapeOptions.some((s) => s.value === bodyType)) {
      this.selectedShapeFamily = bodyType;
    } else if (bodyType === 0) {
      this.selectedShapeFamily = 3; // Grand Piano belongs to Plate/Soundboard family
    } else if (bodyType === 10) {
      this.selectedShapeFamily = 1;
    }
    this.activeMaterialId = materialId;
    if (materialId === 12) {
      this.matDetails.open = true;
    }
    this.updateCapsuleMeta();
    if (this.isOpen) {
      if (this.activeTab === 'shape') {
        this.renderShapeGrid();
        this.renderPresetFamilyGrid();
      } else {
        this.renderMaterialGrid();
      }
    }
  }

  setLanguage(lang: Lang): void {
    this.lang = lang;
    this.wbTabBtns.shape.textContent = t('wbStep1Shape', lang);
    this.wbTabBtns.material.textContent = t('wbStep2Material', lang);
    this.shapeGroupLbl.textContent = t('wbShapeGroupTitle', lang);
    this.presetGroupLbl.textContent = t('wbPresetGroupTitle', lang);
    this.shapeImportBtn.textContent = t('pbImportMeshBtn', lang);
    this.dimSummaryEl.textContent = t('wbTuneDims', lang);
    this.matSummaryEl.textContent = t('wbTunePhysics', lang);
    this.matBackBtn.textContent = t('wbBackShape', lang);
    this.updateCapsuleMeta();
    if (this.isOpen) {
      if (this.activeTab === 'shape') {
        this.renderShapeGrid();
        this.renderPresetFamilyGrid();
      } else {
        this.renderMaterialFilters();
        this.renderMaterialGrid();
      }
    }
  }

  setCatalog(items: PresetCatalogItem[], activeKey: string): void {
    this.items = items;
    this.activeKey = activeKey;
    const found = items.find((i) => i.key === activeKey);
    if (found) {
      this.selectedShapeFamily = found.shapeFamily;
    }
    this.updateCapsuleMeta();
    if (this.isOpen && this.activeTab === 'shape') {
      this.renderShapeGrid();
      this.renderPresetFamilyGrid();
    }
  }

  setActiveKey(activeKey: string): void {
    this.activeKey = activeKey;
    const found = this.items.find((i) => i.key === activeKey);
    if (found) {
      this.selectedShapeFamily = found.shapeFamily;
    }
    this.updateCapsuleMeta();
    if (this.isOpen && this.activeTab === 'shape') {
      this.renderShapeGrid();
      this.renderPresetFamilyGrid();
    }
  }

  private updateCapsuleMeta(): void {
    const active = this.items.find((i) => i.key === this.activeKey);
    const previewMeta: PreviewTargetMeta = active
      ? {
          kind: 'preset',
          key: active.key,
          slug: active.slug,
          name: active.name,
          bodyType: this.activeBodyType,
          materialId: this.activeMaterialId
        }
      : {
          kind: 'preset',
          key: '__custom__',
          slug: '',
          name: '',
          bodyType: this.activeBodyType,
          materialId: this.activeMaterialId
        };
    this.triggerTextEl.textContent = active
      ? getLocalizedPresetName(active.slug, active.name, this.lang)
      : t('wbDefaultShapeTitle', this.lang);
    this.previewRenderer.renderSnapshot(previewMeta, this.capThumbCanvas);

    const mat = this.materialOptions.find((m) => m.value === this.activeMaterialId);
    if (mat) {
      this.matChipDot.style.background = mat.swatch;
      this.matChipLabel.textContent = getShortLabel(this.lang === 'ja' ? mat.labelJa : mat.labelEn);
    }
    const shp = this.shapeOptions.find((s) => s.value === this.selectedShapeFamily);
    this.shapeChipLabel.textContent = shp
      ? getShortLabel(this.lang === 'ja' ? shp.labelJa : shp.labelEn)
      : t('lblShapeShort', this.lang);
  }

  private renderShapeGrid(): void {
    this.shapeGridEl.innerHTML = '';
    for (const shp of this.shapeOptions) {
      const active = shp.value === this.selectedShapeFamily;
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `ff-wb-shape-tile${active ? ' active' : ''}`;

      const canvas = document.createElement('canvas');
      canvas.className = 'ff-wb-shape-canvas';
      canvas.width = 160;
      canvas.height = 112;
      const meta: PreviewTargetMeta = {
        kind: 'shape',
        key: `shape:${shp.value}`,
        slug: '',
        name: shp.labelEn,
        bodyType: shp.value
      };
      this.previewRenderer.renderSnapshot(meta, canvas);

      const lbl = document.createElement('span');
      lbl.className = 'ff-wb-shape-lbl';
      lbl.textContent = getShortLabel(this.lang === 'ja' ? shp.labelJa : shp.labelEn);

      btn.append(canvas, lbl);
      btn.addEventListener('pointerenter', () => this.previewRenderer.setHoveredTarget(canvas, meta));
      btn.addEventListener('pointerleave', () => this.previewRenderer.setHoveredTarget(null, null));
      btn.addEventListener('click', () => {
        this.selectedShapeFamily = shp.value;
        this.renderShapeGrid();
        this.renderPresetFamilyGrid();
      });
      this.shapeGridEl.appendChild(btn);
    }
  }

  private renderPresetFamilyGrid(): void {
    this.presetGridEl.innerHTML = '';
    this.previewRenderer.setActiveTarget(null, null);
    this.previewRenderer.setHoveredTarget(null, null);

    // First card: Default Base Parametric Shape -> applies clean base geometry & opens Material step
    const isDefaultSelected = !this.activeKey && this.activeBodyType === this.selectedShapeFamily;
    const defCard = document.createElement('button');
    defCard.type = 'button';
    defCard.className = `ff-pb-card ff-pb-card-default${isDefaultSelected ? ' active' : ''}`;
    const defCanvas = document.createElement('canvas');
    defCanvas.className = 'ff-pb-preview-canvas';
    defCanvas.width = 160;
    defCanvas.height = 112;
    const defMeta: PreviewTargetMeta = {
      kind: 'shape',
      key: `default-shape:${this.selectedShapeFamily}`,
      slug: '',
      name: t('wbDefaultShapeTitle', this.lang),
      bodyType: this.selectedShapeFamily
    };
    this.previewRenderer.renderSnapshot(defMeta, defCanvas);
    if (isDefaultSelected) this.previewRenderer.setActiveTarget(defCanvas, defMeta);
    const defTitle = document.createElement('span');
    defTitle.className = 'ff-pb-card-title';
    defTitle.textContent = t('wbDefaultShapeTitle', this.lang);
    const defSub = document.createElement('span');
    defSub.className = 'ff-pb-card-sub';
    defSub.textContent = t('wbDefaultShapeSub', this.lang);
    defCard.append(defCanvas, defTitle, defSub);
    defCard.addEventListener('pointerenter', () => this.previewRenderer.setHoveredTarget(defCanvas, defMeta));
    defCard.addEventListener('pointerleave', () => this.previewRenderer.setHoveredTarget(null, null));
    defCard.addEventListener('click', () => {
      this.callbacks.onSelectShape(this.selectedShapeFamily);
      this.openTab('material');
    });
    this.presetGridEl.appendChild(defCard);

    const familyPresets = this.items.filter((e) => e.shapeFamily === this.selectedShapeFamily);
    for (const item of familyPresets) {
      const isActive = item.key === this.activeKey;
      const card = document.createElement('button');
      card.type = 'button';
      card.className = `ff-pb-card${isActive ? ' active' : ''}${item.locked ? ' locked' : ''}`;

      const thumbCanvas = document.createElement('canvas');
      thumbCanvas.className = 'ff-pb-preview-canvas';
      thumbCanvas.width = 160;
      thumbCanvas.height = 112;
      const meta: PreviewTargetMeta = {
        kind: 'preset',
        key: item.key,
        slug: item.slug,
        name: item.name
      };
      this.previewRenderer.renderSnapshot(meta, thumbCanvas);
      if (isActive) {
        this.previewRenderer.setActiveTarget(thumbCanvas, meta);
      }

      const title = document.createElement('span');
      title.className = 'ff-pb-card-title';
      title.textContent = getLocalizedPresetName(item.slug, item.name, this.lang);

      card.append(thumbCanvas, title);
      if (item.locked) {
        const lockTag = document.createElement('span');
        lockTag.className = 'ff-pb-lock-tag';
        lockTag.textContent = t('trialBadge', this.lang);
        card.appendChild(lockTag);
      }

      card.addEventListener('pointerenter', () => this.previewRenderer.setHoveredTarget(thumbCanvas, meta));
      card.addEventListener('pointerleave', () => this.previewRenderer.setHoveredTarget(null, null));
      card.addEventListener('click', () => {
        this.callbacks.onSelect(item.key);
        this.openTab('material');
      });
      this.presetGridEl.appendChild(card);
    }
  }

  private renderMaterialFilters(): void {
    this.matFilterBar.innerHTML = '';
    for (const f of this.matFilters) {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `ff-pb-tab${f.id === this.activeMatFilter ? ' active' : ''}`;
      btn.textContent = t(f.key, this.lang);
      btn.addEventListener('click', () => {
        this.activeMatFilter = f.id;
        this.renderMaterialFilters();
        this.renderMaterialGrid();
      });
      this.matFilterBar.appendChild(btn);
    }
  }

  private renderMaterialGrid(): void {
    this.matGridEl.innerHTML = '';
    this.previewRenderer.setActiveTarget(null, null);
    this.previewRenderer.setHoveredTarget(null, null);

    const list =
      this.activeMatFilter === 'all'
        ? this.materialOptions
        : this.materialOptions.filter((m) => m.group === this.activeMatFilter);

    for (const m of list) {
      const isActive = m.value === this.activeMaterialId;
      const card = document.createElement('button');
      card.type = 'button';
      card.className = `ff-mat-card${isActive ? ' active' : ''}`;

      const canvasWrap = document.createElement('div');
      canvasWrap.className = 'ff-mat-canvas-wrap';

      const canvas = document.createElement('canvas');
      canvas.className = 'ff-mat-preview-canvas';
      canvas.width = 160;
      canvas.height = 112;
      const meta: PreviewTargetMeta = {
        kind: 'material',
        key: `mat:${m.value}`,
        slug: '',
        name: m.labelEn,
        materialId: m.value
      };
      this.previewRenderer.renderSnapshot(meta, canvas);

      const hoverDesc = document.createElement('span');
      hoverDesc.className = 'ff-mat-hover-desc';
      hoverDesc.textContent = this.lang === 'ja' ? m.descJa : m.descEn;
      canvasWrap.append(canvas, hoverDesc);

      const nameRow = document.createElement('span');
      nameRow.className = 'ff-mat-card-title';
      const dot = document.createElement('span');
      dot.className = 'ff-wb-mat-dot';
      dot.style.background = m.swatch;
      const lbl = document.createElement('span');
      lbl.className = 'ff-wb-mat-name';
      lbl.textContent = getShortLabel(this.lang === 'ja' ? m.labelJa : m.labelEn);
      nameRow.append(dot, lbl);

      const subRow = document.createElement('span');
      subRow.className = 'ff-mat-card-sub';
      subRow.textContent = `c ${Math.round(m.speedMs)} m/s`;

      card.append(canvasWrap, nameRow, subRow);

      card.addEventListener('pointerenter', () => this.previewRenderer.setHoveredTarget(canvas, meta));
      card.addEventListener('pointerleave', () => this.previewRenderer.setHoveredTarget(null, null));
      card.addEventListener('focus', () => this.previewRenderer.setHoveredTarget(canvas, meta));
      card.addEventListener('blur', () => this.previewRenderer.setHoveredTarget(null, null));
      card.addEventListener('click', () => {
        this.activeMaterialId = m.value;
        if (m.value === 12) this.matDetails.open = true;
        this.callbacks.onSelectMaterial(m.value);
        this.renderMaterialGrid();
      });
      this.matGridEl.appendChild(card);
    }
  }

  dispose(): void {
    this.previewRenderer.dispose();
  }
}
