export type Lang = 'en' | 'ja';

const STORAGE_KEY = 'ff-lang';

export function getInitialLang(): Lang {
  try {
    const saved = localStorage.getItem(STORAGE_KEY);
    if (saved === 'en' || saved === 'ja') return saved;
  } catch {
    /* ignore storage errors */
  }
  return typeof navigator !== 'undefined' && navigator.language.toLowerCase().startsWith('ja') ? 'ja' : 'en';
}

export function saveLang(lang: Lang): void {
  try {
    localStorage.setItem(STORAGE_KEY, lang);
  } catch {
    /* ignore */
  }
}

export type InstrumentCategory = 'all' | 'strings' | 'percussion' | 'winds' | 'exotic';

export const DICT = {
  en: {
    modeLab: 'Lab',
    modePerform: 'Perform',
    catAll: 'All',
    catStrings: 'Strings',
    catPercussion: 'Percussion',
    catWinds: 'Winds',
    catExotic: 'Exotic',
    selectInstrument: 'Select Instrument...',
    saveBtn: 'Save',
    enableAudio: 'Enable Audio',
    trialBadge: 'TRIAL',
    helpTooltip: 'Controls & Help',
    settingsTooltip: 'Settings & Tools',
    solvingFem: 'Solving FEM...',

    // Edge drawer tabs
    toggleLeftDrawer: 'Toggle Structural Panel',
    toggleRightDrawer: 'Toggle Sound & DSP Panel',

    // Left drawer
    secStructure: '3D Structural Assembly',
    lblGeometry: 'Body Geometry',
    lblBoundary: 'Boundary Support',
    lblLength: 'Length',
    lblWidth: 'Width / Diameter',
    lblThickness: 'Shell / Wall Thickness',
    lblArch: 'Arch / Undercut',
    lblWaist: 'Contour Waist',
    lblTaper: 'Edge Thickness Taper',
    lblRibs: 'Internal Braces',
    lblRibStiff: 'Brace Stiffness',
    secMaterial: 'Material & Physics',
    lblMaterial: 'Material',
    lblYoungs: "Young's Modulus (E)",
    lblDensity: 'Mass Density (rho)',
    lblPoisson: "Poisson's Ratio (nu)",
    lblAniso: 'Grain Anisotropy (ET/EL)',
    lblLoss: 'Internal Loss (alpha)',
    secCavity: 'Cavity & String Network',
    lblHelmholtz: 'Helmholtz Air Cavity',
    lblStringBridge: '3D Coupled String Bridge',
    lblDragBridge: 'Drag Bridge in 3D (Shift+Drag)',
    lblBridgeU: 'Bridge Pos U',
    lblBridgeV: 'Bridge Pos V',

    // Right drawer
    secExciter: 'Exciter & Articulation',
    excHammer: 'Hammer',
    excPluck: 'Pluck',
    excBow: 'Bow',
    excAirJet: 'Air Jet',
    excReed: 'Reed',
    lblPitchTrack: 'Pitch-Track MIDI Notes',
    lblHardnessHammer: 'Hammer Hardness',
    lblHardnessPluck: 'Pick / Nail Sharpness',
    lblHardnessBow: 'Bow Rosin Bite',
    lblHardnessJet: 'Jet Focus / Lip Angle',
    lblHardnessReed: 'Reed Stiffness',
    lblDamping: 'Body Damping',
    lblBrightness: 'Spectral Brightness',
    secCoupling: '1D Waveguide Coupling',
    lblStrCoupling: 'String -> Body Coupling',
    lblBoreCoupling: 'Bore -> 3D Wall Coupling',
    lblInharmonicity: 'Stiffness Inharmonicity',
    lblDetune: 'Unison String Detune',
    secOutput: 'Radiation & Output',
    lblShimmer: 'Nonlinear Shimmer',
    lblStereoWidth: 'PAT Stereo Width',
    lblMicDist: 'Virtual Mic Distance',
    lblMicAngle: 'Virtual Mic Angle',
    lblRollRate: 'Mallet Roll / Bounce',
    lblMaster: 'Master Output',
    rollSingle: 'Single',

    // Bottom dock & footer
    modalFreqs: 'Modal Eigenfrequencies',
    allModes: 'All Modes',
    peakLabel: 'Peak',
    sustain: 'Sustain',
    panic: 'Panic',
    rec: 'Rec',
    recStop: 'Stop & WAV',
    footerBrand: 'Altview Audio · FormantForge',
    uiScaleLabel: 'UI',
    winSizeLabel: 'Window',

    // Settings Modal
    settingsTitle: 'Settings & Studio Tools',
    lblLanguage: 'Language',
    lblTheme: 'Accent Theme',
    lblShowTelemetry: 'Show Physics Telemetry HUD',
    lblShowMics: 'Show 3D Virtual Microphones',
    secTools: 'Import, Export & Utilities',
    btnLoadPreset: 'Load .ffinst Preset...',
    btnImportObj: 'Import 3D Mesh (.OBJ / .STL)...',
    btnDemoBell: 'Load Demo Bronze Bell (.OBJ)',
    btnCopyShare: 'Copy Shareable URL',
    btnCopied: 'Copied!',
    objDesc: 'Voxelizes any external 3D .OBJ or .STL CAD/Blender model into tetrahedral finite elements and computes its acoustic resonances.',
    btnBack: '← Back',
    btnClose: 'Close',

    // Help Modal
    helpTitle: 'FormantForge Quick Guide',

    // Save Modal
    saveTitle: 'Save / Export Preset',
    saveNameLabel: 'Instrument Name',
    btnCopyJson: 'Copy JSON',
    btnDownloadJson: 'Download .ffinst.json',
    saveHint: 'Use "Copy JSON" inside Logic Pro / DAWs, or "Download" in browsers to save reusable presets.',

    // Trial Modal
    trialTitle: 'FormantForge Free Browser Trial',
    trialMessage: 'You are using the free Trial Edition. 4 flagship instruments (Piano, Guitar, Bell, Flute) and full real-time 3D/DSP tweaking are unlocked. Custom .OBJ/.STL mesh import, Preset Save/Export, and the full 16+ instrument catalog are available in the Full AU/VST3 Edition.',
    trialLockedOption: ' (Full Edition)'
  },
  ja: {
    modeLab: 'Lab',
    modePerform: 'Perform',
    catAll: 'すべて',
    catStrings: '弦楽器・鍵盤',
    catPercussion: '打楽器',
    catWinds: '管楽器',
    catExotic: '特殊素材',
    selectInstrument: '楽器を選択...',
    saveBtn: '保存',
    enableAudio: '音声ON',
    trialBadge: '体験版',
    helpTooltip: '操作ヘルプ',
    settingsTooltip: '設定・ツール',
    solvingFem: 'FEM解析中...',

    // Edge drawer tabs
    toggleLeftDrawer: '構造パネルを開閉',
    toggleRightDrawer: '音響・DSPパネルを開閉',

    // Left drawer
    secStructure: '3D 構造モデル',
    lblGeometry: 'ボディ形状',
    lblBoundary: '支持境界条件',
    lblLength: '長さ',
    lblWidth: '幅 / 直径',
    lblThickness: '板厚 / 肉厚',
    lblArch: 'アーチ高 / 削り深さ',
    lblWaist: 'くびれカーブ',
    lblTaper: '外周テーパー比',
    lblRibs: '内部ブレーシング本数',
    lblRibStiff: '力木・ブレーシング剛性',
    secMaterial: '材質・物性パラメータ',
    lblMaterial: '材質プリセット',
    lblYoungs: 'ヤング率 (E)',
    lblDensity: '密度 (rho)',
    lblPoisson: 'ポアソン比 (nu)',
    lblAniso: '木目異方性 (ET/EL)',
    lblLoss: '内部減衰 (alpha)',
    secCavity: '空洞共鳴・弦ネットワーク',
    lblHelmholtz: 'ヘルムホルツ空洞共鳴',
    lblStringBridge: '3D 連成弦ブリッジ',
    lblDragBridge: '3Dブリッジ移動 (Shift+ドラッグ)',
    lblBridgeU: 'ブリッジ位置 U',
    lblBridgeV: 'ブリッジ位置 V',

    // Right drawer
    secExciter: '励振源・アーティキュレーション',
    excHammer: '打撃',
    excPluck: '撥弦',
    excBow: '擦弦',
    excAirJet: 'エアジェット',
    excReed: 'リード',
    lblPitchTrack: 'MIDIピッチ追従',
    lblHardnessHammer: 'ハンマー硬度',
    lblHardnessPluck: 'ピック / 爪の鋭さ',
    lblHardnessBow: '弓の松脂バイト',
    lblHardnessJet: 'ジェット収束 / 吹込角',
    lblHardnessReed: 'リード硬度',
    lblDamping: 'ボディ減衰',
    lblBrightness: '高域ブライトネス',
    secCoupling: '1D 導波管・弦連成',
    lblStrCoupling: '弦 → ボディ連成量',
    lblBoreCoupling: '管体 → 3D壁面共鳴',
    lblInharmonicity: '剛性非調和性',
    lblDetune: 'ユニゾンデチューン',
    secOutput: '放射・空間・出力',
    lblShimmer: '非線形シマー',
    lblStereoWidth: 'PAT ステレオ幅',
    lblMicDist: '仮想マイク距離',
    lblMicAngle: '仮想マイク角度',
    lblRollRate: 'ロール / バウンス連打',
    lblMaster: 'マスター出力',
    rollSingle: '単発',

    // Bottom dock & footer
    modalFreqs: '固有モード周波数分布',
    allModes: '全モード表示',
    peakLabel: 'ピーク',
    sustain: 'サステイン',
    panic: '全音停止',
    rec: '録音',
    recStop: '停止・保存',
    footerBrand: 'Altview Audio · FormantForge',
    uiScaleLabel: '表示倍率',
    winSizeLabel: 'サイズ',

    // Settings Modal
    settingsTitle: '設定・スタジオツール',
    lblLanguage: '表示言語 (Language)',
    lblTheme: 'テーマカラー',
    lblShowTelemetry: '物理HUDテレメトリを表示 (Hz / FEM)',
    lblShowMics: '3D仮想ステレオマイクを表示',
    secTools: '外部読み込み・ユーティリティ',
    btnLoadPreset: 'プリセット読込 (.ffinst)...',
    btnImportObj: '3Dメッシュ読込 (.OBJ / .STL)...',
    btnDemoBell: 'デモ用 銅鐘メッシュ (.OBJ) を試す',
    btnCopyShare: '共有リンクをコピー',
    btnCopied: 'コピー完了!',
    objDesc: 'Blender 等で作成した外部 3D 形状ファイル（.OBJ / .STL）を四面体FEMメッシュ化して、そのまま楽器として演奏できます。',
    btnBack: '← 戻る',
    btnClose: '閉じる',

    // Help Modal
    helpTitle: 'FormantForge クイック操作ガイド',

    // Save Modal
    saveTitle: 'プリセット保存 / エクスポート',
    saveNameLabel: '楽器・プリセット名',
    btnCopyJson: 'JSONをコピー',
    btnDownloadJson: '.ffinst.json を保存',
    saveHint: 'Logic Pro等のDAW内では「JSONをコピー」またはDAW側のプリセット保存を、ブラウザ版では「.ffinst.json を保存」をご利用ください。',

    // Trial Modal
    trialTitle: 'FormantForge 無料体験版について',
    trialMessage: '現在は機能限定のブラウザ体験版です。代表4楽器（ピアノ・ギター・鐘・黒曜石フルート）とリアルタイム3D/DSPパラメータ操作をお試しいただけます。全16種以上のカタログ、プリセット保存、外部.OBJ/.STL読込は製品版（AU/VST3）で解放されます。',
    trialLockedOption: '（製品版限定）'
  }
} as const;

export type I18nKey = keyof typeof DICT.en;

export function t(key: I18nKey, lang: Lang): string {
  return DICT[lang][key] ?? DICT.en[key];
}

export const HELP_ITEMS: Record<Lang, Array<{ title: string; desc: string }>> = {
  en: [
    { title: 'Click 3D Surface', desc: 'Excite the instrument directly at any point. Different strike locations excite different modal patterns.' },
    { title: 'Orbit & Zoom', desc: 'Drag empty background to rotate the 3D body. Scroll wheel or pinch to zoom.' },
    { title: 'Shift + Drag (Bridge)', desc: 'When 3D Coupled String Bridge is enabled, hold Shift and drag across the body to move the bridge.' },
    { title: 'Mode Inspector (Chladni)', desc: 'Click any vertical resonance bar in the bottom-left spectrum to freeze & visualize its 3D nodal lines.' },
    { title: 'Keyboard & MIDI', desc: 'Play with Z–M / Q–I keys, the bottom piano strip, or any hardware/DAW MIDI track.' },
    { title: '3D Mesh Import (.OBJ/.STL)', desc: 'Turn custom Blender or CAD 3D shapes into playable resonant instruments via Settings → Import 3D Mesh.' }
  ],
  ja: [
    { title: '3Dモデルをクリックして発音', desc: '楽器の好きな位置を叩く/弾くと、その座標の固有振動モードに応じて音色が変化します。' },
    { title: '視点の回転・ズーム', desc: '背景をドラッグすると3Dモデルを回転、スクロール/ピンチで拡大縮小できます。' },
    { title: 'Shift + ドラッグでブリッジ移動', desc: '弦連成ON時にShiftキーを押しながらドラッグすると、3D上で弦のブリッジ位置を動かせます。' },
    { title: 'クラドニ固有モード可視化', desc: '左下の周波数バーをクリックすると、その共振周波数でボディがどう波打つか（節線）を静止解析できます。' },
    { title: '鍵盤 ＆ MIDI演奏', desc: 'PCキーボード（Z〜M / Q〜I）、画面下鍵盤、またはDAWのMIDIトラックからポリフォニック演奏できます。' },
    { title: '3D形状ファイル (.OBJ / .STL) 読込', desc: '右上の⚙設定メニューから、自作の3Dモデルを読み込んで物理演算楽器に変換できます。' }
  ]
};
