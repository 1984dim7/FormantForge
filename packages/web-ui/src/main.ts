import '@fontsource/ibm-plex-sans/400.css';
import '@fontsource/ibm-plex-sans/500.css';
import '@fontsource/ibm-plex-sans/600.css';
import '@fontsource/ibm-plex-sans/700.css';

import './styles/tokens.css';
import './styles/app.css';

import { BrowserWasmBridge } from './audio/BrowserWasmBridge';
import { hasNativeHostBridge, NativeHostBridge } from './audio/NativeHostBridge';
import { startWebMidi } from './audio/MidiInput';
import { PianoKeyboard } from './components/PianoKeyboard';
import { SpectrumAndModes } from './components/SpectrumAndModes';
import { isTrialMode, TRIAL_ALLOWED_SLUGS } from './config/edition';
import { getInitialLang, HELP_ITEMS, I18nKey, InstrumentCategory, Lang, saveLang, t } from './config/i18n';
import { applyHostPlatform } from './config/platform';
import { applyTheme, getInitialTheme, ThemeId, THEMES } from './config/themes';
import {
  FactoryPresetItem,
  FormantBridge,
  InstrumentManifestEntry,
  InstrumentSpecJson,
  SolvedMeshBundle,
  SynthParamsJson
} from './protocol/BridgeProtocol';
import { decodeInstrumentHash, encodeInstrumentHash, hasInstrumentHash } from './protocol/UrlPresetCodec';
import { AcousticViewport3D } from './viewport/AcousticViewport3D';

const BODY_TYPES = [
  { value: 0, labelEn: 'Grand Piano Soundboard (Shell + Ribs)', labelJa: 'グランドピアノ響板 (シェル+力木)' },
  { value: 7, labelEn: 'Acoustic Guitar Top (X-Bracing + Hole)', labelJa: 'アコースティックギター (Xブレイシング)' },
  { value: 8, labelEn: 'Arched Violin / Cello Belly (F-Holes)', labelJa: 'アーチド・バイオリン/チェロ表板 (F字孔)' },
  { value: 1, labelEn: 'Revolved Bell / Singing Bowl (Solid 3D)', labelJa: '回転体ベル / シンギングボウル (3D)' },
  { value: 2, labelEn: 'Undercut Arch Marimba / Bar (Solid 3D)', labelJa: 'アーチ削り出し音板 / マリンバ (3D)' },
  { value: 3, labelEn: 'Rectangular Chladni Plate (Shell)', labelJa: '矩形クラドニ共鳴板 (シェル)' },
  { value: 4, labelEn: 'Hollow Acoustic Chamber (Solid 3D)', labelJa: '中空アコースティック箱胴 (3D)' },
  { value: 6, labelEn: 'Tubular Wind Bore (Flute / Clarinet 3D)', labelJa: '管楽器ボア / 円筒管 (フルート等 3D)' }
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
  const isExotic = /(gold|obsidian|diamond|crystal|ice|sapphire|titanium)/.test(s);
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
  onChange?: (v: number) => void
): { el: HTMLElement; setValue: (v: number) => void; setLabel: (newLabel: string) => void } {
  const wrap = document.createElement('div');
  wrap.className = 'ff-field';

  const row = document.createElement('div');
  row.className = 'ff-field-row';
  const lbl = document.createElement('span');
  lbl.className = 'ff-field-label';
  lbl.textContent = label;
  const valSpan = document.createElement('span');
  valSpan.className = 'ff-field-value';
  valSpan.textContent = format(value);
  row.append(lbl, valSpan);

  const input = document.createElement('input');
  input.type = 'range';
  input.min = String(min);
  input.max = String(max);
  input.step = String(step);
  input.value = String(value);

  const updateFill = (v: number) => {
    const span = Math.max(max - min, 1e-9);
    const pct = Math.max(0, Math.min(100, ((v - min) / span) * 100));
    input.style.setProperty('--pct', `${pct.toFixed(2)}%`);
  };
  updateFill(value);

  input.addEventListener('input', () => {
    const v = parseFloat(input.value);
    valSpan.textContent = format(v);
    updateFill(v);
    onInput(v);
  });
  input.addEventListener('dblclick', () => {
    input.value = String(value);
    valSpan.textContent = format(value);
    updateFill(value);
    onInput(value);
    if (onChange) onChange(value);
  });
  if (onChange) {
    input.addEventListener('change', () => onChange(parseFloat(input.value)));
  }

  wrap.append(row, input);
  return {
    el: wrap,
    setValue: (v: number) => {
      input.value = String(v);
      valSpan.textContent = format(v);
      updateFill(v);
    },
    setLabel: (newLabel: string) => {
      lbl.textContent = newLabel;
    }
  };
}

async function bootstrap(): Promise<void> {
  let lang: Lang = getInitialLang();
  let currentTheme: ThemeId = getInitialTheme();
  applyTheme(currentTheme);

  const trialMode = isTrialMode();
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
            <svg width="22" height="22" viewBox="0 0 28 28" fill="none" aria-hidden="true">
              <rect x="2" y="2" width="24" height="24" rx="6" fill="#0b1220" stroke="#1e2b42" stroke-width="1.2"/>
              <path d="M6.5 14C8.5 7.5 11.5 20.5 14 14C16.5 7.5 19.5 20.5 21.5 14" stroke="var(--wave-cyan)" stroke-width="2" stroke-linecap="round"/>
              <circle cx="14" cy="14" r="2.2" fill="var(--harmonic-amber)"/>
              <line x1="7" y1="6.5" x2="21" y2="6.5" stroke="#2c3e5e" stroke-width="1"/>
              <line x1="7" y1="21.5" x2="21" y2="21.5" stroke="#2c3e5e" stroke-width="1"/>
            </svg>
            <span class="ff-wordmark">FORMANT<span class="ff-wordmark-accent">FORGE</span></span>
          </div>

          <div class="ff-mode-switch" role="tablist" aria-label="Workspace mode">
            <button class="ff-mode-btn active" id="mode-lab-btn" type="button">Lab</button>
            <button class="ff-mode-btn" id="mode-perform-btn" type="button">Perform</button>
          </div>
        </div>

        <div class="ff-topbar-center">
          <div class="ff-cat-strip" id="category-strip" role="tablist" aria-label="Instrument category"></div>
          <label class="ff-library">
            <select id="library-select" aria-label="Instrument selector" disabled>
              <option value="">Loading...</option>
            </select>
          </label>
        </div>

        <div class="ff-header-right">
          <button class="ff-btn ff-btn-sm amber" id="trial-badge-btn" type="button" hidden>TRIAL</button>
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
          <div class="ff-hud-mono" id="hud-stats">f0: -- Hz</div>
        </div>

        <div class="ff-hud-actions">
          <div class="ff-solve-banner" id="solve-banner">Solving FEM...</div>
          <button class="ff-btn ff-btn-circle" id="help-btn" type="button" title="Help">?</button>
          <button class="ff-btn ff-btn-circle" id="settings-btn" type="button" title="Settings">⚙</button>
        </div>
      </main>

      <aside class="ff-drawer ff-drawer-right" id="right-drawer"></aside>

      <footer class="ff-bottom-dock">
        <section class="ff-spectrum-panel">
          <div class="ff-spectrum-head">
            <span id="mode-head-label">Modal Eigenfrequencies</span>
            <button class="ff-btn ff-btn-sm" id="all-modes-btn" type="button" style="display:none; padding:1px 7px; font-size:9.5px;">All Modes</button>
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
  const hudName = document.getElementById('hud-preset-name')!;
  const hudStats = document.getElementById('hud-stats')!;
  const peakLabel = document.getElementById('peak-db-label')!;
  const audioBtn = document.getElementById('audio-unlock-btn')!;
  const saveBtn = document.getElementById('save-ffinst-btn')!;
  const trialBadgeBtn = document.getElementById('trial-badge-btn')!;
  const helpBtn = document.getElementById('help-btn')!;
  const settingsBtn = document.getElementById('settings-btn')!;
  const categoryStrip = document.getElementById('category-strip')!;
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

  viewport.setShowMics(showVirtualMics);
  hudStats.hidden = !showTelemetryHud;

  if (trialMode) {
    trialBadgeBtn.hidden = false;
  }
  if (bridge.backendKind === 'browser-wasm') {
    audioBtn.hidden = false;
  }

  let activeModalKind: 'settings' | 'help' | 'save' | 'trial' | null = null;
  const closeModal = () => {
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
    if (ev.key === 'Escape' && activeModalKind !== null) closeModal();
  });

  // Edge slide handles & Lab/Perform state
  const labBtn = document.getElementById('mode-lab-btn')!;
  const performBtn = document.getElementById('mode-perform-btn')!;
  const edgeLeftBtn = document.getElementById('edge-tab-left')!;
  const edgeRightBtn = document.getElementById('edge-tab-right')!;

  const syncDrawerButtons = () => {
    const leftHidden = shellEl.classList.contains('hide-left') || shellEl.classList.contains('perform-mode');
    const rightHidden = shellEl.classList.contains('hide-right');
    edgeLeftBtn.textContent = leftHidden ? '›' : '‹';
    edgeRightBtn.textContent = rightHidden ? '‹' : '›';
    labBtn.classList.toggle('active', !leftHidden);
    performBtn.classList.toggle('active', leftHidden);
  };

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
    openLeft();
    syncDrawerButtons();
  });
  performBtn.addEventListener('click', () => {
    shellEl.classList.add('perform-mode');
    if (isCompact()) shellEl.classList.add('hide-right');
    syncDrawerButtons();
  });

  // Tapping the dimmed stage behind an open sheet closes it instead of striking the instrument.
  viewportEl.addEventListener(
    'pointerdown',
    (ev) => {
      if (!isCompact() || (!leftOpen() && !rightOpen())) return;
      const target = ev.target as HTMLElement;
      if (target.closest('.ff-edge-tab, .ff-hud-actions')) return;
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

  const keyboard = new PianoKeyboard(document.getElementById('kb-keys')!, {
    onNoteOn: (note, vel) => bridge.noteOn(note, vel),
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

  const applySolvedBundle = (bundle: SolvedMeshBundle, label: string) => {
    solveBanner.classList.remove('visible');
    if (bundle.error) {
      hudStats.textContent = bundle.error;
      return;
    }
    viewport.setMeshBundle(bundle);
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);
    spectrum.setModeFrequencies(bundle.modeFreqs);
    const f0 = bundle.modeFreqs.length > 0 ? bundle.modeFreqs[0].toFixed(1) : '--';
    const helm = bundle.helmholtzFreqHz > 1 ? ` · Air ${bundle.helmholtzFreqHz.toFixed(0)} Hz` : '';
    hudName.textContent = label;
    hudStats.textContent = `f0: ${f0} Hz · FEM ${bundle.femModeCount} + Tail ${bundle.tailModeCount}${helm}`;
  };

  const triggerFemSolve = (label?: string) => {
    solveBanner.classList.add('visible');
    if (solveDebounceTimer !== null) window.clearTimeout(solveDebounceTimer);
    solveDebounceTimer = window.setTimeout(async () => {
      const bundle = customMeshCache
        ? await bridge.solveCustomMesh(customMeshCache.bytes, customMeshCache.filename, activeSpec)
        : await bridge.solveSpec(activeSpec);
      applySolvedBundle(bundle, label || hudName.textContent || 'Custom Acoustic Assembly');
    }, 35);
  };

  // Keyboard toolbar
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

  // Left Drawer Sections
  const secStructHead = document.createElement('div');
  secStructHead.className = 'ff-section-head';
  leftDrawer.appendChild(secStructHead);

  const bodySel = makeSelect(t('lblGeometry', lang), BODY_TYPES, activeSpec.bodyType, (v) => {
    customMeshCache = null;
    activeSpec.bodyType = v;
    const found = BODY_TYPES.find((b) => b.value === v);
    triggerFemSolve(found ? (lang === 'ja' ? found.labelJa : found.labelEn) : undefined);
  });
  const bcSel = makeSelect(t('lblBoundary', lang), BOUNDARIES, activeSpec.boundary, (v) => {
    activeSpec.boundary = v;
    triggerFemSolve();
  });
  leftDrawer.append(bodySel.field, bcSel.field);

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

  leftDrawer.append(lengthCtl.el, widthCtl.el, thickCtl.el, archCtl.el, waistCtl.el, taperCtl.el, ribCountCtl.el, ribStiffCtl.el);

  const matHead = document.createElement('div');
  matHead.className = 'ff-section-head';
  leftDrawer.appendChild(matHead);

  const physicsPill = document.createElement('div');
  physicsPill.className = 'ff-physics-pill';
  const updatePhysicsPill = () => {
    const ePa = activeSpec.youngsModulusGPa * 1e9;
    const rho = Math.max(activeSpec.densityKgM3, 1);
    const c = Math.sqrt(ePa / rho);
    const zMRayl = (rho * c) / 1e6;
    physicsPill.textContent = `c = ${Math.round(c)} m/s · Z = ${zMRayl.toFixed(1)} MRayl`;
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
  }, () => triggerFemSolve());
  const densityCtl = createSliderField(t('lblDensity', lang), 200.0, 22000.0, 10.0, activeSpec.densityKgM3, (v) => `${Math.round(v)} kg/m³`, (v) => {
    activeSpec.densityKgM3 = v;
    updatePhysicsPill();
  }, () => triggerFemSolve());
  const poissonCtl = createSliderField(t('lblPoisson', lang), 0.08, 0.46, 0.01, activeSpec.poissonRatio ?? 0.33, (v) => v.toFixed(2), (v) => {
    activeSpec.poissonRatio = v;
  }, () => triggerFemSolve());
  const anisoCtl = createSliderField(t('lblAniso', lang), 0.04, 1.0, 0.01, activeSpec.anisotropyRatio, (v) => v.toFixed(2), (v) => {
    activeSpec.anisotropyRatio = v;
  }, () => triggerFemSolve());
  const lossCtl = createSliderField(t('lblLoss', lang), 0.08, 6.0, 0.04, activeSpec.rayleighAlpha ?? 0.8, (v) => v.toFixed(2), (v) => {
    activeSpec.rayleighAlpha = v;
  }, () => triggerFemSolve());

  updatePhysicsPill();
  leftDrawer.append(matSel.field, physicsPill, youngsCtl.el, densityCtl.el, poissonCtl.el, anisoCtl.el, lossCtl.el);

  const cavHead = document.createElement('div');
  cavHead.className = 'ff-section-head';
  leftDrawer.appendChild(cavHead);

  const cavityToggle = makeToggle(t('lblHelmholtz', lang), activeSpec.cavityEnabled, (b) => {
    activeSpec.cavityEnabled = b;
    triggerFemSolve();
  });
  const stringNetToggle = makeToggle(t('lblStringBridge', lang), activeSpec.stringsEnabled, (b) => {
    activeSpec.stringsEnabled = b;
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, b);
    triggerFemSolve();
  });
  const bridgeEditToggle = makeToggle(t('lblDragBridge', lang), false, (b) => {
    viewport.setBridgeEditMode(b);
  });
  const bridgeUCtl = createSliderField(t('lblBridgeU', lang), 0.1, 0.9, 0.01, activeSpec.bridgeU, (v) => v.toFixed(2), (v) => {
    activeSpec.bridgeU = v;
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
  }, () => triggerFemSolve());
  const bridgeVCtl = createSliderField(t('lblBridgeV', lang), 0.1, 0.9, 0.01, activeSpec.bridgeV, (v) => v.toFixed(2), (v) => {
    activeSpec.bridgeV = v;
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
  }, () => triggerFemSolve());
  viewport.onBridgeMove((u, v) => {
    activeSpec.bridgeU = u;
    activeSpec.bridgeV = v;
    bridgeUCtl.setValue(u);
    bridgeVCtl.setValue(v);
    triggerFemSolve();
  });

  leftDrawer.append(cavityToggle.el, stringNetToggle.el, bridgeEditToggle.el, bridgeUCtl.el, bridgeVCtl.el);

  // Right Drawer (Exciter, Coupling, Output)
  const excHead = document.createElement('div');
  excHead.className = 'ff-section-head';
  rightDrawer.appendChild(excHead);

  const excRow = document.createElement('div');
  excRow.className = 'ff-segmented-wrap';
  const excKeys: I18nKey[] = ['excHammer', 'excPluck', 'excBow', 'excAirJet', 'excReed'];
  const excButtons: HTMLButtonElement[] = [];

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
      activeSynth.excitation = idx;
      bridge.setParam('excitation', idx);
      excButtons.forEach((b, bi) => b.classList.toggle('active', bi === idx));
      updateExciterLabels();
    });
    excButtons.push(btn);
    excRow.appendChild(btn);
  });
  rightDrawer.appendChild(excRow);

  const pitchToggle = makeToggle(t('lblPitchTrack', lang), activeSynth.pitchTracked, (b) => {
    activeSynth.pitchTracked = b;
    bridge.setParam('pitchTracked', b);
  });
  const hardnessCtl = createSliderField(t('lblHardnessHammer', lang), 0, 1, 0.01, activeSynth.hammerHardness, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.hammerHardness = v;
    bridge.setParam('hammerHardness', v);
  });
  const dampingCtl = createSliderField(t('lblDamping', lang), 0.15, 2.8, 0.01, activeSynth.dampingScale, (v) => `${v.toFixed(2)}x`, (v) => {
    activeSynth.dampingScale = v;
    bridge.setParam('dampingScale', v);
  });
  const brightCtl = createSliderField(t('lblBrightness', lang), 0, 1, 0.01, activeSynth.brightness, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.brightness = v;
    bridge.setParam('brightness', v);
  });
  rightDrawer.append(pitchToggle.el, hardnessCtl.el, dampingCtl.el, brightCtl.el);

  const strHead = document.createElement('div');
  strHead.className = 'ff-section-head';
  rightDrawer.appendChild(strHead);

  const strMixCtl = createSliderField(t('lblStrCoupling', lang), 0, 1, 0.01, activeSynth.stringMix, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.stringMix = v;
    bridge.setParam('stringMix', v);
  });
  const inhumCtl = createSliderField(t('lblInharmonicity', lang), 0, 1, 0.01, activeSynth.inharmonicity ?? 0.25, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.inharmonicity = v;
    bridge.setParam('inharmonicity', v);
  });
  const detuneCtl = createSliderField(t('lblDetune', lang), 0, 1, 0.01, activeSynth.unisonDetune, (v) => `${(v * 6).toFixed(1)} ct`, (v) => {
    activeSynth.unisonDetune = v;
    bridge.setParam('unisonDetune', v);
  });
  rightDrawer.append(strMixCtl.el, inhumCtl.el, detuneCtl.el);

  const radHead = document.createElement('div');
  radHead.className = 'ff-section-head';
  rightDrawer.appendChild(radHead);

  const nonlinCtl = createSliderField(t('lblShimmer', lang), 0, 1, 0.01, activeSynth.nonlinearity, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.nonlinearity = v;
    bridge.setParam('nonlinearity', v);
  });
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
  rightDrawer.append(nonlinCtl.el, stereoWidthCtl.el, micDistCtl.el, micAngCtl.el, rollCtl.el, gainCtl.el);

  const syncAllControls = () => {
    bodySel.select.value = String(activeSpec.bodyType);
    bcSel.select.value = String(activeSpec.boundary);
    lengthCtl.setValue(activeSpec.lengthM);
    widthCtl.setValue(activeSpec.widthM);
    thickCtl.setValue(activeSpec.thicknessM);
    archCtl.setValue(
      activeSpec.bodyType === 0 || activeSpec.bodyType === 3 || activeSpec.bodyType === 7 || activeSpec.bodyType === 8
        ? activeSpec.archHeightM / 0.05
        : activeSpec.undercutDepth
    );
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
    bridgeUCtl.setValue(activeSpec.bridgeU);
    bridgeVCtl.setValue(activeSpec.bridgeV);
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
    micDistCtl.setValue(activeSpec.micDistanceRatio ?? 1.0);
    micAngCtl.setValue(activeSpec.micAngleDeg ?? 35.0);
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);

    excButtons.forEach((b, bi) => b.classList.toggle('active', bi === activeSynth.excitation));
    updateExciterLabels();
    pitchToggle.cb.checked = activeSynth.pitchTracked;
    hardnessCtl.setValue(activeSynth.hammerHardness);
    dampingCtl.setValue(activeSynth.dampingScale);
    brightCtl.setValue(activeSynth.brightness);
    strMixCtl.setValue(activeSynth.stringMix);
    inhumCtl.setValue(activeSynth.inharmonicity);
    detuneCtl.setValue(activeSynth.unisonDetune);
    nonlinCtl.setValue(activeSynth.nonlinearity);
    stereoWidthCtl.setValue(activeSynth.stereoWidth);
    rollCtl.setValue(activeSynth.rollRate ?? 0);
    gainCtl.setValue(activeSynth.masterGain);
  };

  if (bridge.onSolvedFromHost) {
    bridge.onSolvedFromHost((bundle) => {
      if (bundle.bodyType != null) {
        activeSpec.bodyType = bundle.bodyType;
        bodySel.select.value = String(bundle.bodyType);
      }
      if (bundle.materialId != null) {
        activeSpec.materialId = bundle.materialId;
        matSel.select.value = String(bundle.materialId);
      }
      applySolvedBundle(bundle, bundle.presetName || hudName.textContent || 'Instrument');
    });
  }

  // Category strip + Unified Instrument Selector
  const catDefs: Array<{ id: InstrumentCategory; key: I18nKey }> = [
    { id: 'all', key: 'catAll' },
    { id: 'strings', key: 'catStrings' },
    { id: 'percussion', key: 'catPercussion' },
    { id: 'winds', key: 'catWinds' },
    { id: 'exotic', key: 'catExotic' }
  ];
  const catBtns = new Map<InstrumentCategory, HTMLButtonElement>();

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
        o.textContent = item.locked ? `🔒 ${item.name}${t('trialLockedOption', lang)}` : item.name;
        librarySel.appendChild(o);
      }
      if (filtered.some((i) => i.key === selectedInstrumentKey)) {
        librarySel.value = selectedInstrumentKey;
      }
    }
    librarySel.disabled = false;
  };

  for (const c of catDefs) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `ff-cat-btn${c.id === activeCategory ? ' active' : ''}`;
    btn.textContent = t(c.key, lang);
    btn.addEventListener('click', () => {
      activeCategory = c.id;
      catBtns.forEach((b, id) => b.classList.toggle('active', id === c.id));
      renderInstrumentOptions();
    });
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
    syncAllControls();
    bridge.applyAllParams(activeSynth);
    solveBanner.classList.add('visible');
    const bundle = await bridge.solveSpec(activeSpec);
    applySolvedBundle(bundle, p.name);
    if (Array.from(librarySel.options).some((o) => o.value === p.slug)) {
      librarySel.value = p.slug;
    }
  };

  const applyInstrumentJson = (
    parsed: { name?: string; slug?: string; spec?: Partial<InstrumentSpecJson>; synth?: Partial<SynthParamsJson> },
    fallbackName: string
  ) => {
    customMeshCache = null;
    if (parsed.spec) activeSpec = { ...activeSpec, ...parsed.spec };
    if (parsed.synth) activeSynth = { ...activeSynth, ...parsed.synth };
    syncAllControls();
    bridge.applyAllParams(activeSynth);
    triggerFemSolve(parsed.name || fallbackName);
  };

  const loadLibrary = async () => {
    const bySlug = new Map<string, UnifiedInstrumentEntry>();
    presets.forEach((p, idx) => {
      const cls = classifyInstrument(p.slug, p.name);
      bySlug.set(p.slug, {
        key: p.slug,
        slug: p.slug,
        name: p.name,
        category: cls.category,
        isExotic: cls.isExotic,
        locked: trialMode && !TRIAL_ALLOWED_SLUGS.has(p.slug),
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
            locked: trialMode && !TRIAL_ALLOWED_SLUGS.has(e.slug),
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
    modalBody.innerHTML = `<p style="margin:0; font-size:12px; color:var(--text-secondary); line-height:1.6;">${t('trialMessage', lang)}</p>`;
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

  const meshInput = document.getElementById('mesh-file-input') as HTMLInputElement;
  meshInput.addEventListener('change', async () => {
    const file = meshInput.files?.[0];
    if (!file) return;
    const bytes = new Uint8Array(await file.arrayBuffer());
    customMeshCache = { bytes, filename: file.name };
    triggerFemSolve(file.name);
    closeModal();
    meshInput.value = '';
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
    if (trialMode) {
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
  helpBtn.addEventListener('click', openHelpModal);

  // Language switcher + Settings Modal
  const recBtn = document.getElementById('rec-btn') as HTMLButtonElement;
  let recTimer: number | null = null;

  const applyLanguage = (newLang: Lang) => {
    lang = newLang;
    saveLang(newLang);

    labBtn.textContent = t('modeLab', lang);
    performBtn.textContent = t('modePerform', lang);
    catBtns.forEach((btn, id) => {
      const def = catDefs.find((c) => c.id === id);
      if (def) btn.textContent = t(def.key, lang);
    });
    renderInstrumentOptions();
    saveBtn.textContent = t('saveBtn', lang);
    audioBtn.textContent = t('enableAudio', lang);
    trialBadgeBtn.textContent = t('trialBadge', lang);
    helpBtn.title = t('helpTooltip', lang);
    settingsBtn.title = t('settingsTooltip', lang);
    solveBanner.textContent = t('solvingFem', lang);
    edgeLeftBtn.title = t('toggleLeftDrawer', lang);
    edgeRightBtn.title = t('toggleRightDrawer', lang);

    // Left drawer labels
    secStructHead.textContent = t('secStructure', lang);
    bodySel.setLang(lang, t('lblGeometry', lang));
    bcSel.setLang(lang, t('lblBoundary', lang));
    lengthCtl.setLabel(t('lblLength', lang));
    widthCtl.setLabel(t('lblWidth', lang));
    thickCtl.setLabel(t('lblThickness', lang));
    archCtl.setLabel(t('lblArch', lang));
    waistCtl.setLabel(t('lblWaist', lang));
    taperCtl.setLabel(t('lblTaper', lang));
    ribCountCtl.setLabel(t('lblRibs', lang));
    ribStiffCtl.setLabel(t('lblRibStiff', lang));
    matHead.textContent = t('secMaterial', lang);
    matSel.setLang(lang, t('lblMaterial', lang));
    youngsCtl.setLabel(t('lblYoungs', lang));
    densityCtl.setLabel(t('lblDensity', lang));
    poissonCtl.setLabel(t('lblPoisson', lang));
    anisoCtl.setLabel(t('lblAniso', lang));
    lossCtl.setLabel(t('lblLoss', lang));
    cavHead.textContent = t('secCavity', lang);
    cavityToggle.setLabel(t('lblHelmholtz', lang));
    stringNetToggle.setLabel(t('lblStringBridge', lang));
    bridgeEditToggle.setLabel(t('lblDragBridge', lang));
    bridgeUCtl.setLabel(t('lblBridgeU', lang));
    bridgeVCtl.setLabel(t('lblBridgeV', lang));

    // Right drawer labels
    excHead.textContent = t('secExciter', lang);
    excButtons.forEach((b, i) => (b.textContent = t(excKeys[i], lang)));
    pitchToggle.setLabel(t('lblPitchTrack', lang));
    updateExciterLabels();
    dampingCtl.setLabel(t('lblDamping', lang));
    brightCtl.setLabel(t('lblBrightness', lang));
    strHead.textContent = t('secCoupling', lang);
    inhumCtl.setLabel(t('lblInharmonicity', lang));
    detuneCtl.setLabel(t('lblDetune', lang));
    radHead.textContent = t('secOutput', lang);
    nonlinCtl.setLabel(t('lblShimmer', lang));
    stereoWidthCtl.setLabel(t('lblStereoWidth', lang));
    micDistCtl.setLabel(t('lblMicDist', lang));
    micAngCtl.setLabel(t('lblMicAngle', lang));
    rollCtl.setLabel(t('lblRollRate', lang));
    rollCtl.setValue(activeSynth.rollRate ?? 0);
    gainCtl.setLabel(t('lblMaster', lang));

    // Bottom dock & footer
    if (!currentHoverHeader) modeHead.textContent = t('modalFreqs', lang);
    allModesBtn.textContent = t('allModes', lang);
    peakLabel.textContent = `${t('peakLabel', lang)}: ${lastPeakDbText}`;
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
      try { localStorage.setItem('ff-show-telemetry', b ? '1' : '0'); } catch { /* ignore */ }
    });
    const micToggle = makeToggle(t('lblShowMics', lang), showVirtualMics, (b) => {
      showVirtualMics = b;
      viewport.setShowMics(b);
      try { localStorage.setItem('ff-show-mics', b ? '1' : '0'); } catch { /* ignore */ }
    });
    modalBody.append(teleToggle.el, micToggle.el);

    // 4. Import, Export & Utilities
    const toolsHead = document.createElement('div');
    toolsHead.className = 'ff-section-head';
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
    loadBtn.addEventListener('click', () => (trialMode ? openTrialModal() : ffinstInput.click()));

    const objBtn = document.createElement('button');
    objBtn.type = 'button';
    objBtn.className = 'ff-btn';
    objBtn.textContent = t('btnImportObj', lang);
    objBtn.addEventListener('click', () => (trialMode ? openTrialModal() : meshInput.click()));

    const bellBtn = document.createElement('button');
    bellBtn.type = 'button';
    bellBtn.className = 'ff-btn';
    bellBtn.textContent = t('btnDemoBell', lang);
    bellBtn.addEventListener('click', async () => {
      if (trialMode) {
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
    bridge.applyAllParams(activeSynth);
    solveBanner.classList.add('visible');
    applySolvedBundle(await bridge.solveSpec(activeSpec), shared.name);
  } else {
    await selectPreset(0);
  }
}

void bootstrap();
