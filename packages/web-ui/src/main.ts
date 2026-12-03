import '@fontsource/ibm-plex-sans/400.css';
import '@fontsource/ibm-plex-sans/500.css';
import '@fontsource/ibm-plex-sans/600.css';
import '@fontsource/ibm-plex-sans/700.css';
import '@fontsource/stix-two-text/500-italic.css';
import '@fontsource/stix-two-text/600.css';
import '@fontsource/stix-two-text/600-italic.css';

import './styles/tokens.css';
import './styles/app.css';

import { BrowserWasmBridge } from './audio/BrowserWasmBridge';
import { hasNativeHostBridge, NativeHostBridge } from './audio/NativeHostBridge';
import { startWebMidi } from './audio/MidiInput';
import { PianoKeyboard } from './components/PianoKeyboard';
import { AbxTestController } from './components/AbxTestModal';
import { PresetBrowser, PresetCatalogItem } from './components/PresetBrowser';
import { SpectrumAndModes, SpectrumViewMode } from './components/SpectrumAndModes';
import { DEFAULT_CHECKOUT_URL, isTrialMode, TRIAL_ALLOWED_SLUGS } from './config/edition';
import { getInitialLang, HELP_ITEMS, I18nKey, InstrumentCategory, Lang, saveLang, t, TIP_DICT } from './config/i18n';
import { describeVerificationStatus } from './config/verificationStatus';
import { computeStringPhysics, getAllowedExciters, STRING_MATERIALS } from './config/physicsRules';
import { applyHostPlatform } from './config/platform';
import { applyTheme, getInitialTheme, ThemeId, THEMES } from './config/themes';
import { iconSvg } from './ui/icons';
import { BRAND_ICON_SVG, BRAND_WORDMARK_SVG } from './brand/brandMarks';
import { buildConversionSpecFromBundle, makeCircleOutline } from './workshop/OutlineMath';
import { WorkshopHistory } from './workshop/WorkshopHistory';
import { WorkshopPanel } from './workshop/WorkshopPanel';
import {
  FactoryPresetItem,
  FormantBridge,
  InstrumentManifestEntry,
  InstrumentSpecJson,
  LicenseStatus,
  SolvedMeshBundle,
  SynthParamsJson
} from './protocol/BridgeProtocol';
import { decodeInstrumentHash, encodeInstrumentHash, hasInstrumentHash } from './protocol/UrlPresetCodec';
import { AcousticViewport3D, CameraPreset } from './viewport/AcousticViewport3D';
import { BodyVisMode } from './viewport/BodyMaterial';

const BODY_TYPES = [
  { value: 7, labelEn: 'Acoustic Guitar', labelJa: 'アコースティックギター' },
  { value: 8, labelEn: 'Violin / Cello Body', labelJa: 'バイオリン / チェロ胴' },
  { value: 2, labelEn: 'Marimba / Xylophone Bar', labelJa: '木琴・鉄琴バー (音板)' },
  { value: 1, labelEn: 'Bell / Singing Bowl', labelJa: '鐘・シンギングボウル' },
  { value: 6, labelEn: 'Metal Pipe / Chime Tube', labelJa: '金属パイプ・管 (チャイム / 笛)' },
  { value: 3, labelEn: 'Flat Plate (Metal / Wood)', labelJa: '平板・金属板 (プレート)' },
  { value: 4, labelEn: 'Resonant Box (Cajón / Drum)', labelJa: '共鳴ボックス (カホン・箱胴)' }
];

const HIDDEN_BODY_TYPES: Record<number, { labelEn: string; labelJa: string }> = {
  0: { labelEn: 'Grand Piano Soundboard (Preset)', labelJa: 'グランドピアノ響板 (プリセット専用)' },
  9: { labelEn: 'Workshop Custom Outline', labelJa: '工房カスタム輪郭' },
  10: { labelEn: 'Revolved 3D Object', labelJa: '回転体オブジェクト (3D)' }
};

const ROOM_TYPES = [
  { value: 0, labelEn: 'Anechoic Lab (Dry Direct)', labelJa: '無響計測室 (直接音のみ)' },
  { value: 1, labelEn: 'Luthier Workshop (4.8×3.8m Wood)', labelJa: '楽器工房 (4.8×3.8m 木質小部屋)' },
  { value: 2, labelEn: 'Recital Studio (9.5×7.2m)', labelJa: 'リサイタルスタジオ (9.5×7.2m)' },
  { value: 3, labelEn: 'Concert Hall (22×14m)', labelJa: 'コンサートホール (22×14m)' },
  { value: 4, labelEn: 'Stone Cathedral (34×18m)', labelJa: '石造り大聖堂 (34×18m)' }
];

const MATERIALS = [
  { value: 0, labelEn: 'Sitka Spruce (Orthotropic Wood)', labelJa: 'シトカ・スプルース (木材/異方性)', E: 13.8, aniso: 0.075, rho: 430, nu: 0.37, alpha: 1.6 },
  { value: 1, labelEn: 'Cast Bell Bronze', labelJa: '鋳造青銅 (ベルブロンズ)', E: 105.0, aniso: 1.0, rho: 8600, nu: 0.34, alpha: 0.42 },
  { value: 2, labelEn: 'Honduran Rosewood', labelJa: 'ホンジュラス・ローズウッド', E: 16.5, aniso: 0.11, rho: 840, nu: 0.35, alpha: 1.4 },
  { value: 3, labelEn: 'Optical Quartz Crystal', labelJa: '光学石英クリスタル', E: 72.0, aniso: 1.0, rho: 2200, nu: 0.17, alpha: 0.28 },
  { value: 4, labelEn: 'Tempered Spring Steel', labelJa: '焼入れバネ鋼 (スチール)', E: 205.0, aniso: 1.0, rho: 7850, nu: 0.29, alpha: 0.38 },
  { value: 5, labelEn: 'Aerospace Aluminum 6061', labelJa: '航空機用アルミ合金 6061', E: 69.0, aniso: 1.0, rho: 2700, nu: 0.33, alpha: 0.55 },
  { value: 6, labelEn: '24K Pure Gold (Ultra-Dense)', labelJa: '24K 純金 (超高密度金属)', E: 79.0, aniso: 1.0, rho: 19300, nu: 0.42, alpha: 0.65 },
  { value: 7, labelEn: 'Volcanic Obsidian (Glass)', labelJa: '黒曜石 (オブシディアン/火山ガラス)', E: 70.0, aniso: 1.0, rho: 2400, nu: 0.20, alpha: 0.22 },
  { value: 8, labelEn: 'Single-Crystal Diamond', labelJa: '単結晶ダイヤモンド', E: 1050.0, aniso: 1.0, rho: 3515, nu: 0.10, alpha: 0.12 },
  { value: 9, labelEn: 'Glacial Ice', labelJa: '氷河の氷 (クリオ・アイス)', E: 9.3, aniso: 1.0, rho: 917, nu: 0.33, alpha: 2.4 },
  { value: 10, labelEn: 'Titanium Grade 5', labelJa: 'チタン合金 Grade 5', E: 114.0, aniso: 1.0, rho: 4430, nu: 0.34, alpha: 0.34 },
  { value: 11, labelEn: 'Grenadilla Blackwood', labelJa: 'グラナディラ (管楽器黒檀)', E: 17.6, aniso: 0.14, rho: 1270, nu: 0.36, alpha: 1.9 },
  { value: 12, labelEn: 'Custom Exotic Material', labelJa: 'カスタム特殊素材', E: 85.0, aniso: 1.0, rho: 5000, nu: 0.30, alpha: 0.6 }
];

const BOUNDARIES = [
  { value: 0, labelEn: 'Clamped Rim', labelJa: '外周固定 (Clamped)' },
  { value: 1, labelEn: 'Pinned Edges', labelJa: '単純支持 (Pinned)' },
  { value: 2, labelEn: 'Free-Free Suspension', labelJa: '完全自由支持 (Free-Free)' },
  { value: 3, labelEn: 'Marimba Nodal Mounts', labelJa: 'マリンバ節点支持' },
  { value: 4, labelEn: 'Crown / Foot Mount', labelJa: '頂点・底面固定' }
];

interface UnifiedInstrumentEntry {
  key: string;
  slug: string;
  name: string;
  category: Exclude<InstrumentCategory, 'all' | 'exotic'>;
  isExotic: boolean;
  locked: boolean;
  source: { kind: 'preset'; index: number } | { kind: 'file'; file: string };
}

function classifyInstrument(slug: string, name: string): {
  category: Exclude<InstrumentCategory, 'all' | 'exotic'>;
  isExotic: boolean;
} {
  const s = `${slug} ${name}`.toLowerCase();
  const isExotic = /(gold|obsidian|diamond|cryo|ice|sapphire|titanium)/.test(s);
  if (/(wine-glass|gong|tam-tam|skillet|pan|tibetan-singing-bowl|tongue-drum)/.test(s)) {
    return { category: 'everyday', isExotic };
  }
  if (/(flute|clarinet|oboe|bore)/.test(s)) return { category: 'winds', isExotic };
  if (/(bell|marimba|bowl|glockenspiel|chime|drum)/.test(s)) return { category: 'percussion', isExotic };
  return { category: 'strings', isExotic };
}

function createSliderField(
  label: string,
  min: number,
  max: number,
  step: number,
  value: number,
  format: (v: number) => string,
  onInput: (v: number) => void,
  onChange?: (v: number) => void,
  opts?: { labelHtml?: boolean; tooltip?: string }
): {
  el: HTMLElement;
  setValue: (v: number) => void;
  setDefault: (v: number) => void;
  setLabel: (newLabel: string, asHtml?: boolean) => void;
  setTooltip: (tip: string) => void;
} {
  const wrap = document.createElement('div');
  wrap.className = 'ff-field';
  if (opts?.tooltip) wrap.title = opts.tooltip;

  const row = document.createElement('div');
  row.className = 'ff-field-row';
  const lbl = document.createElement('span');
  lbl.className = 'ff-field-label';
  if (opts?.labelHtml) lbl.innerHTML = label;
  else lbl.textContent = label;
  if (opts?.tooltip) lbl.title = opts.tooltip;

  const valSpan = document.createElement('span');
  valSpan.className = 'ff-field-value editable';
  valSpan.textContent = format(value);
  valSpan.title = 'Click to type value · Shift+Drag slider for fine tune';
  row.append(lbl, valSpan);

  const sliderWrap = document.createElement('div');
  sliderWrap.className = 'ff-slider-wrap';
  const ghost = document.createElement('span');
  ghost.className = 'ff-slider-ghost';

  const input = document.createElement('input');
  input.type = 'range';
  input.min = String(min);
  input.max = String(max);
  input.step = String(step);
  input.value = String(value);
  sliderWrap.append(ghost, input);

  let defaultVal = value;
  const pctOf = (v: number) => {
    const span = Math.max(max - min, 1e-9);
    return Math.max(0, Math.min(100, ((v - min) / span) * 100));
  };
  const updateFill = (v: number) => {
    input.style.setProperty('--pct', `${pctOf(v).toFixed(2)}%`);
  };
  const updateGhost = (v: number) => {
    ghost.style.left = `${pctOf(v).toFixed(2)}%`;
  };
  updateFill(value);
  updateGhost(defaultVal);

  const commitValue = (v: number, fireChange: boolean) => {
    const clamped = Math.max(min, Math.min(max, v));
    input.value = String(clamped);
    valSpan.textContent = format(clamped);
    updateFill(clamped);
    onInput(clamped);
    if (fireChange && onChange) onChange(clamped);
  };

  input.addEventListener('input', () => {
    const v = parseFloat(input.value);
    valSpan.textContent = format(v);
    updateFill(v);
    onInput(v);
  });
  input.addEventListener('dblclick', () => {
    commitValue(defaultVal, true);
  });
  if (onChange) {
    input.addEventListener('change', () => onChange(parseFloat(input.value)));
  }

  // Shift+Drag fine adjustment (0.18x sensitivity)
  let fineState: { pointerId: number; startX: number; startVal: number; changed: boolean } | null = null;
  input.addEventListener('pointerdown', (ev) => {
    if (!ev.shiftKey) return;
    ev.preventDefault();
    input.setPointerCapture(ev.pointerId);
    fineState = { pointerId: ev.pointerId, startX: ev.clientX, startVal: parseFloat(input.value), changed: false };
  });
  input.addEventListener('pointermove', (ev) => {
    if (!fineState || ev.pointerId !== fineState.pointerId) return;
    const width = Math.max(80, input.clientWidth || 160);
    const delta = ((ev.clientX - fineState.startX) / width) * (max - min) * 0.18;
    const snapped = Math.round((fineState.startVal + delta) / step) * step;
    fineState.changed = true;
    commitValue(snapped, false);
  });
  const endFine = (ev: PointerEvent) => {
    if (!fineState || ev.pointerId !== fineState.pointerId) return;
    const wasChanged = fineState.changed;
    fineState = null;
    try { input.releasePointerCapture(ev.pointerId); } catch { /* ignore */ }
    if (wasChanged && onChange) onChange(parseFloat(input.value));
  };
  input.addEventListener('pointerup', endFine);
  input.addEventListener('pointercancel', endFine);

  // Click-to-type direct numeric edit
  valSpan.addEventListener('click', () => {
    const cur = parseFloat(input.value);
    const numInput = document.createElement('input');
    numInput.type = 'text';
    numInput.className = 'ff-inline-num-input';
    numInput.value = Number.isInteger(step) ? String(Math.round(cur)) : cur.toPrecision(4).replace(/\.?0+$/, '');
    let finished = false;
    const finish = (apply: boolean) => {
      if (finished) return;
      finished = true;
      if (apply) {
        const parsed = parseFloat(numInput.value);
        if (Number.isFinite(parsed)) {
          commitValue(parsed, true);
        }
      }
      numInput.replaceWith(valSpan);
    };
    numInput.addEventListener('keydown', (e) => {
      e.stopPropagation();
      if (e.key === 'Enter') {
        e.preventDefault();
        finish(true);
      } else if (e.key === 'Escape') {
        e.preventDefault();
        finish(false);
      }
    });
    numInput.addEventListener('blur', () => finish(true));
    valSpan.replaceWith(numInput);
    numInput.focus();
    numInput.select();
  });

  wrap.append(row, sliderWrap);
  return {
    el: wrap,
    setValue: (v: number) => {
      input.value = String(v);
      valSpan.textContent = format(v);
      updateFill(v);
    },
    setDefault: (v: number) => {
      defaultVal = v;
      updateGhost(v);
    },
    setLabel: (newLabel: string, asHtml?: boolean) => {
      if (asHtml) lbl.innerHTML = newLabel;
      else lbl.textContent = newLabel;
    },
    setTooltip: (tip: string) => {
      wrap.title = tip;
      lbl.title = tip;
    }
  };
}

async function bootstrap(): Promise<void> {
  let lang: Lang = getInitialLang();
  let currentTheme: ThemeId = getInitialTheme();
  applyTheme(currentTheme);

  const urlTrialMode = isTrialMode();
  let licenseStatus: LicenseStatus | null = null;
  let showTelemetryHud = true;
  let showVirtualMics = true;
  try {
    const st = localStorage.getItem('ff-show-telemetry');
    if (st === '0') showTelemetryHud = false;
    const sm = localStorage.getItem('ff-show-mics');
    if (sm === '0') showVirtualMics = false;
  } catch {
    /* ignore */
  }

  const root = document.getElementById('app')!;
  root.innerHTML = `
    <div class="ff-shell" id="ff-shell">
      <header class="ff-topbar">
        <div class="ff-topbar-left">
          <div class="ff-brand" title="Altview Audio — FormantForge">
            ${BRAND_ICON_SVG}
            ${BRAND_WORDMARK_SVG}
          </div>

          <div class="ff-mode-switch" role="tablist" aria-label="Workspace mode">
            <button class="ff-mode-btn active" id="mode-lab-btn" type="button">Lab</button>
            <button class="ff-mode-btn" id="mode-perform-btn" type="button">Perform</button>
            <button class="ff-mode-btn" id="mode-workshop-btn" type="button">Workshop</button>
          </div>
        </div>

        <div class="ff-topbar-center">
          <div class="ff-cat-strip" id="category-strip" role="tablist" aria-label="Instrument category"></div>
          <div class="ff-inst-nav" id="inst-nav">
            <button class="ff-btn ff-step-btn" id="prev-inst-btn" type="button" title="Previous Instrument">‹</button>
            <select id="library-select" class="ff-library-sr" aria-label="Instrument selector" tabindex="-1" disabled>
              <option value="">Loading...</option>
            </select>
            <button class="ff-btn ff-step-btn" id="next-inst-btn" type="button" title="Next Instrument">›</button>
            <button class="ff-btn ff-btn-circle ff-knead-btn" id="knead-btn" type="button" title="Knead in Workshop"></button>
          </div>
        </div>

        <div class="ff-header-right">
          <button class="ff-btn ff-btn-sm amber" id="trial-badge-btn" type="button" hidden>TRIAL</button>
          <button class="ff-btn ff-btn-sm" id="ab-btn" type="button">A/B</button>
          <button class="ff-btn ff-btn-sm" id="mutate-btn" type="button">Mutate</button>
          <button class="ff-btn ff-btn-sm" id="save-ffinst-btn" type="button">Save</button>
          <button class="ff-btn ff-btn-sm amber" id="audio-unlock-btn" type="button" hidden>Enable Audio</button>
        </div>
      </header>

      <aside class="ff-drawer ff-drawer-left" id="left-drawer"></aside>

      <main class="ff-viewport-stage" id="viewport-stage">
        <button class="ff-edge-tab ff-edge-tab-left" id="edge-tab-left" type="button" aria-label="Toggle left panel">‹</button>
        <button class="ff-edge-tab ff-edge-tab-right" id="edge-tab-right" type="button" aria-label="Toggle right panel">›</button>

        <div class="ff-hud-overlay" id="hud-overlay">
          <div class="ff-hud-title" id="hud-preset-name">Grand Spruce Piano Soundboard</div>
          <div class="ff-hud-mono" id="hud-stats"><span class="ff-math">f<sub>0</sub></span>: -- Hz</div>
          <button class="ff-hud-verify-link" id="hud-verify-btn" type="button"></button>
        </div>

        <div class="ff-hud-actions">
          <div class="ff-solve-banner" id="solve-banner">Solving FEM...</div>
          <button class="ff-btn ff-btn-circle" id="showcase-btn" type="button" title="Showcase"></button>
          <button class="ff-btn ff-btn-circle" id="help-btn" type="button" title="Help">?</button>
          <button class="ff-btn ff-btn-circle" id="settings-btn" type="button" title="Settings"></button>
        </div>
        <div class="ff-viewport-dock" id="viewport-dock" aria-label="Viewport tools">
          <div class="ff-vp-group" role="group" aria-label="Render mode">
            <button class="ff-vp-pill active" id="vp-vis-material" type="button">PBR</button>
            <button class="ff-vp-pill" id="vp-vis-heatmap" type="button">Phase</button>
            <button class="ff-vp-pill" id="vp-vis-chladni" type="button">Chladni</button>
            <button class="ff-vp-pill" id="vp-vis-xray" type="button">Wire</button>
          </div>
          <span class="ff-vp-sep" aria-hidden="true"></span>
          <div class="ff-vp-group" role="group" aria-label="Field overlay">
            <button class="ff-vp-pill" id="vp-rad-btn" type="button">Rad</button>
            <button class="ff-vp-pill" id="vp-mic-btn" type="button">Mics</button>
          </div>
          <span class="ff-vp-sep" aria-hidden="true"></span>
          <div class="ff-vp-group" role="group" aria-label="Camera presets">
            <button class="ff-vp-pill" id="vp-cam-iso" type="button">Iso</button>
            <button class="ff-vp-pill" id="vp-cam-top" type="button">Top</button>
            <button class="ff-vp-pill" id="vp-cam-side" type="button">Side</button>
          </div>
        </div>
        <div class="ff-drop-overlay" id="vp-drop-overlay" hidden>
          <div class="ff-drop-title" id="vp-drop-title">Drop 3D Mesh (.OBJ / .STL)</div>
          <div class="ff-drop-hint" id="vp-drop-hint">Solve real-time FEM acoustic modes from your 3D geometry</div>
        </div>
        <button class="ff-btn ff-btn-sm ff-showcase-exit" id="showcase-exit-btn" type="button" hidden>Exit Showcase (Esc)</button>
      </main>

      <aside class="ff-drawer ff-drawer-right" id="right-drawer"></aside>

      <footer class="ff-bottom-dock">
        <section class="ff-spectrum-panel">
          <div class="ff-spectrum-head">
            <span id="mode-head-label">Modal Eigenfrequencies</span>
            <button class="ff-btn ff-btn-sm" id="all-modes-btn" type="button" style="display:none; padding:1px 7px; font-size:9.5px;">All Modes</button>
            <div class="ff-spec-tabs" role="tablist" aria-label="Analyzer view">
              <button class="ff-spec-tab active" id="spec-tab-modes" type="button">Modes</button>
              <button class="ff-spec-tab" id="spec-tab-wave" type="button">Wave</button>
              <button class="ff-spec-tab" id="spec-tab-both" type="button">Both</button>
            </div>
            <span id="peak-db-label">Peak: -inf dB</span>
          </div>
          <canvas id="ff-spectrum-canvas"></canvas>
        </section>

        <section class="ff-keyboard-panel">
          <div class="ff-kb-toolbar">
            <div style="display:flex; align-items:center; gap:6px;">
              <button class="ff-btn ff-btn-sm" id="oct-down-btn" type="button">Oct -</button>
              <span id="oct-range-label" style="font-family: var(--font-mono); font-variant-numeric: tabular-nums; color: var(--text-primary);">C3–G5</span>
              <button class="ff-btn ff-btn-sm" id="oct-up-btn" type="button">Oct +</button>
            </div>
            <div style="display:flex; align-items:center; gap:6px;">
              <button class="ff-btn ff-btn-sm" id="audition-btn" type="button">▶ Audition</button>
              <button class="ff-btn ff-btn-sm" id="sustain-btn" type="button">Sustain</button>
              <button class="ff-btn ff-btn-sm" id="panic-btn" type="button">Panic</button>
              <button class="ff-btn ff-btn-sm" id="rec-btn" type="button" hidden>Rec</button>
              <span class="ff-rec-time" id="rec-time" hidden>0:00</span>
            </div>
          </div>
          <div class="ff-kb-keys" id="kb-keys"></div>
        </section>
      </footer>

      <div class="ff-footerbar">
        <div class="ff-footer-left">
          <span class="ff-footer-brand" id="footer-brand">Altview Audio · FormantForge</span>
          <span class="ff-footer-modes" id="footer-modes"></span>
          <span class="ff-midi-status" id="midi-status" hidden></span>
        </div>
        <div class="ff-footer-right">
          <label class="ff-footer-control">
            <span id="footer-scale-lbl">UI</span>
            <select id="ui-scale-select" class="ff-footer-select" aria-label="UI Scale">
              <option value="0.85">85%</option>
              <option value="0.95">95%</option>
              <option value="1" selected>100%</option>
              <option value="1.15">115%</option>
            </select>
          </label>
          <label class="ff-footer-control" id="win-size-wrap" hidden>
            <span id="footer-win-lbl">Window</span>
            <select id="win-size-select" class="ff-footer-select" aria-label="Window Size">
              <option value="940x600">940×600</option>
              <option value="1160x720" selected>1160×720</option>
              <option value="1400x840">1400×840</option>
              <option value="1600x920">1600×920</option>
            </select>
          </label>
        </div>
      </div>

      <!-- Hidden file inputs triggered from Settings Modal -->
      <input id="ffinst-file-input" type="file" accept=".json,.ffinst.json" hidden />
      <input id="mesh-file-input" type="file" accept=".obj,.stl" hidden />

      <!-- Modal Host -->
      <div class="ff-modal-backdrop" id="modal-backdrop" hidden>
        <div class="ff-modal" role="dialog" aria-modal="true" aria-labelledby="modal-title">
          <div class="ff-modal-head">
            <div style="display:flex; align-items:center; gap:8px;">
              <button class="ff-btn ff-btn-sm" id="modal-back-btn" type="button">← Back</button>
              <span class="ff-modal-title" id="modal-title">Modal</span>
            </div>
            <button class="ff-btn ff-btn-circle" id="modal-close-btn" type="button" aria-label="Close">×</button>
          </div>
          <div class="ff-modal-body" id="modal-body"></div>
          <div class="ff-modal-actions" id="modal-actions" hidden></div>
        </div>
      </div>
    </div>
  `;

  const shellEl = document.getElementById('ff-shell')!;
  const viewportEl = document.getElementById('viewport-stage')!;
  const leftDrawer = document.getElementById('left-drawer')!;
  const rightDrawer = document.getElementById('right-drawer')!;
  const solveBanner = document.getElementById('solve-banner')!;
  const hudOverlay = document.getElementById('hud-overlay')!;
  const hudName = document.getElementById('hud-preset-name')!;
  const hudStats = document.getElementById('hud-stats')!;
  const hudVerifyBtn = document.getElementById('hud-verify-btn') as HTMLButtonElement;
  const footerModes = document.getElementById('footer-modes')!;
  const peakLabel = document.getElementById('peak-db-label')!;
  const audioBtn = document.getElementById('audio-unlock-btn')!;
  const saveBtn = document.getElementById('save-ffinst-btn')!;
  const abBtn = document.getElementById('ab-btn')!;
  const mutateBtn = document.getElementById('mutate-btn')!;
  const prevInstBtn = document.getElementById('prev-inst-btn')!;
  const nextInstBtn = document.getElementById('next-inst-btn')!;
  const auditionBtn = document.getElementById('audition-btn')!;
  const showcaseBtn = document.getElementById('showcase-btn')!;
  const showcaseExitBtn = document.getElementById('showcase-exit-btn')!;
  const specTabModes = document.getElementById('spec-tab-modes')!;
  const specTabWave = document.getElementById('spec-tab-wave')!;
  const specTabBoth = document.getElementById('spec-tab-both')!;
  const trialBadgeBtn = document.getElementById('trial-badge-btn')!;
  const helpBtn = document.getElementById('help-btn')!;
  const settingsBtn = document.getElementById('settings-btn')!;
  const categoryStrip = document.getElementById('category-strip')!;
  const instNavEl = document.getElementById('inst-nav')!;
  const librarySel = document.getElementById('library-select') as HTMLSelectElement;

  const modalBackdrop = document.getElementById('modal-backdrop')!;
  const modalTitle = document.getElementById('modal-title')!;
  const modalBody = document.getElementById('modal-body')!;
  const modalActions = document.getElementById('modal-actions')!;
  const modalBackBtn = document.getElementById('modal-back-btn')!;
  const modalCloseBtn = document.getElementById('modal-close-btn')!;

  const hostPlatform = applyHostPlatform();
  const bridge: FormantBridge = hasNativeHostBridge() ? new NativeHostBridge(hostPlatform) : new BrowserWasmBridge();
  const viewport = new AcousticViewport3D(viewportEl);
  const spectrum = new SpectrumAndModes(document.getElementById('ff-spectrum-canvas') as HTMLCanvasElement);

  const isTrialLocked = (): boolean =>
    urlTrialMode || (hostPlatform !== 'ios' && Boolean(licenseStatus?.required && !licenseStatus.licensed));

  viewport.setShowMics(showVirtualMics);
  hudStats.hidden = !showTelemetryHud;
  hudVerifyBtn.hidden = !showTelemetryHud;

  trialBadgeBtn.hidden = !isTrialLocked();
  if (bridge.backendKind === 'browser-wasm') {
    audioBtn.hidden = false;
  }

  const vpVisBtns: Record<BodyVisMode, HTMLButtonElement> = {
    material: document.getElementById('vp-vis-material') as HTMLButtonElement,
    heatmap: document.getElementById('vp-vis-heatmap') as HTMLButtonElement,
    chladni: document.getElementById('vp-vis-chladni') as HTMLButtonElement,
    xray: document.getElementById('vp-vis-xray') as HTMLButtonElement
  };
  const vpRadBtn = document.getElementById('vp-rad-btn') as HTMLButtonElement;
  const vpMicBtn = document.getElementById('vp-mic-btn') as HTMLButtonElement;
  const vpCamBtns: Record<CameraPreset, HTMLButtonElement> = {
    iso: document.getElementById('vp-cam-iso') as HTMLButtonElement,
    top: document.getElementById('vp-cam-top') as HTMLButtonElement,
    side: document.getElementById('vp-cam-side') as HTMLButtonElement
  };

  const applyVisMode = (mode: BodyVisMode) => {
    viewport.setVisMode(mode);
    (Object.keys(vpVisBtns) as BodyVisMode[]).forEach((k) => {
      vpVisBtns[k].classList.toggle('active', k === mode);
    });
  };
  (Object.keys(vpVisBtns) as BodyVisMode[]).forEach((mode) => {
    vpVisBtns[mode].addEventListener('click', () => applyVisMode(mode));
  });

  let radLobeOn = false;
  vpRadBtn.addEventListener('click', () => {
    radLobeOn = !radLobeOn;
    vpRadBtn.classList.toggle('active', radLobeOn);
    viewport.setShowRadiation(radLobeOn);
  });

  const syncMicVisibility = (visible: boolean) => {
    showVirtualMics = visible;
    viewport.setShowMics(visible);
    vpMicBtn.classList.toggle('active', visible);
    try {
      localStorage.setItem('ff-show-mics', visible ? '1' : '0');
    } catch {
      /* ignore */
    }
  };
  syncMicVisibility(showVirtualMics);
  vpMicBtn.addEventListener('click', () => syncMicVisibility(!showVirtualMics));

  (Object.keys(vpCamBtns) as CameraPreset[]).forEach((preset) => {
    vpCamBtns[preset].addEventListener('click', () => {
      viewport.setCameraPreset(preset);
    });
  });

  let showcaseMode = false;
  showcaseBtn.innerHTML = iconSvg('maximize', 14);
  settingsBtn.innerHTML = iconSvg('settings', 14);
  const setShowcaseMode = (on: boolean) => {
    showcaseMode = on;
    shellEl.classList.toggle('showcase-mode', on);
    showcaseExitBtn.hidden = !on;
    window.dispatchEvent(new Event('resize'));
  };
  showcaseBtn.addEventListener('click', () => setShowcaseMode(true));
  showcaseExitBtn.addEventListener('click', () => setShowcaseMode(false));

  const abxController = new AbxTestController();
  let activeModalKind: 'settings' | 'help' | 'save' | 'trial' | 'verify' | null = null;
  const closeModal = () => {
    if (activeModalKind === 'verify') {
      abxController.stopAudio();
    }
    activeModalKind = null;
    modalBackdrop.hidden = true;
    modalBody.innerHTML = '';
    modalActions.innerHTML = '';
    modalActions.hidden = true;
  };
  modalBackBtn.addEventListener('click', closeModal);
  modalCloseBtn.addEventListener('click', closeModal);
  modalBackdrop.addEventListener('click', (ev) => {
    if (ev.target === modalBackdrop) closeModal();
  });
  window.addEventListener('keydown', (ev) => {
    if (ev.key === 'Escape') {
      if (activeModalKind !== null) closeModal();
      else if (showcaseMode) setShowcaseMode(false);
    }
  });

  // Edge slide handles & Lab/Perform/Workshop state
  const labBtn = document.getElementById('mode-lab-btn')!;
  const performBtn = document.getElementById('mode-perform-btn')!;
  const workshopBtn = document.getElementById('mode-workshop-btn')!;
  const kneadBtn = document.getElementById('knead-btn') as HTMLButtonElement;
  kneadBtn.innerHTML = iconSvg('workshop', 14);
  const edgeLeftBtn = document.getElementById('edge-tab-left')!;
  const edgeRightBtn = document.getElementById('edge-tab-right')!;

  let workspaceMode: 'lab' | 'perform' | 'workshop' = 'lab';
  let lastAppliedBundle: SolvedMeshBundle | null = null;
  let lastCommittedFreqs: Float32Array | null = null;
  let workshopStrikeVertex = -1;
  let workshopAutoEnabled = true;
  let workshopAutoIntervalMs = 1200;
  let workshopAutoTimer: number | null = null;
  let slowSolveTimer: number | null = null;
  const workshopHistory = new WorkshopHistory<InstrumentSpecJson>(100);

  const cloneSpec = (s: InstrumentSpecJson): InstrumentSpecJson => JSON.parse(JSON.stringify(s));

  const stopAutoStrikeLoop = () => {
    if (workshopAutoTimer !== null) {
      window.clearInterval(workshopAutoTimer);
      workshopAutoTimer = null;
    }
  };

  const triggerSingleAutoStrike = () => {
    if (workspaceMode !== 'workshop' || !workshopAutoEnabled || !lastAppliedBundle) return;
    const nv = lastAppliedBundle.vertexCount;
    if (nv <= 0) return;
    const vid = workshopStrikeVertex >= 0 && workshopStrikeVertex < nv ? workshopStrikeVertex : Math.floor(nv * 0.35);
    const uvs = lastAppliedBundle.uvs;
    if (uvs && uvs.length > vid * 2 + 1) {
      viewport.triggerVisualStrikeAtUv(uvs[vid * 2], uvs[vid * 2 + 1]);
    }
    viewport.triggerExciterStrike();
    bridge.strikeVertex(vid, 0.7);
  };

  const restartAutoStrikeLoop = () => {
    stopAutoStrikeLoop();
    if (workspaceMode !== 'workshop' || !workshopAutoEnabled) return;
    workshopAutoTimer = window.setInterval(triggerSingleAutoStrike, workshopAutoIntervalMs);
  };

  const syncDrawerVisibilityForWorkspace = () => {
    const isWs = workspaceMode === 'workshop';
    Array.from(leftDrawer.children).forEach((el) => {
      const htmlEl = el as HTMLElement;
      if (htmlEl === workshopPanel.leftRoot) htmlEl.hidden = !isWs;
      else htmlEl.hidden = isWs;
    });
    Array.from(rightDrawer.children).forEach((el) => {
      const htmlEl = el as HTMLElement;
      if (htmlEl === workshopPanel.rightRoot) htmlEl.hidden = !isWs;
      else htmlEl.hidden = isWs;
    });
    workshopPanel.hudBar.hidden = !isWs;
    shellEl.classList.toggle('workshop-mode', isWs);
  };

  const syncDrawerButtons = () => {
    const leftHidden = shellEl.classList.contains('hide-left') || shellEl.classList.contains('perform-mode');
    const rightHidden = shellEl.classList.contains('hide-right');
    edgeLeftBtn.textContent = leftHidden ? '›' : '‹';
    edgeRightBtn.textContent = rightHidden ? '‹' : '›';
    labBtn.classList.toggle('active', workspaceMode === 'lab' && !leftHidden);
    performBtn.classList.toggle('active', workspaceMode === 'perform' || (workspaceMode === 'lab' && leftHidden));
    workshopBtn.classList.toggle('active', workspaceMode === 'workshop');
  };

  // Defer full Workshop controller wiring until activeSpec & syncAllControls exist below
  let onWsToolChange: (tool: 'clay' | 'pen', sigma: number) => void = () => {};
  let onWsMirrorChange: (mirror: boolean) => void = () => {};
  let onWsGeomSlider: (patch: Partial<InstrumentSpecJson>, commit: boolean) => void = () => {};
  let onWsUndo: () => void = () => {};
  let onWsRedo: () => void = () => {};
  let onWsAutoToggle: (on: boolean) => void = () => {};
  let onWsAutoInterval: (sec: number) => void = () => {};
  let onEnterWorkshop: () => void = () => {};
  let onExitWorkshop: (target: 'lab' | 'perform') => void = () => {};

  const workshopPanel = new WorkshopPanel(lang, {
    onToolChange: (tool, sigma) => onWsToolChange(tool, sigma),
    onMirrorChange: (mirror) => onWsMirrorChange(mirror),
    onGeomSlider: (patch, commit) => onWsGeomSlider(patch, commit),
    onUndo: () => onWsUndo(),
    onRedo: () => onWsRedo(),
    onResetView: () => viewport.resetCameraView(),
    onAutoStrikeToggle: (on) => onWsAutoToggle(on),
    onAutoStrikeInterval: (sec) => onWsAutoInterval(sec)
  });
  workshopPanel.leftRoot.hidden = true;
  workshopPanel.rightRoot.hidden = true;
  workshopPanel.hudBar.hidden = true;
  leftDrawer.appendChild(workshopPanel.leftRoot);
  rightDrawer.appendChild(workshopPanel.rightRoot);
  viewportEl.appendChild(workshopPanel.hudBar);

  // Compact (phone) layout: drawers become slide-over sheets above the 3D stage,
  // only one open at a time. Desktop/iPad keep the side-by-side columns.
  const compactMql = window.matchMedia('(max-width: 760px), (max-height: 500px)');
  const isCompact = () => shellEl.classList.contains('is-compact');
  const leftOpen = () => !shellEl.classList.contains('hide-left') && !shellEl.classList.contains('perform-mode');
  const rightOpen = () => !shellEl.classList.contains('hide-right');
  const openLeft = () => {
    shellEl.classList.remove('perform-mode', 'hide-left');
    if (isCompact()) shellEl.classList.add('hide-right');
  };
  const openRight = () => {
    shellEl.classList.remove('hide-right');
    if (isCompact()) shellEl.classList.add('hide-left');
  };
  const closeSheets = () => {
    shellEl.classList.add('hide-left', 'hide-right');
    syncDrawerButtons();
  };

  edgeLeftBtn.addEventListener('click', () => {
    if (leftOpen()) shellEl.classList.add('hide-left');
    else openLeft();
    syncDrawerButtons();
  });
  edgeRightBtn.addEventListener('click', () => {
    if (rightOpen()) shellEl.classList.add('hide-right');
    else openRight();
    syncDrawerButtons();
  });
  labBtn.addEventListener('click', () => {
    if (workspaceMode === 'workshop') onExitWorkshop('lab');
    else workspaceMode = 'lab';
    openLeft();
    if (!isCompact()) shellEl.classList.remove('hide-right');
    syncDrawerButtons();
  });
  performBtn.addEventListener('click', () => {
    if (workspaceMode === 'workshop') onExitWorkshop('perform');
    else workspaceMode = 'perform';
    shellEl.classList.add('perform-mode');
    if (isCompact()) shellEl.classList.add('hide-right');
    syncDrawerButtons();
  });
  workshopBtn.addEventListener('click', () => onEnterWorkshop());
  kneadBtn.addEventListener('click', () => onEnterWorkshop());

  // Tapping the dimmed stage behind an open sheet closes it instead of striking the instrument.
  viewportEl.addEventListener(
    'pointerdown',
    (ev) => {
      if (!isCompact() || (!leftOpen() && !rightOpen())) return;
      const target = ev.target as HTMLElement;
      if (target.closest('.ff-edge-tab, .ff-hud-actions, .ff-hud-verify-link')) return;
      ev.preventDefault();
      ev.stopPropagation();
      closeSheets();
    },
    { capture: true }
  );

  const applyCompact = (compact: boolean) => {
    shellEl.classList.toggle('is-compact', compact);
    if (compact) {
      // Start with the instrument visible; panels open on demand.
      shellEl.classList.add('perform-mode', 'hide-right');
    } else {
      shellEl.classList.remove('perform-mode', 'hide-left', 'hide-right');
    }
    keyboard.setCompact(compact);
    syncDrawerButtons();
  };

  const modeHead = document.getElementById('mode-head-label')!;
  const allModesBtn = document.getElementById('all-modes-btn')!;
  let currentHoverHeader = '';
  spectrum.onHeaderText((text) => {
    currentHoverHeader = text;
    modeHead.textContent = text || t('modalFreqs', lang);
    modeHead.style.color = text ? 'var(--wave-cyan)' : '';
  });
  spectrum.onSelectMode((idx) => {
    viewport.setInspectedMode(idx);
    allModesBtn.style.display = idx === null ? 'none' : '';
    if (idx !== null) {
      const f = spectrum.getModeFrequency(idx);
      if (f && f > 0) {
        const note = Math.max(24, Math.min(108, Math.round(69 + 12 * Math.log2(f / 440))));
        bridge.noteOn(note, 0.45);
        window.setTimeout(() => bridge.noteOff(note), 260);
      }
    }
  });
  allModesBtn.addEventListener('click', () => spectrum.selectMode(null));

  const setSpectrumView = (m: SpectrumViewMode) => {
    spectrum.setViewMode(m);
    specTabModes.classList.toggle('active', m === 'modes');
    specTabWave.classList.toggle('active', m === 'wave');
    specTabBoth.classList.toggle('active', m === 'both');
  };
  specTabModes.addEventListener('click', () => setSpectrumView('modes'));
  specTabWave.addEventListener('click', () => setSpectrumView('wave'));
  specTabBoth.addEventListener('click', () => setSpectrumView('both'));

  const keyboard = new PianoKeyboard(document.getElementById('kb-keys')!, {
    onNoteOn: (note, vel) => {
      viewport.triggerExciterStrike();
      bridge.noteOn(note, vel);
    },
    onNoteOff: (note) => bridge.noteOff(note)
  });
  keyboard.setOctaveLabel(document.getElementById('oct-range-label')!);
  applyCompact(compactMql.matches);
  compactMql.addEventListener('change', (ev) => applyCompact(ev.matches));

  let presets: FactoryPresetItem[] = [];
  let activeSpec: InstrumentSpecJson;
  let activeSynth: SynthParamsJson;
  let customMeshCache: { bytes: Uint8Array; filename: string } | null = null;
  let solveDebounceTimer: number | null = null;
  let activeCategory: InstrumentCategory = 'all';
  let unifiedCatalog: UnifiedInstrumentEntry[] = [];
  let selectedInstrumentKey = 'grand-spruce-piano';

  const setAudioUnlockedState = (ok: boolean) => {
    if (ok && bridge.backendKind === 'browser-wasm') {
      audioBtn.hidden = true;
    }
  };

  audioBtn.addEventListener('click', async () => {
    const ok = await bridge.unlockAudio();
    setAudioUnlockedState(ok);
  });

  const firstGestureUnlock = async () => {
    const ok = await bridge.unlockAudio();
    if (ok) {
      setAudioUnlockedState(true);
      window.removeEventListener('pointerdown', firstGestureUnlock);
      window.removeEventListener('keydown', firstGestureUnlock);
    }
  };
  window.addEventListener('pointerdown', firstGestureUnlock);
  window.addEventListener('keydown', firstGestureUnlock);

  viewport.onStrike((vertexId, u, v, vel) => {
    activeSynth.strikeU = u;
    activeSynth.strikeV = v;
    bridge.setParam('strikeU', u);
    bridge.setParam('strikeV', v);
    bridge.strikeVertex(vertexId, vel, -1);
  });

  let lastPeakDbText = '-inf dB';
  bridge.onTelemetry((frame) => {
    viewport.applyTelemetry(frame);
    spectrum.updateTelemetry(frame);
    lastPeakDbText = frame.peakLevel > 1e-5 ? `${(20 * Math.log10(frame.peakLevel)).toFixed(1)} dB` : '-inf dB';
    peakLabel.textContent = `${t('peakLabel', lang)}: ${lastPeakDbText}`;
  });

  const syncVerificationHud = () => {
    if (!activeSpec) return;
    const vs = describeVerificationStatus(activeSpec, customMeshCache !== null, lang);
    hudVerifyBtn.textContent = vs.hudLine;
    hudVerifyBtn.title = `${vs.scopeNote} — ${t('verifyTooltip', lang)}`;
    hudVerifyBtn.hidden = !showTelemetryHud;
  };

  let hudFlashTimer: number | null = null;
  const applySolvedBundle = (bundle: SolvedMeshBundle, label: string) => {
    solveBanner.classList.remove('visible');
    viewport.setWorkshopSolving(false);
    if (slowSolveTimer !== null) {
      window.clearTimeout(slowSolveTimer);
      slowSolveTimer = null;
    }
    if (bundle.error) {
      hudStats.textContent = bundle.error;
      return;
    }
    lastAppliedBundle = bundle;
    viewport.setMeshBundle(bundle, {
      thicknessM: activeSpec.thicknessM,
      ribHeightM: activeSpec.ribHeightM
    });
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);
    spectrum.setGhostFrequencies(workspaceMode === 'workshop' ? lastCommittedFreqs : null);
    spectrum.setModeFrequencies(bundle.modeFreqs);
    const f0 = bundle.modeFreqs.length > 0 ? bundle.modeFreqs[0].toFixed(1) : '--';
    const helm = bundle.helmholtzFreqHz > 1 ? ` · Air ${bundle.helmholtzFreqHz.toFixed(0)} Hz` : '';
    hudName.textContent = label;
    hudStats.innerHTML = `<span class="ff-math">f<sub>0</sub></span>: ${f0} Hz · FEM ${bundle.femModeCount} + Tail ${bundle.tailModeCount}${helm}`;
    syncVerificationHud();
    footerModes.textContent = `${bundle.modeFreqs.length} modes`;
    hudOverlay.classList.add('fem-flash');
    if (hudFlashTimer !== null) window.clearTimeout(hudFlashTimer);
    hudFlashTimer = window.setTimeout(() => hudOverlay.classList.remove('fem-flash'), 450);
  };

  let femSolveSeq = 0;
  const triggerFemSolve = (label?: string) => {
    solveBanner.classList.add('visible');
    const seq = ++femSolveSeq;
    if (solveDebounceTimer !== null) window.clearTimeout(solveDebounceTimer);
    solveDebounceTimer = window.setTimeout(async () => {
      const bundle = customMeshCache
        ? await bridge.solveCustomMesh(customMeshCache.bytes, customMeshCache.filename, activeSpec)
        : await bridge.solveSpec(activeSpec);
      if (seq !== femSolveSeq) return;
      applySolvedBundle(bundle, label || hudName.textContent || 'Custom Acoustic Assembly');
    }, 35);
  };

  // Keyboard toolbar + Audition phrase preview
  let auditionTimers: number[] = [];
  const stopAudition = () => {
    for (const id of auditionTimers) window.clearTimeout(id);
    auditionTimers = [];
    auditionBtn.classList.remove('active');
  };
  auditionBtn.addEventListener('click', async () => {
    stopAudition();
    const ok = await bridge.unlockAudio();
    setAudioUnlockedState(ok);
    const notes =
      activeSynth.excitation >= 3
        ? [64, 67, 71, 74, 76]
        : activeSpec.bodyType === 1 || activeSpec.bodyType === 2
          ? [60, 67, 72, 76, 79]
          : activeSpec.bodyType === 7 || activeSpec.bodyType === 8
            ? [52, 59, 64, 68, 71]
            : [48, 55, 60, 64, 67];
    auditionBtn.classList.add('active');
    notes.forEach((n, idx) => {
      const onTimer = window.setTimeout(() => {
        keyboard.triggerNoteOn(n, 0.78);
        const offTimer = window.setTimeout(() => keyboard.triggerNoteOff(n), 380);
        auditionTimers.push(offTimer);
      }, idx * 210);
      auditionTimers.push(onTimer);
    });
    auditionTimers.push(window.setTimeout(() => auditionBtn.classList.remove('active'), notes.length * 210 + 420));
  });

  document.getElementById('oct-down-btn')!.addEventListener('click', () => keyboard.shiftOctave(-1));
  document.getElementById('oct-up-btn')!.addEventListener('click', () => keyboard.shiftOctave(1));
  let sustainOn = false;
  const sustainBtn = document.getElementById('sustain-btn')!;
  sustainBtn.addEventListener('click', () => {
    sustainOn = !sustainOn;
    sustainBtn.classList.toggle('active', sustainOn);
    bridge.setSustain(sustainOn);
  });
  const panicBtn = document.getElementById('panic-btn')!;
  panicBtn.addEventListener('click', () => {
    stopAudition();
    keyboard.releaseAll();
    bridge.allNotesOff();
  });

  // UI Scale & Window Size in Footer
  const uiScaleSel = document.getElementById('ui-scale-select') as HTMLSelectElement;
  uiScaleSel.addEventListener('change', () => {
    (document.documentElement.style as unknown as { zoom: string }).zoom = uiScaleSel.value;
    window.dispatchEvent(new Event('resize'));
    uiScaleSel.blur();
  });
  const winSizeWrap = document.getElementById('win-size-wrap')!;
  const winSizeSel = document.getElementById('win-size-select') as HTMLSelectElement;
  if (bridge.requestWindowSize) {
    winSizeWrap.hidden = false;
    winSizeSel.addEventListener('change', () => {
      const [w, h] = winSizeSel.value.split('x').map(Number);
      if (w > 0 && h > 0) bridge.requestWindowSize!(w, h);
      winSizeSel.blur();
    });
  }

  // Initialize bridge and build sidebars
  const initData = await bridge.init();
  presets = initData.presets;
  const isFxPlugin = initData.pluginMode === 'fx';
  licenseStatus = initData.license ?? null;
  trialBadgeBtn.hidden = !isTrialLocked();
  if (initData.audioReady) setAudioUnlockedState(true);

  activeSpec = { ...presets[0].spec };
  activeSynth = { ...presets[0].synth };

  const makeSelect = (label: string, items: { value: number; labelEn: string; labelJa: string }[], initial: number, onChange: (v: number) => void) => {
    const field = document.createElement('div');
    field.className = 'ff-field';
    const row = document.createElement('div');
    row.className = 'ff-field-row';
    const l = document.createElement('span');
    l.className = 'ff-field-label';
    l.textContent = label;
    row.appendChild(l);
    const sel = document.createElement('select');
    const optEls: Array<{ opt: HTMLOptionElement; labelEn: string; labelJa: string }> = [];
    for (const it of items) {
      const opt = document.createElement('option');
      opt.value = String(it.value);
      opt.textContent = lang === 'ja' ? it.labelJa : it.labelEn;
      sel.appendChild(opt);
      optEls.push({ opt, labelEn: it.labelEn, labelJa: it.labelJa });
    }
    sel.value = String(initial);
    sel.addEventListener('change', () => onChange(Number(sel.value)));
    field.append(row, sel);
    return {
      field,
      select: sel,
      setLang: (newLang: Lang, newLabel: string) => {
        l.textContent = newLabel;
        for (const o of optEls) o.opt.textContent = newLang === 'ja' ? o.labelJa : o.labelEn;
      }
    };
  };

  const makeToggle = (label: string, checked: boolean, onChange: (b: boolean) => void) => {
    const lbl = document.createElement('label');
    lbl.className = 'ff-toggle';
    const span = document.createElement('span');
    span.className = 'ff-field-label';
    span.textContent = label;
    const cb = document.createElement('input');
    cb.type = 'checkbox';
    cb.checked = checked;
    cb.addEventListener('change', () => onChange(cb.checked));
    lbl.append(span, cb);
    return { el: lbl, cb, setLabel: (s: string) => { span.textContent = s; } };
  };

  const makeAccordionSection = (parent: HTMLElement, title: string, collapsed = false) => {
    const head = document.createElement('button');
    head.type = 'button';
    head.className = `ff-section-head${collapsed ? ' collapsed' : ''}`;
    const labelSpan = document.createElement('span');
    labelSpan.textContent = title;
    const chev = document.createElement('span');
    chev.className = 'ff-section-chev';
    chev.textContent = '▾';
    head.append(labelSpan, chev);

    const body = document.createElement('div');
    body.className = `ff-section-body${collapsed ? ' collapsed' : ''}`;
    head.addEventListener('click', () => {
      const next = !head.classList.contains('collapsed');
      head.classList.toggle('collapsed', next);
      body.classList.toggle('collapsed', next);
    });
    parent.append(head, body);
    return {
      head,
      body,
      setTitle: (s: string) => {
        labelSpan.textContent = s;
      }
    };
  };

  // Left Drawer Sections
  const secStruct = makeAccordionSection(leftDrawer, t('secStructure', lang));

  const bodySel = makeSelect(t('lblGeometry', lang), BODY_TYPES, activeSpec.bodyType, (v) => {
    customMeshCache = null;
    if (v !== 10) delete activeSpec.lathe;
    if (v !== 9) delete activeSpec.outline;
    activeSpec.bodyType = v;
    if (v === 0 && (activeSpec.lengthM < 0.80 || activeSpec.cavityEnabled)) {
      activeSpec.lengthM = 1.24;
      activeSpec.widthM = 0.96;
      activeSpec.thicknessM = 0.0085;
      activeSpec.archHeightM = 0.016;
      activeSpec.waistCurve = 0.56;
      activeSpec.cavityEnabled = false;
      activeSpec.stringsEnabled = true;
      activeSpec.stringCount = 24;
      activeSpec.bridgeU = 0.58;
      activeSpec.bridgeV = 0.46;
      activeSynth.excitation = 0;
      activeSynth.stringMix = 0.88;
      activeSynth.dampingScale = 0.78;
      bridge.applyAllParams(activeSynth);
    } else if (v === 7 && (activeSpec.lengthM > 0.72 || !activeSpec.cavityEnabled || activeSpec.soundholeRadiusM < 0.015)) {
      activeSpec.lengthM = 0.50;
      activeSpec.widthM = 0.40;
      activeSpec.thicknessM = 0.003;
      activeSpec.archHeightM = 0.004;
      activeSpec.waistCurve = 0.68;
      activeSpec.cavityEnabled = true;
      activeSpec.soundholeRadiusM = 0.050;
      activeSpec.stringsEnabled = true;
      activeSpec.stringCount = 6;
      activeSpec.bridgeU = 0.30;
      activeSpec.bridgeV = 0.50;
      activeSynth.excitation = 1;
      activeSynth.stringMix = 0.90;
      activeSynth.dampingScale = 0.65;
      bridge.applyAllParams(activeSynth);
    }
    selectedInstrumentKey = '';
    renderInstrumentOptions();
    syncAllControls();
    const found = BODY_TYPES.find((b) => b.value === v);
    const hiddenFound = HIDDEN_BODY_TYPES[v];
    const shapeLabel = found
      ? lang === 'ja' ? found.labelJa : found.labelEn
      : hiddenFound
        ? lang === 'ja' ? hiddenFound.labelJa : hiddenFound.labelEn
        : undefined;
    triggerFemSolve(shapeLabel);
  });
  let transientBodyOpt: HTMLOptionElement | null = null;
  const syncBodySelectValue = (bodyTypeVal: number) => {
    if (transientBodyOpt) {
      transientBodyOpt.remove();
      transientBodyOpt = null;
    }
    const hidden = HIDDEN_BODY_TYPES[bodyTypeVal];
    if (hidden) {
      transientBodyOpt = document.createElement('option');
      transientBodyOpt.value = String(bodyTypeVal);
      transientBodyOpt.textContent = lang === 'ja' ? hidden.labelJa : hidden.labelEn;
      bodySel.select.appendChild(transientBodyOpt);
    }
    bodySel.select.value = String(bodyTypeVal);
  };
  syncBodySelectValue(activeSpec.bodyType);
  const bcSel = makeSelect(t('lblBoundary', lang), BOUNDARIES, activeSpec.boundary, (v) => {
    activeSpec.boundary = v;
    triggerFemSolve();
  });
  secStruct.body.append(bodySel.field, bcSel.field);

  const lengthCtl = createSliderField(t('lblLength', lang), 0.14, 1.8, 0.01, activeSpec.lengthM, (v) => `${v.toFixed(2)} m`, (v) => {
    activeSpec.lengthM = v;
  }, () => triggerFemSolve());
  const widthCtl = createSliderField(t('lblWidth', lang), 0.05, 1.4, 0.01, activeSpec.widthM, (v) => `${v.toFixed(2)} m`, (v) => {
    activeSpec.widthM = v;
  }, () => triggerFemSolve());
  const thickCtl = createSliderField(t('lblThickness', lang), 0.003, 0.05, 0.0005, activeSpec.thicknessM, (v) => `${(v * 1000).toFixed(1)} mm`, (v) => {
    activeSpec.thicknessM = v;
  }, () => triggerFemSolve());
  const archCtl = createSliderField(t('lblArch', lang), 0.0, 0.72, 0.01, activeSpec.archHeightM, (v) => v.toFixed(2), (v) => {
    activeSpec.archHeightM = v * 0.05;
    activeSpec.undercutDepth = v;
  }, () => triggerFemSolve());
  const waistCtl = createSliderField(t('lblWaist', lang), 0.0, 1.0, 0.02, activeSpec.waistCurve ?? 0.56, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSpec.waistCurve = v;
  }, () => triggerFemSolve());
  const taperCtl = createSliderField(t('lblTaper', lang), 0.4, 1.1, 0.02, activeSpec.edgeTaperRatio ?? 1.0, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSpec.edgeTaperRatio = v;
  }, () => triggerFemSolve());
  const ribCountCtl = createSliderField(t('lblRibs', lang), 0, 10, 1, activeSpec.ribCount, (v) => `${Math.round(v)}`, (v) => {
    activeSpec.ribCount = Math.round(v);
  }, () => triggerFemSolve());
  const ribStiffCtl = createSliderField(t('lblRibStiff', lang), 0.2, 3.0, 0.05, activeSpec.ribStiffnessScale, (v) => `${v.toFixed(2)}x`, (v) => {
    activeSpec.ribStiffnessScale = v;
  }, () => triggerFemSolve());

  secStruct.body.append(lengthCtl.el, widthCtl.el, thickCtl.el, archCtl.el, waistCtl.el, taperCtl.el, ribCountCtl.el, ribStiffCtl.el);

  const secMat = makeAccordionSection(leftDrawer, t('secMaterial', lang));

  const physicsPill = document.createElement('div');
  physicsPill.className = 'ff-physics-pill';
  const updatePhysicsPill = () => {
    const ePa = activeSpec.youngsModulusGPa * 1e9;
    const rho = Math.max(activeSpec.densityKgM3, 1);
    const c = Math.sqrt(ePa / rho);
    const zMRayl = (rho * c) / 1e6;
    physicsPill.innerHTML = `<span class="ff-math">c</span> = ${Math.round(c)} m/s · <span class="ff-math">Z</span> = ${zMRayl.toFixed(1)} MRayl`;
  };

  const matSel = makeSelect(t('lblMaterial', lang), MATERIALS, activeSpec.materialId, (v) => {
    const m = MATERIALS.find((x) => x.value === v);
    activeSpec.materialId = v;
    if (m) {
      activeSpec.youngsModulusGPa = m.E;
      activeSpec.anisotropyRatio = m.aniso;
      activeSpec.densityKgM3 = m.rho;
      activeSpec.poissonRatio = m.nu;
      activeSpec.rayleighAlpha = m.alpha;
      youngsCtl.setValue(m.E);
      densityCtl.setValue(m.rho);
      poissonCtl.setValue(m.nu);
      anisoCtl.setValue(m.aniso);
      lossCtl.setValue(m.alpha);
      updatePhysicsPill();
    }
    triggerFemSolve();
  });
  const youngsCtl = createSliderField(t('lblYoungs', lang), 1.0, 1150.0, 1.0, activeSpec.youngsModulusGPa, (v) => `${v.toFixed(1)} GPa`, (v) => {
    activeSpec.youngsModulusGPa = v;
    updatePhysicsPill();
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].youngs });
  const densityCtl = createSliderField(t('lblDensity', lang), 200.0, 22000.0, 10.0, activeSpec.densityKgM3, (v) => `${Math.round(v)} kg/m³`, (v) => {
    activeSpec.densityKgM3 = v;
    updatePhysicsPill();
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].density });
  const poissonCtl = createSliderField(t('lblPoisson', lang), 0.08, 0.46, 0.01, activeSpec.poissonRatio ?? 0.33, (v) => v.toFixed(2), (v) => {
    activeSpec.poissonRatio = v;
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].poisson });
  const anisoCtl = createSliderField(t('lblAniso', lang), 0.04, 1.0, 0.01, activeSpec.anisotropyRatio, (v) => v.toFixed(2), (v) => {
    activeSpec.anisotropyRatio = v;
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].aniso });
  const lossCtl = createSliderField(t('lblLoss', lang), 0.08, 6.0, 0.04, activeSpec.rayleighAlpha ?? 0.8, (v) => v.toFixed(2), (v) => {
    activeSpec.rayleighAlpha = v;
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].loss });

  updatePhysicsPill();
  secMat.body.append(matSel.field, physicsPill, youngsCtl.el, densityCtl.el, poissonCtl.el, anisoCtl.el, lossCtl.el);

  const secCav = makeAccordionSection(leftDrawer, t('secCavity', lang));

  const cavityToggle = makeToggle(t('lblHelmholtz', lang), activeSpec.cavityEnabled, (b) => {
    activeSpec.cavityEnabled = b;
    triggerFemSolve();
  });

  // 2D XY Bridge Pad + conditional dimming when coupled string bridge is disabled
  const bridgeControlsWrap = document.createElement('div');
  const syncBridgeDimming = () => {
    bridgeControlsWrap.classList.toggle('ff-dimmed', !activeSpec.stringsEnabled);
  };

  const stringNetToggle = makeToggle(t('lblStringBridge', lang), activeSpec.stringsEnabled, (b) => {
    activeSpec.stringsEnabled = b;
    syncBridgeDimming();
    syncExciterAvailability();
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, b);
    triggerFemSolve();
  });
  const bridgeEditToggle = makeToggle(t('lblDragBridge', lang), false, (b) => {
    viewport.setBridgeEditMode(b);
  });

  const applyPhysicalStringProps = () => {
    const matId = activeSpec.stringMaterial ?? 0;
    const gauge = activeSpec.stringGaugeMm ?? 0.65;
    const tension = activeSpec.stringTensionN ?? 75;
    const phys = computeStringPhysics(matId, gauge, tension, activeSpec.lengthM);
    activeSynth.inharmonicity = phys.inharmonicity;
    inhumCtl.setValue(phys.inharmonicity);
    bridge.setParam('inharmonicity', phys.inharmonicity);
    viewport.setStringAppearance(matId, gauge);
  };

  const strMatSel = makeSelect(
    t('lblStringMaterial', lang),
    STRING_MATERIALS.map((m) => ({ value: m.id, labelEn: m.labelEn, labelJa: m.labelJa })),
    activeSpec.stringMaterial ?? 0,
    (v) => {
      activeSpec.stringMaterial = v;
      applyPhysicalStringProps();
    }
  );
  const strCountCtl = createSliderField(t('lblStringCount', lang), 1, 24, 1, activeSpec.stringCount ?? 12, (v) => `${Math.round(v)}`, (v) => {
    activeSpec.stringCount = Math.round(v);
  }, () => triggerFemSolve());
  const strGaugeCtl = createSliderField(t('lblStringGauge', lang), 0.2, 2.5, 0.05, activeSpec.stringGaugeMm ?? 0.65, (v) => `${v.toFixed(2)} mm`, (v) => {
    activeSpec.stringGaugeMm = v;
    applyPhysicalStringProps();
  });
  const strTensionCtl = createSliderField(t('lblStringTension', lang), 15, 220, 1, activeSpec.stringTensionN ?? 75, (v) => `${Math.round(v)} N`, (v) => {
    activeSpec.stringTensionN = v;
    applyPhysicalStringProps();
  });

  const xyField = document.createElement('div');
  xyField.className = 'ff-field';
  const xyRow = document.createElement('div');
  xyRow.className = 'ff-field-row';
  const xyLabel = document.createElement('span');
  xyLabel.className = 'ff-field-label';
  xyLabel.textContent = t('lblBridgePad', lang);
  const xyVal = document.createElement('span');
  xyVal.className = 'ff-field-value';
  xyRow.append(xyLabel, xyVal);

  const xyPad = document.createElement('div');
  xyPad.className = 'ff-xy-pad';
  const xyCrossX = document.createElement('div');
  xyCrossX.className = 'ff-xy-cross-x';
  const xyCrossY = document.createElement('div');
  xyCrossY.className = 'ff-xy-cross-y';
  const xyPuck = document.createElement('div');
  xyPuck.className = 'ff-xy-puck';
  xyPad.append(xyCrossX, xyCrossY, xyPuck);
  xyField.append(xyRow, xyPad);

  const syncBridgePadVisual = (u: number, v: number) => {
    const px = ((u - 0.1) / 0.8) * 100;
    const py = (1 - (v - 0.1) / 0.8) * 100;
    xyCrossY.style.left = `${px.toFixed(1)}%`;
    xyCrossX.style.top = `${py.toFixed(1)}%`;
    xyPuck.style.left = `${px.toFixed(1)}%`;
    xyPuck.style.top = `${py.toFixed(1)}%`;
    xyVal.textContent = `U ${u.toFixed(2)} · V ${v.toFixed(2)}`;
  };
  syncBridgePadVisual(activeSpec.bridgeU, activeSpec.bridgeV);
  syncBridgeDimming();

  const updateBridgeFromPad = (clientX: number, clientY: number) => {
    const rect = xyPad.getBoundingClientRect();
    const nx = Math.max(0, Math.min(1, (clientX - rect.left) / Math.max(1, rect.width)));
    const ny = Math.max(0, Math.min(1, (clientY - rect.top) / Math.max(1, rect.height)));
    const u = Math.round((0.1 + nx * 0.8) * 100) / 100;
    const v = Math.round((0.1 + (1 - ny) * 0.8) * 100) / 100;
    activeSpec.bridgeU = u;
    activeSpec.bridgeV = v;
    syncBridgePadVisual(u, v);
    viewport.setBridgeUv(u, v, activeSpec.stringsEnabled);
  };
  let xyDragId: number | null = null;
  xyPad.addEventListener('pointerdown', (ev) => {
    if (!activeSpec.stringsEnabled) return;
    xyDragId = ev.pointerId;
    xyPad.setPointerCapture(ev.pointerId);
    updateBridgeFromPad(ev.clientX, ev.clientY);
  });
  xyPad.addEventListener('pointermove', (ev) => {
    if (xyDragId !== ev.pointerId) return;
    updateBridgeFromPad(ev.clientX, ev.clientY);
  });
  const endXyDrag = (ev: PointerEvent) => {
    if (xyDragId !== ev.pointerId) return;
    xyDragId = null;
    try { xyPad.releasePointerCapture(ev.pointerId); } catch { /* ignore */ }
    triggerFemSolve();
  };
  xyPad.addEventListener('pointerup', endXyDrag);
  xyPad.addEventListener('pointercancel', endXyDrag);

  viewport.onBridgeMove((u, v) => {
    activeSpec.bridgeU = u;
    activeSpec.bridgeV = v;
    syncBridgePadVisual(u, v);
    triggerFemSolve();
  });

  bridgeControlsWrap.append(bridgeEditToggle.el, xyField, strMatSel.field, strCountCtl.el, strGaugeCtl.el, strTensionCtl.el);
  secCav.body.append(cavityToggle.el, stringNetToggle.el, bridgeControlsWrap);

  // Right Drawer (Exciter, Coupling, Output)
  const secExc = makeAccordionSection(rightDrawer, t('secExciter', lang));

  const fmtMidiNote = (n: number): string => {
    const r = Math.round(n);
    const names = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
    return `${names[((r % 12) + 12) % 12]}${Math.floor(r / 12) - 1} (${r})`;
  };

  let lastCapture: { frames: number; sampleRate: number; rootNote: number; durationSec: number } | null = null;
  let captureInFlight = false;

  const playModeLabel = document.createElement('div');
  playModeLabel.className = 'ff-hint-text';
  playModeLabel.style.marginBottom = '4px';
  playModeLabel.textContent = t('lblPlayMode', lang);

  const playModeRow = document.createElement('div');
  playModeRow.className = 'ff-segmented-wrap';
  playModeRow.style.marginBottom = '8px';
  const playModeKeys: I18nKey[] = ['modeInstrument', 'modeSpatial', 'modeSampler'];
  const playModeButtons: HTMLButtonElement[] = [];

  const spatialHintEl = document.createElement('div');
  spatialHintEl.className = 'ff-hint-text';
  spatialHintEl.style.marginBottom = '8px';
  spatialHintEl.style.padding = '6px 8px';
  spatialHintEl.style.borderRadius = '6px';
  spatialHintEl.style.background = 'rgba(0, 212, 255, 0.08)';
  spatialHintEl.style.border = '1px solid rgba(0, 212, 255, 0.22)';
  spatialHintEl.textContent = t('spatialHint', lang);

  const samplerPanelEl = document.createElement('div');
  samplerPanelEl.style.display = 'none';
  samplerPanelEl.style.flexDirection = 'column';
  samplerPanelEl.style.gap = '8px';
  samplerPanelEl.style.padding = '8px';
  samplerPanelEl.style.marginBottom = '8px';
  samplerPanelEl.style.borderRadius = '6px';
  samplerPanelEl.style.background = 'rgba(255, 255, 255, 0.03)';
  samplerPanelEl.style.border = '1px solid rgba(255, 255, 255, 0.1)';

  const samplerBtnRow = document.createElement('div');
  samplerBtnRow.style.display = 'flex';
  samplerBtnRow.style.gap = '6px';

  const captureBtn = document.createElement('button');
  captureBtn.type = 'button';
  captureBtn.className = 'ff-btn active';
  captureBtn.style.flex = '1';
  captureBtn.textContent = t('btnCaptureSpot', lang);

  const exportSampleBtn = document.createElement('button');
  exportSampleBtn.type = 'button';
  exportSampleBtn.className = 'ff-btn';
  exportSampleBtn.textContent = t('btnExportSampleWav', lang);
  exportSampleBtn.disabled = true;
  samplerBtnRow.append(captureBtn, exportSampleBtn);

  const samplerStatusEl = document.createElement('div');
  samplerStatusEl.className = 'ff-hint-text';
  samplerStatusEl.style.fontFamily = 'var(--font-mono)';

  const updateSamplerStatus = () => {
    exportSampleBtn.disabled = !lastCapture || lastCapture.frames <= 0;
    if (captureInFlight) {
      samplerStatusEl.textContent = t('samplerCapturing', lang);
      return;
    }
    if (!lastCapture || lastCapture.frames <= 0) {
      samplerStatusEl.textContent = t('samplerUncaptured', lang);
      return;
    }
    const khz = (lastCapture.sampleRate / 1000).toFixed(lastCapture.sampleRate % 1000 === 0 ? 0 : 1);
    samplerStatusEl.textContent = `${t('samplerCapturedLabel', lang)} · ${fmtMidiNote(lastCapture.rootNote)} · ${lastCapture.durationSec.toFixed(2)}s · ${khz}kHz`;
  };

  const runCapture = async () => {
    if (!bridge.captureSweetSpot || captureInFlight) return;
    captureInFlight = true;
    captureBtn.disabled = true;
    updateSamplerStatus();
    try {
      const root = Math.round(activeSynth.samplerRoot ?? 60);
      const res = await bridge.captureSweetSpot(root, 0.92);
      if (res.frames > 0) {
        lastCapture = res;
      }
    } finally {
      captureInFlight = false;
      captureBtn.disabled = false;
      updateSamplerStatus();
    }
  };

  captureBtn.addEventListener('click', () => {
    void runCapture();
  });

  exportSampleBtn.addEventListener('click', () => {
    if (!bridge.exportCapturedWav) return;
    void bridge.exportCapturedWav().then((res) => {
      if (!res) return;
      const url = URL.createObjectURL(res.blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = `formantforge-${selectedInstrumentKey || 'instrument'}-sweetspot.wav`;
      a.click();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
    });
  });

  const samplerRootCtl = createSliderField(
    t('lblSamplerRoot', lang), 36, 84, 1, activeSynth.samplerRoot ?? 60,
    (v) => fmtMidiNote(v),
    (v) => {
      activeSynth.samplerRoot = Math.round(v);
      bridge.setParam('samplerRoot', activeSynth.samplerRoot);
    }
  );
  const samplerAttackCtl = createSliderField(
    t('lblSamplerAttack', lang), 0.001, 0.25, 0.001, activeSynth.samplerAttack ?? 0.004,
    (v) => `${Math.round(v * 1000)} ms`,
    (v) => {
      activeSynth.samplerAttack = v;
      bridge.setParam('samplerAttack', v);
    }
  );
  const samplerReleaseCtl = createSliderField(
    t('lblSamplerRelease', lang), 0.03, 4.0, 0.01, activeSynth.samplerRelease ?? 0.45,
    (v) => (v < 1 ? `${Math.round(v * 1000)} ms` : `${v.toFixed(2)} s`),
    (v) => {
      activeSynth.samplerRelease = v;
      bridge.setParam('samplerRelease', v);
    }
  );
  const samplerLoopToggle = makeToggle(t('lblSamplerLoop', lang), Boolean(activeSynth.samplerLoop), (b) => {
    activeSynth.samplerLoop = b;
    bridge.setParam('samplerLoop', b);
  });

  samplerPanelEl.append(
    samplerBtnRow,
    samplerStatusEl,
    samplerRootCtl.el,
    samplerAttackCtl.el,
    samplerReleaseCtl.el,
    samplerLoopToggle.el
  );

  const syncPlayModeUi = () => {
    const mode = Math.round(activeSynth.playMode ?? 0);
    playModeButtons.forEach((b, idx) => b.classList.toggle('active', idx === mode));
    spatialHintEl.hidden = mode !== 1;
    samplerPanelEl.style.display = mode === 2 ? 'flex' : 'none';
    pitchToggle.el.hidden = mode !== 0;
    updateSamplerStatus();
  };

  playModeKeys.forEach((k, idx) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `ff-btn${idx === (activeSynth.playMode ?? 0) ? ' active' : ''}`;
    btn.textContent = t(k, lang);
    btn.addEventListener('click', () => {
      activeSynth.playMode = idx;
      bridge.setParam('playMode', idx);
      syncPlayModeUi();
      if (idx === 2 && !lastCapture) {
        void runCapture();
      }
    });
    playModeButtons.push(btn);
    playModeRow.appendChild(btn);
  });
  secExc.body.append(playModeLabel, playModeRow, spatialHintEl, samplerPanelEl);

  const excRow = document.createElement('div');
  excRow.className = 'ff-segmented-wrap';
  const excKeys: I18nKey[] = ['excHammer', 'excPluck', 'excBow', 'excAirJet', 'excReed'];
  const excButtons: HTMLButtonElement[] = [];
  let bowAngleDeg = 0;

  const syncExciterVisual = () => {
    viewport.setExciterVisual(
      activeSynth.excitation,
      activeSynth.hammerHardness,
      bowAngleDeg,
      activeSynth.strikeU,
      activeSynth.strikeV,
      activeSynth.strikeAngle ?? 12
    );
  };

  const syncExciterAvailability = () => {
    const compat = getAllowedExciters(activeSpec.bodyType, activeSpec.stringsEnabled);
    if (!compat.allowed.has(activeSynth.excitation)) {
      activeSynth.excitation = compat.fallback;
      bridge.setParam('excitation', activeSynth.excitation);
    }
    excButtons.forEach((b, idx) => {
      const ok = compat.allowed.has(idx);
      b.disabled = !ok;
      b.classList.toggle('disabled', !ok);
      b.classList.toggle('active', idx === activeSynth.excitation);
      b.title = ok ? '' : (lang === 'ja' ? (compat.reasonJa[idx] || '') : (compat.reasonEn[idx] || ''));
    });
    bowAngleCtl.el.hidden = activeSynth.excitation !== 2;
    updateExciterLabels();
    syncExciterVisual();
  };

  const updateExciterLabels = () => {
    const isWind = activeSynth.excitation >= 3;
    const hKey: I18nKey =
      activeSynth.excitation === 0 ? 'lblHardnessHammer'
      : activeSynth.excitation === 1 ? 'lblHardnessPluck'
      : activeSynth.excitation === 2 ? 'lblHardnessBow'
      : activeSynth.excitation === 3 ? 'lblHardnessJet'
      : 'lblHardnessReed';
    hardnessCtl.setLabel(t(hKey, lang));
    strMixCtl.setLabel(t(isWind ? 'lblBoreCoupling' : 'lblStrCoupling', lang));
  };

  excKeys.forEach((k, idx) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `ff-btn${idx === activeSynth.excitation ? ' active' : ''}`;
    btn.textContent = t(k, lang);
    btn.addEventListener('click', () => {
      if (btn.disabled) return;
      activeSynth.excitation = idx;
      bridge.setParam('excitation', idx);
      excButtons.forEach((b, bi) => b.classList.toggle('active', bi === idx));
      bowAngleCtl.el.hidden = idx !== 2;
      updateExciterLabels();
      syncExciterVisual();
    });
    excButtons.push(btn);
    excRow.appendChild(btn);
  });
  secExc.body.appendChild(excRow);

  const physicsModeToggle = makeToggle(t('lblPhysicsMode', lang), Boolean(activeSynth.physicsMode), (b) => {
    activeSynth.physicsMode = b;
    bridge.setParam('physicsMode', b);
  });
  physicsModeToggle.el.title = TIP_DICT[lang].physicsMode;
  const pitchToggle = makeToggle(t('lblPitchTrack', lang), activeSynth.pitchTracked, (b) => {
    activeSynth.pitchTracked = b;
    bridge.setParam('pitchTracked', b);
  });
  const hardnessCtl = createSliderField(t('lblHardnessHammer', lang), 0, 1, 0.01, activeSynth.hammerHardness, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.hammerHardness = v;
    bridge.setParam('hammerHardness', v);
    syncExciterVisual();
  });
  const bowAngleCtl = createSliderField(t('lblBowAngle', lang), -60, 60, 1, bowAngleDeg, (v) => `${Math.round(v)}°`, (v) => {
    bowAngleDeg = v;
    syncExciterVisual();
  });
  bowAngleCtl.el.hidden = activeSynth.excitation !== 2;
  const dampingCtl = createSliderField(t('lblDamping', lang), 0.15, 2.8, 0.01, activeSynth.dampingScale, (v) => `${v.toFixed(2)}x`, (v) => {
    activeSynth.dampingScale = v;
    bridge.setParam('dampingScale', v);
  }, undefined, { tooltip: TIP_DICT[lang].damping });
  const brightCtl = createSliderField(t('lblBrightness', lang), 0, 1, 0.01, activeSynth.brightness, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.brightness = v;
    bridge.setParam('brightness', v);
  });
  const strikeAngleCtl = createSliderField(
    t('lblStrikeAngle', lang),
    0,
    85,
    1,
    activeSynth.strikeAngle ?? 12,
    (v) => `${Math.round(v)}°`,
    (v) => {
      activeSynth.strikeAngle = v;
      bridge.setParam('strikeAngle', v);
      syncExciterVisual();
    }
  );
  const surfaceTextureCtl = createSliderField(
    t('lblSurfaceTexture', lang),
    0,
    1,
    0.01,
    activeSynth.surfaceTexture ?? 0.45,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.surfaceTexture = v;
      bridge.setParam('surfaceTexture', v);
    }
  );
  secExc.body.append(
    physicsModeToggle.el,
    pitchToggle.el,
    hardnessCtl.el,
    bowAngleCtl.el,
    strikeAngleCtl.el,
    surfaceTextureCtl.el,
    dampingCtl.el,
    brightCtl.el
  );

  const secStr = makeAccordionSection(rightDrawer, t('secCoupling', lang));

  const strMixCtl = createSliderField(t('lblStrCoupling', lang), 0, 1, 0.01, activeSynth.stringMix, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.stringMix = v;
    bridge.setParam('stringMix', v);
  });
  const inhumCtl = createSliderField(t('lblInharmonicity', lang), 0, 1, 0.01, activeSynth.inharmonicity ?? 0.25, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.inharmonicity = v;
    bridge.setParam('inharmonicity', v);
  }, undefined, { tooltip: TIP_DICT[lang].inharmonicity });
  const detuneCtl = createSliderField(t('lblDetune', lang), 0, 1, 0.01, activeSynth.unisonDetune, (v) => `${(v * 6).toFixed(1)} ct`, (v) => {
    activeSynth.unisonDetune = v;
    bridge.setParam('unisonDetune', v);
  });
  secStr.body.append(strMixCtl.el, inhumCtl.el, detuneCtl.el);

  const secRad = makeAccordionSection(rightDrawer, t('secOutput', lang));

  const nonlinCtl = createSliderField(t('lblShimmer', lang), 0, 1, 0.01, activeSynth.nonlinearity, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.nonlinearity = v;
    bridge.setParam('nonlinearity', v);
  }, undefined, { tooltip: TIP_DICT[lang].shimmer });
  const stereoWidthCtl = createSliderField(t('lblStereoWidth', lang), 0, 1.5, 0.01, activeSynth.stereoWidth, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.stereoWidth = v;
    bridge.setParam('stereoWidth', v);
  });
  const gainCtl = createSliderField(t('lblMaster', lang), 0, 1.4, 0.01, activeSynth.masterGain, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.masterGain = v;
    bridge.setParam('masterGain', v);
  });
  const rollCtl = createSliderField(t('lblRollRate', lang), 0, 18, 0.1, activeSynth.rollRate ?? 0, (v) => (v <= 0 ? t('rollSingle', lang) : `${v.toFixed(1)} Hz`), (v) => {
    activeSynth.rollRate = v;
    bridge.setParam('rollRate', v);
  });
  const micDistCtl = createSliderField(t('lblMicDist', lang), 0.25, 3.0, 0.05, activeSpec.micDistanceRatio ?? 1.0, (v) => `${v.toFixed(2)}x`, (v) => {
    activeSpec.micDistanceRatio = v;
    viewport.setMicConfig(v, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);
  }, () => triggerFemSolve());
  const micAngCtl = createSliderField(t('lblMicAngle', lang), 0, 90, 1, activeSpec.micAngleDeg ?? 35.0, (v) => `${Math.round(v)}°`, (v) => {
    activeSpec.micAngleDeg = v;
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, v, activeSpec.micHeightRatio ?? 0.75);
  }, () => triggerFemSolve());
  const roomSel = makeSelect(t('lblRoomType', lang), ROOM_TYPES, activeSynth.roomType ?? 2, (v) => {
    activeSynth.roomType = v;
    bridge.setParam('roomType', v);
    viewport.setRoomConfig(v, activeSynth.roomSize ?? 1.0, activeSynth.roomMix ?? 0.28);
  });
  const roomMixCtl = createSliderField(t('lblRoomMix', lang), 0, 1, 0.01, activeSynth.roomMix ?? 0.28, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.roomMix = v;
    bridge.setParam('roomMix', v);
    viewport.setRoomConfig(activeSynth.roomType ?? 2, activeSynth.roomSize ?? 1.0, v);
  });
  const roomSizeCtl = createSliderField(t('lblRoomSize', lang), 0.5, 2.0, 0.05, activeSynth.roomSize ?? 1.0, (v) => `${v.toFixed(2)}x`, (v) => {
    activeSynth.roomSize = v;
    bridge.setParam('roomSize', v);
    viewport.setRoomConfig(activeSynth.roomType ?? 2, v, activeSynth.roomMix ?? 0.28);
  });
  secRad.body.append(nonlinCtl.el, stereoWidthCtl.el, roomSel.field, roomMixCtl.el, roomSizeCtl.el, micDistCtl.el, micAngCtl.el, rollCtl.el, gainCtl.el);

  // Corpus-style 3D Physical Resonator FX section
  const secFx = makeAccordionSection(rightDrawer, t('secResonatorFx', lang), !isFxPlugin);
  let fxActive = isFxPlugin;
  let fxSrcMode: 'off' | 'drums' | 'file' = 'off';

  const fxPluginNoteEl = document.createElement('div');
  fxPluginNoteEl.className = 'ff-spatial-hint';
  fxPluginNoteEl.textContent = t('fxPluginNote', lang);
  fxPluginNoteEl.hidden = !isFxPlugin;

  const fxEnableToggle = makeToggle(t('lblFxEnable', lang), fxActive, (b) => {
    fxActive = b;
    void bridge.setFxMode?.(b);
    syncFxControls();
  });
  fxEnableToggle.el.hidden = isFxPlugin;

  const fxMixCtl = createSliderField(
    t('lblFxMix', lang),
    0,
    1,
    0.01,
    activeSynth.fxMix ?? 0.65,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.fxMix = v;
      bridge.setParam('fxMix', v);
    }
  );
  const fxDriveCtl = createSliderField(
    t('lblFxDrive', lang),
    0,
    2,
    0.01,
    activeSynth.fxInputGain ?? 1.0,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.fxInputGain = v;
      bridge.setParam('fxInputGain', v);
    }
  );
  const fxHpfCtl = createSliderField(
    t('lblFxHpf', lang),
    20,
    2000,
    5,
    activeSynth.fxInputHpf ?? 60,
    (v) => `${Math.round(v)} Hz`,
    (v) => {
      activeSynth.fxInputHpf = v;
      bridge.setParam('fxInputHpf', v);
    }
  );

  const fxSourceWrap = document.createElement('div');
  fxSourceWrap.className = 'ff-field';
  fxSourceWrap.hidden = bridge.backendKind !== 'browser-wasm';
  const fxSourceLbl = document.createElement('span');
  fxSourceLbl.className = 'ff-field-label';
  fxSourceLbl.textContent = t('lblFxSource', lang);
  const fxSrcRow = document.createElement('div');
  fxSrcRow.className = 'ff-segmented-wrap';
  const fxFileInput = document.createElement('input');
  fxFileInput.type = 'file';
  fxFileInput.accept = 'audio/*';
  fxFileInput.hidden = true;

  const fxSrcOffBtn = document.createElement('button');
  fxSrcOffBtn.type = 'button';
  fxSrcOffBtn.className = 'ff-btn active';
  fxSrcOffBtn.textContent = t('fxSrcOff', lang);

  const fxSrcDrumsBtn = document.createElement('button');
  fxSrcDrumsBtn.type = 'button';
  fxSrcDrumsBtn.className = 'ff-btn';
  fxSrcDrumsBtn.textContent = t('fxSrcDrums', lang);

  const fxSrcFileBtn = document.createElement('button');
  fxSrcFileBtn.type = 'button';
  fxSrcFileBtn.className = 'ff-btn';
  fxSrcFileBtn.textContent = t('fxSrcFile', lang);

  const syncFxControls = () => {
    fxEnableToggle.cb.checked = fxActive;
    fxSrcOffBtn.classList.toggle('active', fxSrcMode === 'off');
    fxSrcDrumsBtn.classList.toggle('active', fxSrcMode === 'drums');
    fxSrcFileBtn.classList.toggle('active', fxSrcMode === 'file');
    fxMixCtl.el.style.opacity = fxActive ? '1' : '0.55';
    fxDriveCtl.el.style.opacity = fxActive ? '1' : '0.55';
    fxHpfCtl.el.style.opacity = fxActive ? '1' : '0.55';
  };

  fxSrcOffBtn.addEventListener('click', () => {
    fxSrcMode = 'off';
    void bridge.setFxTestSource?.('off');
    syncFxControls();
  });
  fxSrcDrumsBtn.addEventListener('click', async () => {
    if (!fxActive) {
      fxActive = true;
      await bridge.setFxMode?.(true);
    }
    fxSrcMode = 'drums';
    await bridge.setFxTestSource?.('drums');
    setAudioUnlockedState(true);
    syncFxControls();
  });
  fxSrcFileBtn.addEventListener('click', () => {
    fxFileInput.click();
  });
  fxFileInput.addEventListener('change', async () => {
    const file = fxFileInput.files?.[0];
    if (!file) return;
    if (!fxActive) {
      fxActive = true;
      await bridge.setFxMode?.(true);
    }
    const buf = await file.arrayBuffer();
    const ok = await bridge.setFxTestSource?.('file', buf);
    if (ok) {
      fxSrcMode = 'file';
      setAudioUnlockedState(true);
    }
    syncFxControls();
  });

  fxSrcRow.append(fxSrcOffBtn, fxSrcDrumsBtn, fxSrcFileBtn, fxFileInput);
  fxSourceWrap.append(fxSourceLbl, fxSrcRow);
  secFx.body.append(fxPluginNoteEl, fxEnableToggle.el, fxMixCtl.el, fxDriveCtl.el, fxHpfCtl.el, fxSourceWrap);
  syncFxControls();

  const syncPresetDefaults = () => {
    lengthCtl.setDefault(activeSpec.lengthM);
    widthCtl.setDefault(activeSpec.widthM);
    thickCtl.setDefault(activeSpec.thicknessM);
    archCtl.setDefault(
      activeSpec.bodyType === 0 || activeSpec.bodyType === 3 || activeSpec.bodyType === 7 || activeSpec.bodyType === 8
        ? activeSpec.archHeightM / 0.05
        : activeSpec.undercutDepth
    );
    waistCtl.setDefault(activeSpec.waistCurve ?? 0.56);
    taperCtl.setDefault(activeSpec.edgeTaperRatio ?? 1.0);
    ribCountCtl.setDefault(activeSpec.ribCount);
    ribStiffCtl.setDefault(activeSpec.ribStiffnessScale);
    youngsCtl.setDefault(activeSpec.youngsModulusGPa);
    densityCtl.setDefault(activeSpec.densityKgM3);
    poissonCtl.setDefault(activeSpec.poissonRatio ?? 0.33);
    anisoCtl.setDefault(activeSpec.anisotropyRatio);
    lossCtl.setDefault(activeSpec.rayleighAlpha ?? 0.8);
    micDistCtl.setDefault(activeSpec.micDistanceRatio ?? 1.0);
    micAngCtl.setDefault(activeSpec.micAngleDeg ?? 35.0);
    strCountCtl.setDefault(activeSpec.stringCount ?? 12);
    strGaugeCtl.setDefault(activeSpec.stringGaugeMm ?? 0.65);
    strTensionCtl.setDefault(activeSpec.stringTensionN ?? 75);
    hardnessCtl.setDefault(activeSynth.hammerHardness);
    strikeAngleCtl.setDefault(activeSynth.strikeAngle ?? 12);
    surfaceTextureCtl.setDefault(activeSynth.surfaceTexture ?? 0.45);
    dampingCtl.setDefault(activeSynth.dampingScale);
    brightCtl.setDefault(activeSynth.brightness);
    strMixCtl.setDefault(activeSynth.stringMix);
    inhumCtl.setDefault(activeSynth.inharmonicity);
    detuneCtl.setDefault(activeSynth.unisonDetune);
    nonlinCtl.setDefault(activeSynth.nonlinearity);
    stereoWidthCtl.setDefault(activeSynth.stereoWidth);
    roomMixCtl.setDefault(activeSynth.roomMix ?? 0.28);
    roomSizeCtl.setDefault(activeSynth.roomSize ?? 1.0);
    rollCtl.setDefault(activeSynth.rollRate ?? 0);
    gainCtl.setDefault(activeSynth.masterGain);
    fxMixCtl.setDefault(activeSynth.fxMix ?? 0.65);
    fxDriveCtl.setDefault(activeSynth.fxInputGain ?? 1.0);
    fxHpfCtl.setDefault(activeSynth.fxInputHpf ?? 60);
  };

  const syncAllControls = () => {
    syncBodySelectValue(activeSpec.bodyType);
    bcSel.select.value = String(activeSpec.boundary);
    lengthCtl.setValue(activeSpec.lengthM);
    widthCtl.setValue(activeSpec.widthM);
    thickCtl.setValue(activeSpec.thicknessM);
    archCtl.setValue(
      activeSpec.bodyType === 0 || activeSpec.bodyType === 3 || activeSpec.bodyType === 7 || activeSpec.bodyType === 8 || activeSpec.bodyType === 9
        ? activeSpec.archHeightM / 0.05
        : activeSpec.undercutDepth
    );
    kneadBtn.hidden = ![0, 3, 7, 8, 9].includes(activeSpec.bodyType);
    workshopPanel.syncFromSpec(activeSpec);
    waistCtl.setValue(activeSpec.waistCurve ?? 0.56);
    taperCtl.setValue(activeSpec.edgeTaperRatio ?? 1.0);
    ribCountCtl.setValue(activeSpec.ribCount);
    ribStiffCtl.setValue(activeSpec.ribStiffnessScale);
    matSel.select.value = String(activeSpec.materialId);
    youngsCtl.setValue(activeSpec.youngsModulusGPa);
    densityCtl.setValue(activeSpec.densityKgM3);
    poissonCtl.setValue(activeSpec.poissonRatio ?? 0.33);
    anisoCtl.setValue(activeSpec.anisotropyRatio);
    lossCtl.setValue(activeSpec.rayleighAlpha ?? 0.8);
    updatePhysicsPill();
    cavityToggle.cb.checked = activeSpec.cavityEnabled;
    stringNetToggle.cb.checked = activeSpec.stringsEnabled;
    strMatSel.select.value = String(activeSpec.stringMaterial ?? 0);
    strCountCtl.setValue(activeSpec.stringCount ?? 12);
    strGaugeCtl.setValue(activeSpec.stringGaugeMm ?? 0.65);
    strTensionCtl.setValue(activeSpec.stringTensionN ?? 75);
    viewport.setStringAppearance(activeSpec.stringMaterial ?? 0, activeSpec.stringGaugeMm ?? 0.65);
    syncBridgeDimming();
    syncBridgePadVisual(activeSpec.bridgeU, activeSpec.bridgeV);
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
    micDistCtl.setValue(activeSpec.micDistanceRatio ?? 1.0);
    micAngCtl.setValue(activeSpec.micAngleDeg ?? 35.0);
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);

    syncExciterAvailability();
    physicsModeToggle.cb.checked = Boolean(activeSynth.physicsMode);
    pitchToggle.cb.checked = activeSynth.pitchTracked;
    samplerRootCtl.setValue(activeSynth.samplerRoot ?? 60);
    samplerAttackCtl.setValue(activeSynth.samplerAttack ?? 0.004);
    samplerReleaseCtl.setValue(activeSynth.samplerRelease ?? 0.45);
    samplerLoopToggle.cb.checked = Boolean(activeSynth.samplerLoop);
    syncPlayModeUi();
    hardnessCtl.setValue(activeSynth.hammerHardness);
    strikeAngleCtl.setValue(activeSynth.strikeAngle ?? 12);
    surfaceTextureCtl.setValue(activeSynth.surfaceTexture ?? 0.45);
    dampingCtl.setValue(activeSynth.dampingScale);
    brightCtl.setValue(activeSynth.brightness);
    strMixCtl.setValue(activeSynth.stringMix);
    inhumCtl.setValue(activeSynth.inharmonicity);
    detuneCtl.setValue(activeSynth.unisonDetune);
    nonlinCtl.setValue(activeSynth.nonlinearity);
    stereoWidthCtl.setValue(activeSynth.stereoWidth);
    roomSel.select.value = String(activeSynth.roomType ?? 2);
    roomMixCtl.setValue(activeSynth.roomMix ?? 0.28);
    roomSizeCtl.setValue(activeSynth.roomSize ?? 1.0);
    viewport.setRoomConfig(activeSynth.roomType ?? 2, activeSynth.roomSize ?? 1.0, activeSynth.roomMix ?? 0.28);
    rollCtl.setValue(activeSynth.rollRate ?? 0);
    gainCtl.setValue(activeSynth.masterGain);
    fxMixCtl.setValue(activeSynth.fxMix ?? 0.65);
    fxDriveCtl.setValue(activeSynth.fxInputGain ?? 1.0);
    fxHpfCtl.setValue(activeSynth.fxInputHpf ?? 60);
  };

  if (bridge.onSolvedFromHost) {
    bridge.onSolvedFromHost((bundle) => {
      if (bundle.bodyType != null) {
        activeSpec.bodyType = bundle.bodyType;
        syncBodySelectValue(bundle.bodyType);
      }
      if (bundle.materialId != null) {
        activeSpec.materialId = bundle.materialId;
        matSel.select.value = String(bundle.materialId);
      }
      applySolvedBundle(bundle, bundle.presetName || hudName.textContent || 'Instrument');
    });
  }

  // Workshop W2 runtime controller wiring
  const runWorkshopSolve = async (commit: boolean, quietLabel?: string) => {
    if (commit && lastAppliedBundle) {
      lastCommittedFreqs = new Float32Array(lastAppliedBundle.modeFreqs);
    }
    if (slowSolveTimer !== null) window.clearTimeout(slowSolveTimer);
    slowSolveTimer = window.setTimeout(() => {
      viewport.setWorkshopSolving(true);
    }, 150);
    const seq = ++femSolveSeq;
    const bundle = await bridge.solveSpec(activeSpec);
    if (seq !== femSolveSeq) return;
    applySolvedBundle(bundle, quietLabel || hudName.textContent || 'Workshop Outline');
    if (commit) {
      workshopHistory.push(cloneSpec(activeSpec));
      workshopPanel.syncUndoRedo(workshopHistory.canUndo(), workshopHistory.canRedo());
    }
  };

  onWsToolChange = (tool, sigma) => {
    viewport.setWorkshopTool(tool, sigma);
  };

  onWsMirrorChange = (mirror) => {
    activeSpec.outlineMirror = mirror;
    if (mirror && activeSpec.outline && activeSpec.outline.length === 120) {
      const r = activeSpec.outline.slice();
      for (let i = 1; i < 60; i++) {
        const avg = 0.5 * (r[i] + r[120 - i]);
        r[i] = avg;
        r[120 - i] = avg;
      }
      activeSpec.outline = r;
    }
    viewport.setWorkshopOutline(activeSpec.outline ?? null, activeSpec.lengthM, activeSpec.archHeightM, mirror);
    void runWorkshopSolve(true);
  };

  onWsGeomSlider = (patch, commit) => {
    Object.assign(activeSpec, patch);
    viewport.setWorkshopOutline(activeSpec.outline ?? null, activeSpec.lengthM, activeSpec.archHeightM, activeSpec.outlineMirror !== false);
    if (commit) {
      syncAllControls();
      void runWorkshopSolve(true);
    } else {
      void runWorkshopSolve(false);
    }
  };

  const applyHistorySnapshot = (snap: InstrumentSpecJson | null) => {
    if (!snap) return;
    activeSpec = cloneSpec(snap);
    syncAllControls();
    workshopPanel.syncUndoRedo(workshopHistory.canUndo(), workshopHistory.canRedo());
    viewport.setWorkshopOutline(activeSpec.outline ?? null, activeSpec.lengthM, activeSpec.archHeightM, activeSpec.outlineMirror !== false);
    void runWorkshopSolve(false);
  };

  onWsUndo = () => applyHistorySnapshot(workshopHistory.undo());
  onWsRedo = () => applyHistorySnapshot(workshopHistory.redo());

  onWsAutoToggle = (on) => {
    workshopAutoEnabled = on;
    if (on) {
      void bridge.unlockAudio().then(setAudioUnlockedState);
      restartAutoStrikeLoop();
      triggerSingleAutoStrike();
    } else {
      stopAutoStrikeLoop();
    }
  };

  onWsAutoInterval = (sec) => {
    workshopAutoIntervalMs = Math.max(500, Math.min(3000, Math.round(sec * 1000)));
    restartAutoStrikeLoop();
  };

  viewport.onWorkshopOutlineChange((radii, committed) => {
    activeSpec.outline = radii;
    void runWorkshopSolve(committed);
  });

  viewport.onWorkshopBodyStrike((vertexId) => {
    workshopStrikeVertex = vertexId;
  });

  viewport.onWorkshopSigmaWheel((sigma) => {
    workshopPanel.setSigmaValue(sigma);
  });

  onEnterWorkshop = () => {
    stopAudition();
    void bridge.unlockAudio().then(setAudioUnlockedState);
    if ([0, 3, 7, 8].includes(activeSpec.bodyType)) {
      activeSpec = buildConversionSpecFromBundle(lastAppliedBundle, activeSpec);
    } else if (activeSpec.bodyType === 9) {
      if (!activeSpec.outline || activeSpec.outline.length !== 120) {
        activeSpec.outline = makeCircleOutline(0.88);
      }
    } else {
      activeSpec = {
        ...activeSpec,
        bodyType: 9,
        lengthM: 0.56,
        widthM: 0.56,
        thicknessM: 0.005,
        archHeightM: 0.008,
        edgeTaperRatio: 1.0,
        cavityEnabled: false,
        outline: makeCircleOutline(0.88),
        outlineMirror: true,
        holes: [],
        support: { mode: 0, points: [] }
      };
    }

    customMeshCache = null;
    workspaceMode = 'workshop';
    lastCommittedFreqs = lastAppliedBundle ? new Float32Array(lastAppliedBundle.modeFreqs) : null;
    workshopHistory.clear(cloneSpec(activeSpec));
    workshopPanel.syncUndoRedo(workshopHistory.canUndo(), workshopHistory.canRedo());
    syncAllControls();
    syncDrawerVisibilityForWorkspace();
    if (!isCompact()) {
      shellEl.classList.remove('perform-mode', 'hide-left', 'hide-right');
    } else {
      closeSheets();
    }
    syncDrawerButtons();

    viewport.setWorkshopMode(true);
    viewport.setWorkshopOutline(activeSpec.outline ?? null, activeSpec.lengthM, activeSpec.archHeightM, activeSpec.outlineMirror !== false);
    workshopAutoEnabled = true;
    workshopPanel.setAutoPlaying(true);
    restartAutoStrikeLoop();
    void runWorkshopSolve(false, hudName.textContent || 'Workshop Outline');
  };

  onExitWorkshop = (target) => {
    workspaceMode = target;
    stopAutoStrikeLoop();
    spectrum.setGhostFrequencies(null);
    viewport.setWorkshopSolving(false);
    viewport.setWorkshopMode(false);
    syncDrawerVisibilityForWorkspace();
    syncDrawerButtons();
  };

  window.addEventListener('keydown', (ev) => {
    if (workspaceMode !== 'workshop') return;
    const tag = (document.activeElement?.tagName || '').toLowerCase();
    if (tag === 'input' || tag === 'textarea' || tag === 'select') return;
    if ((ev.metaKey || ev.ctrlKey) && ev.key.toLowerCase() === 'z') {
      ev.preventDefault();
      if (ev.shiftKey) onWsRedo();
      else onWsUndo();
    }
  });

  // Category strip + Visual Preset Browser + Unified Instrument Selector
  const catDefs: Array<{ id: InstrumentCategory; key: I18nKey }> = [
    { id: 'all', key: 'catAll' },
    { id: 'everyday', key: 'catEveryday' },
    { id: 'strings', key: 'catStrings' },
    { id: 'percussion', key: 'catPercussion' },
    { id: 'winds', key: 'catWinds' },
    { id: 'exotic', key: 'catExotic' }
  ];
  const catBtns = new Map<InstrumentCategory, HTMLButtonElement>();

  const setActiveCategory = (cat: InstrumentCategory) => {
    activeCategory = cat;
    catBtns.forEach((b, id) => b.classList.toggle('active', id === cat));
    renderInstrumentOptions();
  };

  const presetBrowser = new PresetBrowser(instNavEl, document.body, {
    onSelect: (key) => {
      librarySel.value = key;
      librarySel.dispatchEvent(new Event('change'));
    },
    onCategoryChange: (cat) => setActiveCategory(cat),
    onImportMesh: () => (isTrialLocked() ? openTrialModal() : meshInput.click())
  });
  const pbTriggerEl = document.getElementById('preset-trigger-btn');
  if (pbTriggerEl) instNavEl.insertBefore(pbTriggerEl, nextInstBtn);

  const renderInstrumentOptions = () => {
    librarySel.innerHTML = '';
    const filtered = unifiedCatalog.filter((e) => {
      if (activeCategory === 'all') return true;
      if (activeCategory === 'exotic') return e.isExotic;
      return e.category === activeCategory;
    });

    if (filtered.length === 0) {
      const o = document.createElement('option');
      o.value = '';
      o.textContent = t('selectInstrument', lang);
      librarySel.appendChild(o);
    } else {
      for (const item of filtered) {
        const o = document.createElement('option');
        o.value = item.key;
        o.textContent = item.locked ? `${item.name}${t('trialLockedOption', lang)}` : item.name;
        librarySel.appendChild(o);
      }
      if (filtered.some((i) => i.key === selectedInstrumentKey)) {
        librarySel.value = selectedInstrumentKey;
      }
    }
    librarySel.disabled = false;
    presetBrowser.setCatalog(unifiedCatalog as PresetCatalogItem[], selectedInstrumentKey, activeCategory);
  };

  for (const c of catDefs) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `ff-cat-btn${c.id === activeCategory ? ' active' : ''}`;
    btn.textContent = t(c.key, lang);
    btn.addEventListener('click', () => setActiveCategory(c.id));
    catBtns.set(c.id, btn);
    categoryStrip.appendChild(btn);
  }

  const selectPreset = async (idx: number) => {
    const p = presets[idx];
    if (!p) return;
    selectedInstrumentKey = p.slug;
    customMeshCache = null;
    activeSpec = { ...p.spec };
    activeSynth = { ...p.synth };
    lastCapture = null;
    syncAllControls();
    syncPresetDefaults();
    bridge.applyAllParams(activeSynth);
    solveBanner.classList.add('visible');
    const seq = ++femSolveSeq;
    const bundle = await bridge.solveSpec(activeSpec);
    if (seq !== femSolveSeq) return;
    applySolvedBundle(bundle, p.name);
    if (Math.round(activeSynth.playMode ?? 0) === 2) {
      void runCapture();
    }
    if (Array.from(librarySel.options).some((o) => o.value === p.slug)) {
      librarySel.value = p.slug;
    }
    presetBrowser.setActiveKey(p.slug);
    if (workspaceMode === 'workshop') {
      if ([0, 3, 7, 8, 9].includes(activeSpec.bodyType)) {
        activeSpec = buildConversionSpecFromBundle(bundle, activeSpec);
        workshopHistory.clear(cloneSpec(activeSpec));
        workshopPanel.syncUndoRedo(workshopHistory.canUndo(), workshopHistory.canRedo());
        workshopPanel.syncFromSpec(activeSpec);
        syncAllControls();
        viewport.setWorkshopOutline(activeSpec.outline ?? null, activeSpec.lengthM, activeSpec.archHeightM, activeSpec.outlineMirror !== false);
        const convSeq = ++femSolveSeq;
        const convBundle = await bridge.solveSpec(activeSpec);
        if (convSeq === femSolveSeq) applySolvedBundle(convBundle, p.name);
      } else {
        onExitWorkshop('lab');
        openLeft();
        syncDrawerButtons();
      }
    }
  };

  const applyInstrumentJson = (
    parsed: { name?: string; slug?: string; spec?: Partial<InstrumentSpecJson>; synth?: Partial<SynthParamsJson> },
    fallbackName: string
  ) => {
    customMeshCache = null;
    if (parsed.spec) {
      activeSpec = { ...activeSpec, ...parsed.spec };
      if (!parsed.spec.lathe) delete activeSpec.lathe;
      if (!parsed.spec.outline) delete activeSpec.outline;
    }
    if (parsed.synth) activeSynth = { ...activeSynth, ...parsed.synth };
    syncAllControls();
    syncPresetDefaults();
    bridge.applyAllParams(activeSynth);
    presetBrowser.setActiveKey(selectedInstrumentKey);
    triggerFemSolve(parsed.name || fallbackName);
  };

  // Instrument < / > Stepper
  const stepInstrument = (dir: -1 | 1) => {
    const unlocked = Array.from(librarySel.options)
      .map((o) => o.value)
      .filter((k) => {
        const entry = unifiedCatalog.find((u) => u.key === k);
        return entry && !entry.locked;
      });
    if (unlocked.length === 0) return;
    const curIdx = Math.max(0, unlocked.indexOf(librarySel.value));
    const nextIdx = (curIdx + dir + unlocked.length) % unlocked.length;
    librarySel.value = unlocked[nextIdx];
    librarySel.dispatchEvent(new Event('change'));
  };
  prevInstBtn.addEventListener('click', () => stepInstrument(-1));
  nextInstBtn.addEventListener('click', () => stepInstrument(1));

  // A/B Quick Snapshot Compare
  interface AbSnapshot {
    spec: InstrumentSpecJson;
    synth: SynthParamsJson;
    name: string;
    key: string;
  }
  const abSlots: { A: AbSnapshot | null; B: AbSnapshot | null } = { A: null, B: null };
  let activeAbSlot: 'A' | 'B' = 'A';
  const updateAbButtonUi = () => {
    abBtn.textContent = `${t('abBtn', lang)} [${activeAbSlot}]`;
    abBtn.classList.toggle('active', activeAbSlot === 'B');
  };
  abBtn.addEventListener('click', () => {
    const snap: AbSnapshot = {
      spec: { ...activeSpec },
      synth: { ...activeSynth },
      name: hudName.textContent || 'Custom Instrument',
      key: selectedInstrumentKey
    };
    abSlots[activeAbSlot] = snap;
    const targetSlot: 'A' | 'B' = activeAbSlot === 'A' ? 'B' : 'A';
    if (!abSlots[targetSlot]) {
      abSlots[targetSlot] = {
        spec: { ...activeSpec },
        synth: { ...activeSynth },
        name: snap.name,
        key: snap.key
      };
      activeAbSlot = targetSlot;
      updateAbButtonUi();
      return;
    }
    const restore = abSlots[targetSlot]!;
    activeAbSlot = targetSlot;
    selectedInstrumentKey = restore.key;
    activeSpec = { ...restore.spec };
    activeSynth = { ...restore.synth };
    syncAllControls();
    bridge.applyAllParams(activeSynth);
    triggerFemSolve(restore.name);
    updateAbButtonUi();
  });

  // Physical Micro-Variation (Mutate)
  mutateBtn.addEventListener('click', () => {
    const jitter = (val: number, frac: number, lo: number, hi: number) =>
      Math.max(lo, Math.min(hi, val * (1 + (Math.random() * 2 - 1) * frac)));
    activeSpec.lengthM = jitter(activeSpec.lengthM, 0.05, 0.14, 1.8);
    activeSpec.thicknessM = jitter(activeSpec.thicknessM, 0.06, 0.003, 0.05);
    activeSpec.youngsModulusGPa = jitter(activeSpec.youngsModulusGPa, 0.05, 1.0, 1150.0);
    activeSpec.densityKgM3 = jitter(activeSpec.densityKgM3, 0.05, 200.0, 22000.0);
    activeSpec.anisotropyRatio = jitter(activeSpec.anisotropyRatio, 0.06, 0.04, 1.0);
    activeSynth.brightness = jitter(activeSynth.brightness, 0.07, 0.05, 1.0);
    activeSynth.dampingScale = jitter(activeSynth.dampingScale, 0.07, 0.15, 2.8);
    syncAllControls();
    bridge.applyAllParams(activeSynth);
    triggerFemSolve();
  });

  const refreshLockStates = () => {
    const locked = isTrialLocked();
    trialBadgeBtn.hidden = !locked;
    for (const entry of unifiedCatalog) {
      entry.locked = locked && !TRIAL_ALLOWED_SLUGS.has(entry.slug);
    }
    renderInstrumentOptions();
  };

  const loadLibrary = async () => {
    const lockedNow = isTrialLocked();
    const bySlug = new Map<string, UnifiedInstrumentEntry>();
    presets.forEach((p, idx) => {
      const cls = classifyInstrument(p.slug, p.name);
      bySlug.set(p.slug, {
        key: p.slug,
        slug: p.slug,
        name: p.name,
        category: cls.category,
        isExotic: cls.isExotic,
        locked: lockedNow && !TRIAL_ALLOWED_SLUGS.has(p.slug),
        source: { kind: 'preset', index: idx }
      });
    });

    try {
      const resp = await fetch('./instruments/manifest.json');
      if (resp.ok) {
        const manifest = (await resp.json()) as { instruments: InstrumentManifestEntry[] };
        for (const e of manifest.instruments) {
          if (bySlug.has(e.slug)) continue;
          const cls = classifyInstrument(e.slug, e.name);
          bySlug.set(e.slug, {
            key: e.slug,
            slug: e.slug,
            name: e.name,
            category: cls.category,
            isExotic: cls.isExotic,
            locked: lockedNow && !TRIAL_ALLOWED_SLUGS.has(e.slug),
            source: { kind: 'file', file: e.file }
          });
        }
      }
    } catch {
      /* ignore manifest fetch fallback */
    }

    unifiedCatalog = Array.from(bySlug.values());
    renderInstrumentOptions();
  };

  const openTrialModal = () => {
    activeModalKind = 'trial';
    modalTitle.textContent = t('trialTitle', lang);
    modalBody.innerHTML = '';

    const msgP = document.createElement('p');
    msgP.style.cssText = 'margin:0 0 12px; font-size:12px; color:var(--text-secondary); line-height:1.6;';
    msgP.textContent = t('trialMessage', lang);
    modalBody.appendChild(msgP);

    const checkoutUrl = (licenseStatus?.checkoutUrl && licenseStatus.checkoutUrl.trim()) || DEFAULT_CHECKOUT_URL;

    if (hostPlatform !== 'ios') {
      const buyBtn = document.createElement('button');
      buyBtn.type = 'button';
      buyBtn.className = 'ff-btn ff-btn-primary';
      buyBtn.style.width = '100%';
      buyBtn.textContent = t('licBuyBtn', lang);
      buyBtn.addEventListener('click', () => {
        if (bridge.openExternalUrl) {
          bridge.openExternalUrl(checkoutUrl);
        } else {
          window.open(checkoutUrl, '_blank', 'noopener,noreferrer');
        }
      });
      modalBody.appendChild(buyBtn);

      if (bridge.activateLicense) {
        const form = document.createElement('div');
        form.style.cssText = 'margin-top:12px; padding-top:12px; border-top:1px solid var(--border-hairline); display:flex; flex-direction:column; gap:8px;';

        if (licenseStatus?.licensed && licenseStatus.keyMasked) {
          const info = document.createElement('div');
          info.style.cssText = 'font-size:11.5px; color:var(--wave-cyan);';
          info.textContent = `${t('licActiveLabel', lang)}: ${licenseStatus.keyMasked}${licenseStatus.email ? ` (${licenseStatus.email})` : ''}`;
          form.appendChild(info);

          const deactBtn = document.createElement('button');
          deactBtn.type = 'button';
          deactBtn.className = 'ff-btn';
          deactBtn.textContent = t('licDeactivateBtn', lang);
          deactBtn.addEventListener('click', async () => {
            if (!bridge.deactivateLicense) return;
            deactBtn.disabled = true;
            licenseStatus = await bridge.deactivateLicense();
            refreshLockStates();
            openTrialModal();
          });
          form.appendChild(deactBtn);
        } else {
          const keyInput = document.createElement('input');
          keyInput.type = 'text';
          keyInput.placeholder = t('licKeyPlaceholder', lang);
          keyInput.style.cssText = 'width:100%; box-sizing:border-box; padding:7px 9px; border-radius:6px; border:1px solid var(--border-hairline); background:var(--bg-control); color:var(--text-primary); font-family:var(--font-mono); font-size:11.5px;';

          const errEl = document.createElement('div');
          errEl.style.cssText = 'font-size:11px; color:var(--harmonic-amber); min-height:14px;';
          errEl.textContent = licenseStatus?.error || '';

          const actBtn = document.createElement('button');
          actBtn.type = 'button';
          actBtn.className = 'ff-btn ff-btn-primary';
          actBtn.textContent = t('licActivateBtn', lang);
          actBtn.addEventListener('click', async () => {
            if (!bridge.activateLicense) return;
            actBtn.disabled = true;
            actBtn.textContent = t('licActivatingBtn', lang);
            errEl.textContent = '';
            const res = await bridge.activateLicense(keyInput.value);
            licenseStatus = res;
            refreshLockStates();
            if (res.licensed && !isTrialLocked()) {
              closeModal();
            } else {
              errEl.textContent = res.error || '';
              actBtn.disabled = false;
              actBtn.textContent = t('licActivateBtn', lang);
            }
          });
          form.append(keyInput, actBtn, errEl);
        }
        modalBody.appendChild(form);
      }
    }

    modalActions.innerHTML = '';
    modalActions.hidden = true;
    modalBackdrop.hidden = false;
  };
  trialBadgeBtn.addEventListener('click', openTrialModal);

  librarySel.addEventListener('change', async () => {
    const key = librarySel.value;
    librarySel.blur();
    const item = unifiedCatalog.find((u) => u.key === key);
    if (!item) return;
    if (item.locked) {
      renderInstrumentOptions();
      openTrialModal();
      return;
    }
    selectedInstrumentKey = item.key;
    if (item.source.kind === 'preset') {
      await selectPreset(item.source.index);
    } else {
      try {
        const resp = await fetch(`./instruments/${encodeURIComponent(item.source.file)}`);
        if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
        applyInstrumentJson(await resp.json(), item.name);
      } catch (err) {
        hudStats.textContent = `Library error: ${String(err)}`;
      }
    }
  });

  // Hidden file inputs (triggered from Settings)
  const ffinstInput = document.getElementById('ffinst-file-input') as HTMLInputElement;
  ffinstInput.addEventListener('change', async () => {
    const file = ffinstInput.files?.[0];
    if (!file) return;
    try {
      const parsed = JSON.parse(await file.text());
      applyInstrumentJson(parsed, file.name);
      closeModal();
    } catch (err) {
      hudStats.textContent = `JSON error: ${String(err)}`;
    }
    ffinstInput.value = '';
  });

  const loadCustomMeshFile = async (file: File) => {
    if (isTrialLocked()) {
      openTrialModal();
      return;
    }
    const lower = file.name.toLowerCase();
    if (!lower.endsWith('.obj') && !lower.endsWith('.stl')) return;
    const bytes = new Uint8Array(await file.arrayBuffer());
    customMeshCache = { bytes, filename: file.name };
    selectedInstrumentKey = '';
    presetBrowser.setActiveKey('');
    triggerFemSolve(file.name);
    closeModal();
  };

  const meshInput = document.getElementById('mesh-file-input') as HTMLInputElement;
  meshInput.addEventListener('change', async () => {
    const file = meshInput.files?.[0];
    if (!file) return;
    await loadCustomMeshFile(file);
    meshInput.value = '';
  });

  const vpDropOverlay = document.getElementById('vp-drop-overlay')!;
  const vpDropTitle = document.getElementById('vp-drop-title')!;
  const vpDropHint = document.getElementById('vp-drop-hint')!;
  let dragDepth = 0;
  viewportEl.addEventListener('dragenter', (ev) => {
    if (ev.dataTransfer?.types.includes('Files')) {
      ev.preventDefault();
      dragDepth++;
      vpDropOverlay.hidden = false;
    }
  });
  viewportEl.addEventListener('dragover', (ev) => {
    if (ev.dataTransfer?.types.includes('Files')) {
      ev.preventDefault();
    }
  });
  viewportEl.addEventListener('dragleave', () => {
    dragDepth = Math.max(0, dragDepth - 1);
    if (dragDepth === 0) vpDropOverlay.hidden = true;
  });
  viewportEl.addEventListener('drop', async (ev) => {
    ev.preventDefault();
    dragDepth = 0;
    vpDropOverlay.hidden = true;
    const file = ev.dataTransfer?.files?.[0];
    if (file) await loadCustomMeshFile(file);
  });

  const copyText = async (text: string): Promise<boolean> => {
    try {
      if (navigator.clipboard?.writeText) {
        await navigator.clipboard.writeText(text);
        return true;
      }
    } catch {
      /* fallback */
    }
    try {
      const ta = document.createElement('textarea');
      ta.value = text;
      ta.style.position = 'fixed';
      ta.style.opacity = '0';
      document.body.appendChild(ta);
      ta.select();
      const ok = document.execCommand('copy');
      ta.remove();
      return ok;
    } catch {
      return false;
    }
  };

  // Save Modal (with explicit Back button — safe inside Logic Pro WebView too!)
  const openSaveModal = () => {
    if (isTrialLocked()) {
      openTrialModal();
      return;
    }
    activeModalKind = 'save';
    modalTitle.textContent = t('saveTitle', lang);

    const defaultName = hudName.textContent || 'Custom Instrument';
    const buildJsonText = (name: string) =>
      JSON.stringify(
        {
          schemaVersion: 2,
          id: activeSpec.presetId ?? 0,
          slug: name.toLowerCase().replace(/[^a-z0-9]+/g, '-') || 'custom-instrument',
          name,
          spec: activeSpec,
          synth: activeSynth
        },
        null,
        2
      );

    modalBody.innerHTML = `
      <div class="ff-field">
        <div class="ff-field-row"><span class="ff-field-label">${t('saveNameLabel', lang)}</span></div>
        <input type="text" class="ff-input-text" id="save-name-input" />
      </div>
      <textarea class="ff-json-preview" id="save-json-preview" readonly></textarea>
      <p style="margin:0; font-size:11px; color:var(--text-muted); line-height:1.5;">${t('saveHint', lang)}</p>
    `;
    const nameInput = document.getElementById('save-name-input') as HTMLInputElement;
    const jsonPreview = document.getElementById('save-json-preview') as HTMLTextAreaElement;
    nameInput.value = defaultName;
    jsonPreview.value = buildJsonText(defaultName);
    nameInput.addEventListener('input', () => {
      jsonPreview.value = buildJsonText(nameInput.value || 'Custom Instrument');
    });

    modalActions.innerHTML = '';
    const backAction = document.createElement('button');
    backAction.type = 'button';
    backAction.className = 'ff-btn';
    backAction.textContent = t('btnBack', lang);
    backAction.addEventListener('click', closeModal);

    const copyBtn = document.createElement('button');
    copyBtn.type = 'button';
    copyBtn.className = 'ff-btn active';
    copyBtn.textContent = t('btnCopyJson', lang);
    copyBtn.addEventListener('click', async () => {
      await copyText(jsonPreview.value);
      copyBtn.textContent = t('btnCopied', lang);
      window.setTimeout(() => (copyBtn.textContent = t('btnCopyJson', lang)), 1400);
    });
    modalActions.append(backAction, copyBtn);

    if (bridge.backendKind === 'browser-wasm') {
      const dlBtn = document.createElement('button');
      dlBtn.type = 'button';
      dlBtn.className = 'ff-btn amber';
      dlBtn.textContent = t('btnDownloadJson', lang);
      dlBtn.addEventListener('click', () => {
        const slug = (nameInput.value || 'custom-instrument').toLowerCase().replace(/[^a-z0-9]+/g, '-');
        const blob = new Blob([jsonPreview.value], { type: 'application/json' });
        const url = URL.createObjectURL(blob);
        const a = document.createElement('a');
        a.href = url;
        a.download = `${slug}.ffinst.json`;
        a.click();
        window.setTimeout(() => URL.revokeObjectURL(url), 5000);
      });
      modalActions.appendChild(dlBtn);
    }

    modalActions.hidden = false;
    modalBackdrop.hidden = false;
  };
  saveBtn.addEventListener('click', openSaveModal);

  // Help Modal
  const openHelpModal = () => {
    activeModalKind = 'help';
    modalTitle.textContent = t('helpTitle', lang);
    const items = HELP_ITEMS[lang];
    const grid = document.createElement('div');
    grid.className = 'ff-help-grid';
    for (const it of items) {
      const card = document.createElement('div');
      card.className = 'ff-help-card';
      card.innerHTML = `<div class="ff-help-card-title"></div><div class="ff-help-card-desc"></div>`;
      card.querySelector('.ff-help-card-title')!.textContent = it.title;
      card.querySelector('.ff-help-card-desc')!.textContent = it.desc;
      grid.appendChild(card);
    }
    modalBody.innerHTML = '';
    modalBody.appendChild(grid);
    modalActions.innerHTML = '';
    const backBtn = document.createElement('button');
    backBtn.type = 'button';
    backBtn.className = 'ff-btn active';
    backBtn.textContent = t('btnClose', lang);
    backBtn.addEventListener('click', closeModal);
    modalActions.appendChild(backBtn);
    modalActions.hidden = false;
    modalBackdrop.hidden = false;
  };
  const openVerifyModal = () => {
    activeModalKind = 'verify';
    modalTitle.textContent = t('verifyModalTitle', lang);
    const summary = describeVerificationStatus(activeSpec, customMeshCache !== null, lang);
    abxController.renderInto(modalBody, summary, lang);
    modalActions.innerHTML = '';
    const closeAction = document.createElement('button');
    closeAction.type = 'button';
    closeAction.className = 'ff-btn active';
    closeAction.textContent = t('btnClose', lang);
    closeAction.addEventListener('click', closeModal);
    modalActions.appendChild(closeAction);
    modalActions.hidden = false;
    modalBackdrop.hidden = false;
  };
  hudVerifyBtn.addEventListener('click', openVerifyModal);

  helpBtn.addEventListener('click', openHelpModal);

  // Language switcher + Settings Modal
  const recBtn = document.getElementById('rec-btn') as HTMLButtonElement;
  let recTimer: number | null = null;

  const applyLanguage = (newLang: Lang) => {
    lang = newLang;
    saveLang(newLang);

    labBtn.innerHTML = `${iconSvg('lab', 13)} <span>${t('modeLab', lang)}</span>`;
    performBtn.innerHTML = `${iconSvg('perform', 13)} <span>${t('modePerform', lang)}</span>`;
    workshopBtn.innerHTML = `${iconSvg('workshop', 13)} <span>${t('modeWorkshop', lang)}</span>`;
    kneadBtn.title = t('kneadBtn', lang);
    kneadBtn.setAttribute('aria-label', t('kneadBtn', lang));
    workshopPanel.setLanguage(lang);
    catBtns.forEach((btn, id) => {
      const def = catDefs.find((c) => c.id === id);
      if (def) btn.textContent = t(def.key, lang);
    });
    renderInstrumentOptions();
    updateAbButtonUi();
    mutateBtn.textContent = t('mutateBtn', lang);
    saveBtn.textContent = t('saveBtn', lang);
    audioBtn.textContent = t('enableAudio', lang);
    trialBadgeBtn.textContent = t('trialBadge', lang);
    prevInstBtn.title = t('prevInst', lang);
    nextInstBtn.title = t('nextInst', lang);
    presetBrowser.setLanguage(lang);
    vpVisBtns.material.textContent = t('visModePbr', lang);
    vpVisBtns.material.title = t('visModePbrTip', lang);
    vpVisBtns.heatmap.textContent = t('visModePhase', lang);
    vpVisBtns.heatmap.title = t('visModePhaseTip', lang);
    vpVisBtns.chladni.textContent = t('visModeChladni', lang);
    vpVisBtns.chladni.title = t('visModeChladniTip', lang);
    vpVisBtns.xray.textContent = t('visModeWire', lang);
    vpVisBtns.xray.title = t('visModeWireTip', lang);
    vpRadBtn.textContent = t('radLobeBtn', lang);
    vpRadBtn.title = t('radLobeTip', lang);
    vpMicBtn.textContent = t('micDockBtn', lang);
    vpMicBtn.title = t('micDockTip', lang);
    vpDropTitle.textContent = t('dropMeshTitle', lang);
    vpDropHint.textContent = t('dropMeshHint', lang);
    vpCamBtns.iso.textContent = t('camIsoBtn', lang);
    vpCamBtns.iso.title = t('camIsoTip', lang);
    vpCamBtns.top.textContent = t('camTopBtn', lang);
    vpCamBtns.top.title = t('camTopTip', lang);
    vpCamBtns.side.textContent = t('camSideBtn', lang);
    vpCamBtns.side.title = t('camSideTip', lang);
    showcaseBtn.title = t('showcaseTooltip', lang);
    showcaseExitBtn.textContent = t('exitShowcase', lang);
    helpBtn.title = t('helpTooltip', lang);
    settingsBtn.title = t('settingsTooltip', lang);
    solveBanner.textContent = t('solvingFem', lang);
    edgeLeftBtn.title = t('toggleLeftDrawer', lang);
    edgeRightBtn.title = t('toggleRightDrawer', lang);
    specTabModes.textContent = t('specTabModes', lang);
    specTabWave.textContent = t('specTabWave', lang);
    specTabBoth.textContent = t('specTabBoth', lang);
    syncVerificationHud();

    // Left drawer labels
    secStruct.setTitle(t('secStructure', lang));
    bodySel.setLang(lang, t('lblGeometry', lang));
    syncBodySelectValue(activeSpec.bodyType);
    bcSel.setLang(lang, t('lblBoundary', lang));
    lengthCtl.setLabel(t('lblLength', lang));
    widthCtl.setLabel(t('lblWidth', lang));
    thickCtl.setLabel(t('lblThickness', lang));
    archCtl.setLabel(t('lblArch', lang));
    waistCtl.setLabel(t('lblWaist', lang));
    taperCtl.setLabel(t('lblTaper', lang));
    ribCountCtl.setLabel(t('lblRibs', lang));
    ribStiffCtl.setLabel(t('lblRibStiff', lang));
    secMat.setTitle(t('secMaterial', lang));
    matSel.setLang(lang, t('lblMaterial', lang));
    youngsCtl.setLabel(t('lblYoungs', lang), true);
    youngsCtl.setTooltip(TIP_DICT[lang].youngs);
    densityCtl.setLabel(t('lblDensity', lang), true);
    densityCtl.setTooltip(TIP_DICT[lang].density);
    poissonCtl.setLabel(t('lblPoisson', lang), true);
    poissonCtl.setTooltip(TIP_DICT[lang].poisson);
    anisoCtl.setLabel(t('lblAniso', lang), true);
    anisoCtl.setTooltip(TIP_DICT[lang].aniso);
    lossCtl.setLabel(t('lblLoss', lang), true);
    lossCtl.setTooltip(TIP_DICT[lang].loss);
    secCav.setTitle(t('secCavity', lang));
    cavityToggle.setLabel(t('lblHelmholtz', lang));
    stringNetToggle.setLabel(t('lblStringBridge', lang));
    bridgeEditToggle.setLabel(t('lblDragBridge', lang));
    xyLabel.textContent = t('lblBridgePad', lang);
    strMatSel.setLang(lang, t('lblStringMaterial', lang));
    strCountCtl.setLabel(t('lblStringCount', lang));
    strGaugeCtl.setLabel(t('lblStringGauge', lang));
    strTensionCtl.setLabel(t('lblStringTension', lang));

    // Right drawer labels
    secExc.setTitle(t('secExciter', lang));
    playModeLabel.textContent = t('lblPlayMode', lang);
    playModeButtons.forEach((b, i) => (b.textContent = t(playModeKeys[i], lang)));
    spatialHintEl.textContent = t('spatialHint', lang);
    captureBtn.textContent = t('btnCaptureSpot', lang);
    exportSampleBtn.textContent = t('btnExportSampleWav', lang);
    samplerRootCtl.setLabel(t('lblSamplerRoot', lang));
    samplerAttackCtl.setLabel(t('lblSamplerAttack', lang));
    samplerReleaseCtl.setLabel(t('lblSamplerRelease', lang));
    samplerLoopToggle.setLabel(t('lblSamplerLoop', lang));
    updateSamplerStatus();
    excButtons.forEach((b, i) => (b.textContent = t(excKeys[i], lang)));
    syncExciterAvailability();
    physicsModeToggle.setLabel(t('lblPhysicsMode', lang));
    physicsModeToggle.el.title = TIP_DICT[lang].physicsMode;
    pitchToggle.setLabel(t('lblPitchTrack', lang));
    updateExciterLabels();
    bowAngleCtl.setLabel(t('lblBowAngle', lang));
    strikeAngleCtl.setLabel(t('lblStrikeAngle', lang));
    surfaceTextureCtl.setLabel(t('lblSurfaceTexture', lang));
    dampingCtl.setLabel(t('lblDamping', lang));
    dampingCtl.setTooltip(TIP_DICT[lang].damping);
    brightCtl.setLabel(t('lblBrightness', lang));
    secStr.setTitle(t('secCoupling', lang));
    inhumCtl.setLabel(t('lblInharmonicity', lang));
    inhumCtl.setTooltip(TIP_DICT[lang].inharmonicity);
    detuneCtl.setLabel(t('lblDetune', lang));
    secRad.setTitle(t('secOutput', lang));
    secFx.setTitle(t('secResonatorFx', lang));
    fxPluginNoteEl.textContent = t('fxPluginNote', lang);
    fxEnableToggle.setLabel(t('lblFxEnable', lang));
    fxMixCtl.setLabel(t('lblFxMix', lang));
    fxDriveCtl.setLabel(t('lblFxDrive', lang));
    fxHpfCtl.setLabel(t('lblFxHpf', lang));
    fxSourceLbl.textContent = t('lblFxSource', lang);
    fxSrcOffBtn.textContent = t('fxSrcOff', lang);
    fxSrcDrumsBtn.textContent = t('fxSrcDrums', lang);
    fxSrcFileBtn.textContent = t('fxSrcFile', lang);
    nonlinCtl.setLabel(t('lblShimmer', lang));
    nonlinCtl.setTooltip(TIP_DICT[lang].shimmer);
    stereoWidthCtl.setLabel(t('lblStereoWidth', lang));
    roomSel.setLang(lang, t('lblRoomType', lang));
    roomMixCtl.setLabel(t('lblRoomMix', lang));
    roomSizeCtl.setLabel(t('lblRoomSize', lang));
    micDistCtl.setLabel(t('lblMicDist', lang));
    micAngCtl.setLabel(t('lblMicAngle', lang));
    rollCtl.setLabel(t('lblRollRate', lang));
    rollCtl.setValue(activeSynth.rollRate ?? 0);
    gainCtl.setLabel(t('lblMaster', lang));

    // Bottom dock & footer
    if (!currentHoverHeader) modeHead.textContent = t('modalFreqs', lang);
    allModesBtn.textContent = t('allModes', lang);
    peakLabel.textContent = `${t('peakLabel', lang)}: ${lastPeakDbText}`;
    auditionBtn.textContent = t('audition', lang);
    sustainBtn.textContent = t('sustain', lang);
    panicBtn.textContent = t('panic', lang);
    if (recTimer === null) recBtn.textContent = t('rec', lang);
    document.getElementById('footer-brand')!.textContent = t('footerBrand', lang);
    document.getElementById('footer-scale-lbl')!.textContent = t('uiScaleLabel', lang);
    document.getElementById('footer-win-lbl')!.textContent = t('winSizeLabel', lang);
    modalBackBtn.textContent = t('btnBack', lang);
  };

  const openSettingsModal = () => {
    activeModalKind = 'settings';
    modalTitle.textContent = t('settingsTitle', lang);
    modalBody.innerHTML = '';

    // 1. Language switcher
    const langRow = document.createElement('div');
    langRow.className = 'ff-modal-row';
    langRow.innerHTML = `<span class="ff-field-label">${t('lblLanguage', lang)}</span>`;
    const langSeg = document.createElement('div');
    langSeg.className = 'ff-mode-switch';
    (['en', 'ja'] as Lang[]).forEach((l) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `ff-mode-btn${lang === l ? ' active' : ''}`;
      btn.textContent = l === 'en' ? 'English' : '日本語';
      btn.addEventListener('click', () => {
        applyLanguage(l);
        openSettingsModal();
      });
      langSeg.appendChild(btn);
    });
    langRow.appendChild(langSeg);
    modalBody.appendChild(langRow);

    // 2. Theme color swatches
    const themeWrap = document.createElement('div');
    themeWrap.className = 'ff-field';
    themeWrap.innerHTML = `<div class="ff-field-row"><span class="ff-field-label">${t('lblTheme', lang)}</span></div>`;
    const swatchRow = document.createElement('div');
    swatchRow.className = 'ff-theme-swatches';
    swatchRow.style.flexWrap = 'wrap';
    for (const th of THEMES) {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = `ff-swatch-btn${currentTheme === th.id ? ' active' : ''}`;
      b.innerHTML = `<span class="ff-swatch-dot" style="background:${th.swatch}"></span><span>${lang === 'ja' ? th.labelJa : th.labelEn}</span>`;
      b.addEventListener('click', () => {
        currentTheme = th.id;
        applyTheme(th.id);
        openSettingsModal();
      });
      swatchRow.appendChild(b);
    }
    themeWrap.appendChild(swatchRow);
    modalBody.appendChild(themeWrap);

    // 3. Display toggles
    const teleToggle = makeToggle(t('lblShowTelemetry', lang), showTelemetryHud, (b) => {
      showTelemetryHud = b;
      hudStats.hidden = !b;
      hudVerifyBtn.hidden = !b;
      try { localStorage.setItem('ff-show-telemetry', b ? '1' : '0'); } catch { /* ignore */ }
    });
    const micToggle = makeToggle(t('lblShowMics', lang), showVirtualMics, (b) => {
      syncMicVisibility(b);
    });
    modalBody.append(teleToggle.el, micToggle.el);

    if (hostPlatform !== 'ios' && bridge.backendKind === 'native-host') {
      const licHead = document.createElement('div');
      licHead.className = 'ff-section-head';
      licHead.style.cursor = 'default';
      licHead.textContent = t('licSectionTitle', lang);
      modalBody.appendChild(licHead);

      const licRow = document.createElement('div');
      licRow.className = 'ff-modal-row';
      const statusSpan = document.createElement('span');
      statusSpan.style.cssText = 'font-size:11.5px; color:var(--text-secondary);';
      if (!licenseStatus?.required) {
        statusSpan.textContent = t('licDevUnlockedLabel', lang);
      } else if (licenseStatus.licensed) {
        statusSpan.textContent = `${t('licActiveLabel', lang)} (${licenseStatus.keyMasked || 'OK'})`;
        statusSpan.style.color = 'var(--wave-cyan)';
      } else {
        statusSpan.textContent = t('licUnlicensedLabel', lang);
        statusSpan.style.color = 'var(--harmonic-amber)';
      }
      const manageBtn = document.createElement('button');
      manageBtn.type = 'button';
      manageBtn.className = 'ff-btn ff-btn-sm';
      manageBtn.textContent = licenseStatus?.licensed ? t('licDeactivateBtn', lang) : t('licActivateBtn', lang);
      manageBtn.addEventListener('click', openTrialModal);
      licRow.append(statusSpan, manageBtn);
      modalBody.appendChild(licRow);
    }

    // 4. Import, Export & Utilities
    const toolsHead = document.createElement('div');
    toolsHead.className = 'ff-section-head';
    toolsHead.style.cursor = 'default';
    toolsHead.textContent = t('secTools', lang);
    modalBody.appendChild(toolsHead);

    const toolsRow = document.createElement('div');
    toolsRow.style.display = 'grid';
    toolsRow.style.gridTemplateColumns = '1fr 1fr';
    toolsRow.style.gap = '6px';

    const loadBtn = document.createElement('button');
    loadBtn.type = 'button';
    loadBtn.className = 'ff-btn';
    loadBtn.textContent = t('btnLoadPreset', lang);
    loadBtn.addEventListener('click', () => (isTrialLocked() ? openTrialModal() : ffinstInput.click()));

    const objBtn = document.createElement('button');
    objBtn.type = 'button';
    objBtn.className = 'ff-btn';
    objBtn.textContent = t('btnImportObj', lang);
    objBtn.addEventListener('click', () => (isTrialLocked() ? openTrialModal() : meshInput.click()));

    const bellBtn = document.createElement('button');
    bellBtn.type = 'button';
    bellBtn.className = 'ff-btn';
    bellBtn.textContent = t('btnDemoBell', lang);
    bellBtn.addEventListener('click', async () => {
      if (isTrialLocked()) {
        openTrialModal();
        return;
      }
      const resp = await fetch('./samples/bronze_bell.obj');
      if (!resp.ok) return;
      const bytes = new Uint8Array(await resp.arrayBuffer());
      customMeshCache = { bytes, filename: 'bronze_bell.obj' };
      activeSpec.materialId = 1;
      activeSpec.youngsModulusGPa = 105.0;
      activeSpec.densityKgM3 = 8600;
      activeSpec.anisotropyRatio = 1.0;
      activeSpec.boundary = 4;
      activeSynth.stringMix = 0.0;
      syncAllControls();
      bridge.applyAllParams(activeSynth);
      closeModal();
      triggerFemSolve('Bronze Bell (.OBJ)');
    });

    const shareBtn = document.createElement('button');
    shareBtn.type = 'button';
    shareBtn.className = 'ff-btn';
    shareBtn.textContent = t('btnCopyShare', lang);
    shareBtn.addEventListener('click', async () => {
      const hash = encodeInstrumentHash({
        name: hudName.textContent || 'Shared Instrument',
        spec: activeSpec,
        synth: activeSynth
      });
      let url = hash;
      try {
        window.history.replaceState(null, '', hash);
        url = window.location.href;
      } catch {
        try {
          window.location.hash = hash;
          url = window.location.href;
        } catch {
          /* keep hash */
        }
      }
      await copyText(url);
      shareBtn.textContent = t('btnCopied', lang);
      window.setTimeout(() => (shareBtn.textContent = t('btnCopyShare', lang)), 1400);
    });

    toolsRow.append(loadBtn, objBtn, bellBtn, shareBtn);
    modalBody.appendChild(toolsRow);

    const objNote = document.createElement('p');
    objNote.style.margin = '2px 0 0 0';
    objNote.style.fontSize = '10.5px';
    objNote.style.color = 'var(--text-muted)';
    objNote.style.lineHeight = '1.45';
    objNote.textContent = t('objDesc', lang);
    modalBody.appendChild(objNote);

    modalActions.innerHTML = '';
    const doneBtn = document.createElement('button');
    doneBtn.type = 'button';
    doneBtn.className = 'ff-btn active';
    doneBtn.textContent = t('btnClose', lang);
    doneBtn.addEventListener('click', closeModal);
    modalActions.appendChild(doneBtn);
    modalActions.hidden = false;
    modalBackdrop.hidden = false;
  };
  settingsBtn.addEventListener('click', openSettingsModal);

  // WebMIDI status in Footer
  const midiStatus = document.getElementById('midi-status')!;
  void startWebMidi({
    onNoteOn: (n, vel) => keyboard.triggerNoteOn(n, vel),
    onNoteOff: (n) => keyboard.triggerNoteOff(n),
    onSustain: (down) => {
      sustainOn = down;
      sustainBtn.classList.toggle('active', down);
      bridge.setSustain(down);
    },
    onPitchBend: (v) => {
      midiStatus.title = `Pitch bend ${v.toFixed(2)}`;
    },
    onStatus: (text, connected) => {
      midiStatus.hidden = false;
      midiStatus.textContent = text;
      midiStatus.classList.toggle('connected', connected);
    }
  });

  // Stereo WAV recorder (browser bridge only)
  const recTime = document.getElementById('rec-time')!;
  if (bridge.canRecord && bridge.startRecording && bridge.stopRecording) {
    recBtn.hidden = false;
    let recStart = 0;
    const fmt = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;
    recBtn.addEventListener('click', async () => {
      if (recTimer === null) {
        const ok = await bridge.startRecording!();
        if (!ok) return;
        recStart = performance.now();
        recBtn.textContent = t('recStop', lang);
        recBtn.classList.add('recording');
        recTime.hidden = false;
        recTime.textContent = '0:00';
        recTimer = window.setInterval(() => {
          recTime.textContent = fmt((performance.now() - recStart) / 1000);
        }, 250);
      } else {
        window.clearInterval(recTimer);
        recTimer = null;
        recBtn.textContent = t('rec', lang);
        recBtn.classList.remove('recording');
        recTime.hidden = true;
        const rec = bridge.stopRecording!();
        if (!rec) return;
        const url = URL.createObjectURL(rec.blob);
        const a = document.createElement('a');
        const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
        a.href = url;
        a.download = `formantforge-${stamp}-${rec.sampleRate}Hz-f32.wav`;
        a.click();
        window.setTimeout(() => URL.revokeObjectURL(url), 10000);
      }
    });
  }

  // Apply initial language & load catalog + default instrument
  applyLanguage(lang);
  void loadLibrary();

  const shared = hasInstrumentHash(window.location.hash)
    ? decodeInstrumentHash(window.location.hash, { spec: presets[0].spec, synth: presets[0].synth })
    : null;
  if (shared) {
    customMeshCache = null;
    activeSpec = shared.spec;
    activeSynth = shared.synth;
    syncAllControls();
    syncPresetDefaults();
    bridge.applyAllParams(activeSynth);
    solveBanner.classList.add('visible');
    const seq = ++femSolveSeq;
    const bundle = await bridge.solveSpec(activeSpec);
    if (seq === femSolveSeq) {
      applySolvedBundle(bundle, shared.name);
    }
  } else {
    await selectPreset(0);
  }
}

void bootstrap();
