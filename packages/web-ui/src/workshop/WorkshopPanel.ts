import { Lang, t } from '../config/i18n';
import { InstrumentSpecJson } from '../protocol/BridgeProtocol';
import { IconName, iconSvg } from '../ui/icons';

export type WorkshopTabId = 'shape' | 'holes' | 'ribs' | 'support' | 'material';

export interface WorkshopPanelCallbacks {
  onToolChange: (tool: 'clay' | 'pen', sigma: number) => void;
  onMirrorChange: (mirror: boolean) => void;
  onGeomSlider: (patch: Partial<InstrumentSpecJson>, commit: boolean) => void;
  onUndo: () => void;
  onRedo: () => void;
  onResetView: () => void;
  onAutoStrikeToggle: (enabled: boolean) => void;
  onAutoStrikeInterval: (sec: number) => void;
}

interface SliderHandle {
  el: HTMLDivElement;
  setValue: (v: number) => void;
  setLabel: (s: string) => void;
}

function makeMiniSlider(
  label: string,
  min: number,
  max: number,
  step: number,
  initVal: number,
  fmt: (v: number) => string,
  onInput: (v: number) => void,
  onCommit?: (v: number) => void
): SliderHandle {
  const el = document.createElement('div');
  el.className = 'ff-field';
  const head = document.createElement('div');
  head.className = 'ff-field-row';
  const lbl = document.createElement('span');
  lbl.textContent = label;
  const valSpan = document.createElement('span');
  valSpan.className = 'ff-val';
  valSpan.textContent = fmt(initVal);
  head.append(lbl, valSpan);

  const input = document.createElement('input');
  input.type = 'range';
  input.className = 'ff-slider';
  input.min = String(min);
  input.max = String(max);
  input.step = String(step);
  input.value = String(initVal);

  const syncGrad = (v: number) => {
    const pct = Math.max(0, Math.min(100, ((v - min) / Math.max(1e-9, max - min)) * 100));
    input.style.setProperty('--val-pct', `${pct}%`);
  };
  syncGrad(initVal);

  input.addEventListener('input', () => {
    const v = parseFloat(input.value);
    valSpan.textContent = fmt(v);
    syncGrad(v);
    onInput(v);
  });
  input.addEventListener('change', () => {
    const v = parseFloat(input.value);
    onCommit?.(v);
  });

  el.append(head, input);
  return {
    el,
    setValue: (v: number) => {
      input.value = String(v);
      valSpan.textContent = fmt(v);
      syncGrad(v);
    },
    setLabel: (s: string) => {
      lbl.textContent = s;
    }
  };
}

export class WorkshopPanel {
  readonly leftRoot = document.createElement('div');
  readonly rightRoot = document.createElement('div');
  readonly hudBar = document.createElement('div');

  private activeTab: WorkshopTabId = 'shape';
  private tool: 'clay' | 'pen' = 'clay';
  private sigma = 0.26;
  private lang: Lang;
  private cb: WorkshopPanelCallbacks;

  private tabButtons = new Map<WorkshopTabId, HTMLButtonElement>();
  private tabBodies = new Map<WorkshopTabId, HTMLElement>();
  private clayBtn!: HTMLButtonElement;
  private penBtn!: HTMLButtonElement;
  private mirrorBtn!: HTMLButtonElement;
  private mirrorState = true;
  private sigmaCtl!: SliderHandle;
  private sizeCtl!: SliderHandle;
  private archCtl!: SliderHandle;
  private thickCtl!: SliderHandle;
  private taperCtl!: SliderHandle;

  private undoBtn!: HTMLButtonElement;
  private redoBtn!: HTMLButtonElement;
  private resetBtn!: HTMLButtonElement;
  private autoBtn!: HTMLButtonElement;
  private autoPlaying = true;
  private autoIntervalSec = 1.2;
  private intervalCtl!: SliderHandle;
  private hintBox!: HTMLDivElement;
  private rightHint!: HTMLDivElement;

  constructor(lang: Lang, cb: WorkshopPanelCallbacks) {
    this.lang = lang;
    this.cb = cb;
    this.buildLeft();
    this.buildHud();
    this.buildRight();
    this.setLanguage(lang);
  }

  private buildLeft(): void {
    this.leftRoot.className = 'ff-ws-left';

    const rail = document.createElement('div');
    rail.className = 'ff-ws-rail';

    const content = document.createElement('div');
    content.className = 'ff-ws-tab-content';

    const tabs: Array<{ id: WorkshopTabId; icon: IconName }> = [
      { id: 'shape', icon: 'clay' },
      { id: 'holes', icon: 'hole' },
      { id: 'ribs', icon: 'rib' },
      { id: 'support', icon: 'support' },
      { id: 'material', icon: 'material' }
    ];

    tabs.forEach(({ id, icon }) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `ff-ws-tab-btn${id === this.activeTab ? ' active' : ''}`;
      btn.innerHTML = iconSvg(icon, 16);
      btn.addEventListener('click', () => {
        this.activeTab = id;
        this.tabButtons.forEach((b, k) => b.classList.toggle('active', k === id));
        this.tabBodies.forEach((el, k) => (el.hidden = k !== id));
      });
      this.tabButtons.set(id, btn);
      rail.appendChild(btn);

      const pane = document.createElement('div');
      pane.className = 'ff-ws-pane';
      pane.hidden = id !== this.activeTab;
      this.tabBodies.set(id, pane);
      content.appendChild(pane);
    });

    // Shape tab content
    const shapePane = this.tabBodies.get('shape')!;
    const toolRow = document.createElement('div');
    toolRow.className = 'ff-segmented-wrap';
    this.clayBtn = document.createElement('button');
    this.clayBtn.type = 'button';
    this.clayBtn.className = 'ff-btn active';
    this.penBtn = document.createElement('button');
    this.penBtn.type = 'button';
    this.penBtn.className = 'ff-btn';

    this.clayBtn.addEventListener('click', () => {
      this.tool = 'clay';
      this.syncToolUi();
      this.cb.onToolChange('clay', this.sigma);
    });
    this.penBtn.addEventListener('click', () => {
      this.tool = 'pen';
      this.syncToolUi();
      this.cb.onToolChange('pen', this.sigma);
    });
    toolRow.append(this.clayBtn, this.penBtn);

    this.mirrorBtn = document.createElement('button');
    this.mirrorBtn.type = 'button';
    this.mirrorBtn.className = 'ff-btn ff-ws-mirror-btn active';
    this.mirrorBtn.addEventListener('click', () => {
      this.mirrorState = !this.mirrorState;
      this.mirrorBtn.classList.toggle('active', this.mirrorState);
      this.cb.onMirrorChange(this.mirrorState);
    });

    this.sigmaCtl = makeMiniSlider(
      'Sigma',
      0.12,
      0.60,
      0.01,
      this.sigma,
      (v) => `${Math.round((v * 180) / Math.PI)}°`,
      (v) => {
        this.sigma = v;
        this.cb.onToolChange(this.tool, this.sigma);
      }
    );

    this.sizeCtl = makeMiniSlider(
      'Size',
      0.20,
      1.50,
      0.01,
      0.60,
      (v) => `${v.toFixed(2)} m`,
      (v) => this.cb.onGeomSlider({ lengthM: v, widthM: v }, false),
      (v) => this.cb.onGeomSlider({ lengthM: v, widthM: v }, true)
    );

    this.archCtl = makeMiniSlider(
      'Arch',
      0.0,
      0.06,
      0.001,
      0.01,
      (v) => `${(v * 1000).toFixed(1)} mm`,
      (v) => this.cb.onGeomSlider({ archHeightM: v }, false),
      (v) => this.cb.onGeomSlider({ archHeightM: v }, true)
    );

    this.thickCtl = makeMiniSlider(
      'Thickness',
      0.0008,
      0.025,
      0.0002,
      0.004,
      (v) => `${(v * 1000).toFixed(1)} mm`,
      (v) => this.cb.onGeomSlider({ thicknessM: v }, false),
      (v) => this.cb.onGeomSlider({ thicknessM: v }, true)
    );

    this.taperCtl = makeMiniSlider(
      'Edge Taper',
      0.35,
      1.20,
      0.01,
      1.0,
      (v) => `${Math.round(v * 100)}%`,
      (v) => this.cb.onGeomSlider({ edgeTaperRatio: v }, false),
      (v) => this.cb.onGeomSlider({ edgeTaperRatio: v }, true)
    );

    this.hintBox = document.createElement('div');
    this.hintBox.className = 'ff-ws-hint';

    shapePane.append(
      toolRow,
      this.mirrorBtn,
      this.sigmaCtl.el,
      this.sizeCtl.el,
      this.archCtl.el,
      this.thickCtl.el,
      this.taperCtl.el,
      this.hintBox
    );

    // W3 placeholder panes for Holes/Ribs/Support/Material tabs
    (['holes', 'ribs', 'support', 'material'] as WorkshopTabId[]).forEach((id) => {
      const p = this.tabBodies.get(id)!;
      const box = document.createElement('div');
      box.className = 'ff-ws-hint';
      box.dataset.tabStub = id;
      p.appendChild(box);
    });

    this.leftRoot.append(rail, content);
  }

  private buildHud(): void {
    this.hudBar.className = 'ff-ws-hud-bar';

    this.undoBtn = document.createElement('button');
    this.undoBtn.type = 'button';
    this.undoBtn.className = 'ff-btn ff-btn-circle';
    this.undoBtn.innerHTML = iconSvg('undo', 14);
    this.undoBtn.addEventListener('click', () => this.cb.onUndo());

    this.redoBtn = document.createElement('button');
    this.redoBtn.type = 'button';
    this.redoBtn.className = 'ff-btn ff-btn-circle';
    this.redoBtn.innerHTML = iconSvg('redo', 14);
    this.redoBtn.addEventListener('click', () => this.cb.onRedo());

    this.resetBtn = document.createElement('button');
    this.resetBtn.type = 'button';
    this.resetBtn.className = 'ff-btn ff-btn-circle';
    this.resetBtn.innerHTML = iconSvg('reset-view', 14);
    this.resetBtn.addEventListener('click', () => this.cb.onResetView());

    this.autoBtn = document.createElement('button');
    this.autoBtn.type = 'button';
    this.autoBtn.className = 'ff-btn ff-btn-sm active';
    this.autoBtn.addEventListener('click', () => {
      this.autoPlaying = !this.autoPlaying;
      this.syncAutoUi();
      this.cb.onAutoStrikeToggle(this.autoPlaying);
    });

    this.intervalCtl = makeMiniSlider(
      '',
      0.5,
      3.0,
      0.1,
      this.autoIntervalSec,
      (v) => `${v.toFixed(1)}s`,
      (v) => {
        this.autoIntervalSec = v;
        this.cb.onAutoStrikeInterval(v);
      }
    );
    this.intervalCtl.el.classList.add('ff-ws-hud-interval');

    this.hudBar.append(this.undoBtn, this.redoBtn, this.resetBtn, this.autoBtn, this.intervalCtl.el);
    this.syncAutoUi();
  }

  private buildRight(): void {
    this.rightRoot.className = 'ff-ws-right';
    this.rightHint = document.createElement('div');
    this.rightHint.className = 'ff-ws-hint';
    this.rightRoot.appendChild(this.rightHint);
  }

  private syncToolUi(): void {
    this.clayBtn.classList.toggle('active', this.tool === 'clay');
    this.penBtn.classList.toggle('active', this.tool === 'pen');
    this.sigmaCtl.el.hidden = this.tool !== 'clay';
  }

  private syncAutoUi(): void {
    this.autoBtn.classList.toggle('active', this.autoPlaying);
    this.autoBtn.innerHTML = `${iconSvg(this.autoPlaying ? 'pause' : 'play', 12)} <span>${t('wsAutoStrike', this.lang)}</span>`;
  }

  setSigmaValue(sigma: number): void {
    this.sigma = sigma;
    this.sigmaCtl.setValue(sigma);
  }

  syncUndoRedo(canUndo: boolean, canRedo: boolean): void {
    this.undoBtn.disabled = !canUndo;
    this.redoBtn.disabled = !canRedo;
  }

  syncFromSpec(spec: InstrumentSpecJson): void {
    this.mirrorState = spec.outlineMirror !== false;
    this.mirrorBtn.classList.toggle('active', this.mirrorState);
    this.sizeCtl.setValue(spec.lengthM);
    this.archCtl.setValue(spec.archHeightM);
    this.thickCtl.setValue(spec.thicknessM);
    this.taperCtl.setValue(spec.edgeTaperRatio ?? 1.0);
  }

  setAutoPlaying(on: boolean): void {
    this.autoPlaying = on;
    this.syncAutoUi();
  }

  setLanguage(lang: Lang): void {
    this.lang = lang;
    const labelMap: Record<WorkshopTabId, string> = {
      shape: t('wsTabShape', lang),
      holes: t('wsTabHoles', lang),
      ribs: t('wsTabRibs', lang),
      support: t('wsTabSupport', lang),
      material: t('wsTabMaterial', lang)
    };
    this.tabButtons.forEach((btn, id) => {
      btn.title = labelMap[id];
      btn.setAttribute('aria-label', labelMap[id]);
    });

    this.clayBtn.innerHTML = `${iconSvg('clay', 13)} <span>${t('wsClay', lang)}</span>`;
    this.penBtn.innerHTML = `${iconSvg('pen', 13)} <span>${t('wsPen', lang)}</span>`;
    this.mirrorBtn.innerHTML = `${iconSvg('mirror', 13)} <span>${t('wsMirror', lang)}</span>`;

    this.sigmaCtl.setLabel(t('wsSigma', lang));
    this.sizeCtl.setLabel(t('wsSize', lang));
    this.archCtl.setLabel(t('wsArch', lang));
    this.thickCtl.setLabel(t('wsThick', lang));
    this.taperCtl.setLabel(t('wsTaper', lang));
    this.hintBox.textContent = t('wsHintDrag', lang);

    this.undoBtn.title = t('wsUndo', lang);
    this.undoBtn.setAttribute('aria-label', t('wsUndo', lang));
    this.redoBtn.title = t('wsRedo', lang);
    this.redoBtn.setAttribute('aria-label', t('wsRedo', lang));
    this.resetBtn.title = t('wsResetView', lang);
    this.resetBtn.setAttribute('aria-label', t('wsResetView', lang));
    this.syncAutoUi();
    this.intervalCtl.setLabel(t('wsInterval', lang));

    (['holes', 'ribs', 'support', 'material'] as WorkshopTabId[]).forEach((id) => {
      const box = this.tabBodies.get(id)?.querySelector('[data-tab-stub]') as HTMLElement | null;
      if (box) box.textContent = `${labelMap[id]} — ${t('wsComingW3', lang)}`;
    });

    this.rightHint.textContent = t('wsCompareStub', lang);
    this.syncToolUi();
  }
}
