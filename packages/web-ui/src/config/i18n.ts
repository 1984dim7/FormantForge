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
    modeWorkshop: 'Workshop',
    kneadBtn: 'Knead this shape in Workshop',
    wsTabShape: 'Shape',
    wsTabHoles: 'Holes',
    wsTabRibs: 'Ribs',
    wsTabSupport: 'Support',
    wsTabMaterial: 'Material',
    wsClay: 'Clay',
    wsPen: 'Pen',
    wsMirror: 'Mirror Symmetry',
    wsSigma: 'Clay Pull Radius',
    wsSize: 'Body Size',
    wsArch: 'Arch Height',
    wsThick: 'Shell Thickness',
    wsTaper: 'Edge Taper',
    wsUndo: 'Undo',
    wsRedo: 'Redo',
    wsResetView: 'Reset View',
    wsAutoStrike: 'Auto',
    wsInterval: 'Interval',
    wsHintDrag: 'Drag the cyan outline to sculpt shape. Click inside the body to tap & move auto-strike.',
    wsComingW3: 'Interactive tools coming next.',
    wsCompareStub: 'Sculpt left, listen live, and compare shapes here.',
    catAll: 'All',
    catStrings: 'Strings',
    catPercussion: 'Percussion',
    catWinds: 'Winds',
    catExotic: 'Exotic',
    selectInstrument: 'Select Instrument...',
    saveBtn: 'Save',
    abBtn: 'A/B',
    mutateBtn: 'Mutate',
    enableAudio: 'Enable Audio',
    trialBadge: 'TRIAL',
    helpTooltip: 'Controls & Help',
    settingsTooltip: 'Settings & Tools',
    showcaseTooltip: 'Showcase / Clean Stage Mode',
    exitShowcase: 'Exit Showcase (Esc)',
    prevInst: 'Previous Instrument',
    nextInst: 'Next Instrument',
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
    lblYoungs: 'Young\'s Modulus (<span class="ff-math">E</span>)',
    lblDensity: 'Mass Density (<span class="ff-math">ρ</span>)',
    lblPoisson: 'Poisson\'s Ratio (<span class="ff-math">ν</span>)',
    lblAniso: 'Grain Anisotropy (<span class="ff-math">E<sub>t</sub>/E<sub>l</sub></span>)',
    lblLoss: 'Internal Loss (<span class="ff-math">α</span>)',
    secCavity: 'Cavity & String Network',
    lblHelmholtz: 'Helmholtz Air Cavity',
    lblStringBridge: '3D Coupled String Bridge',
    lblDragBridge: 'Drag Bridge in 3D (Shift+Drag)',
    lblBridgePad: 'Bridge XY Position',
    lblStringMaterial: 'String Material',
    lblStringCount: 'String Count',
    lblStringGauge: 'String Gauge',
    lblStringTension: 'String Tension',
    lblBowAngle: 'Bow Angle',
    lblRoomType: 'Acoustic Space / Room',
    lblRoomMix: 'Room Space Mix',
    lblRoomSize: 'Room Size Scale',
    xrayBtn: 'Mesh Wire',
    xrayTooltip: 'Toggle FEM Mesh Wireframe Inspection',
    specTabModes: 'Modes',
    specTabWave: 'Wave',
    specTabBoth: 'Both',

    // Right drawer
    secExciter: 'Exciter & Articulation',
    lblPlayMode: 'Play Mode',
    modeInstrument: 'Instrument',
    modeSpatial: 'Spatial',
    modeSampler: 'Sampler',
    spatialHint: 'Maps MIDI 36–84 across strike location (Edge → Center → Rim) at natural body pitch.',
    btnCaptureSpot: 'Capture Sweet Spot',
    btnExportSampleWav: 'Export WAV',
    samplerUncaptured: 'Not captured yet',
    samplerCapturing: 'Capturing...',
    samplerCapturedLabel: 'Captured',
    lblSamplerRoot: 'Sweet-Spot Root Note',
    lblSamplerAttack: 'Sampler Attack',
    lblSamplerRelease: 'Sampler Release',
    lblSamplerLoop: 'Crossfade Loop Sustain',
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
    audition: '▶ Audition',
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
    modeWorkshop: '工房',
    kneadBtn: 'この楽器を工房でこねる',
    wsTabShape: '形',
    wsTabHoles: '穴',
    wsTabRibs: '補強',
    wsTabSupport: '支え',
    wsTabMaterial: '材質',
    wsClay: '粘土',
    wsPen: 'ペン',
    wsMirror: '左右対称',
    wsSigma: '一緒に動く範囲',
    wsSize: '全体の大きさ',
    wsArch: '反り（アーチ）',
    wsThick: '板の厚み',
    wsTaper: '縁の薄さ',
    wsUndo: '取り消し',
    wsRedo: 'やり直し',
    wsResetView: '視点を戻す',
    wsAutoStrike: '連打',
    wsInterval: '間隔',
    wsHintDrag: '水色の輪郭線を左ドラッグで変形。ボディの内側をクリックするとその場所を連打します。',
    wsComingW3: '次のステップ（W3）で詳細ツールが追加されます。',
    wsCompareStub: '左の道具で形を変えながら自動連打で響きを聴き比べできます（比較の箱は W5 で追加）。',
    catAll: 'すべて',
    catStrings: '弦楽器・鍵盤',
    catPercussion: '打楽器',
    catWinds: '管楽器',
    catExotic: '特殊素材',
    selectInstrument: '楽器を選択...',
    saveBtn: '保存',
    abBtn: 'A/B',
    mutateBtn: '微変動',
    enableAudio: '音声ON',
    trialBadge: '体験版',
    helpTooltip: '操作ヘルプ',
    settingsTooltip: '設定・ツール',
    showcaseTooltip: 'ショーケース / 録画モード',
    exitShowcase: 'ショーケース終了 (Esc)',
    prevInst: '前の楽器',
    nextInst: '次の楽器',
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
    lblYoungs: 'ヤング率 (<span class="ff-math">E</span>)',
    lblDensity: '密度 (<span class="ff-math">ρ</span>)',
    lblPoisson: 'ポアソン比 (<span class="ff-math">ν</span>)',
    lblAniso: '木目異方性 (<span class="ff-math">E<sub>t</sub>/E<sub>l</sub></span>)',
    lblLoss: '内部減衰 (<span class="ff-math">α</span>)',
    secCavity: '空洞共鳴・弦ネットワーク',
    lblHelmholtz: 'ヘルムホルツ空洞共鳴',
    lblStringBridge: '3D 連成弦ブリッジ',
    lblDragBridge: '3Dブリッジ移動 (Shift+ドラッグ)',
    lblBridgePad: 'ブリッジ 2D位置 (U, V)',
    lblStringMaterial: '弦の材質',
    lblStringCount: '弦の本数',
    lblStringGauge: '弦の太さ (ゲージ)',
    lblStringTension: '弦の張力 (テンション)',
    lblBowAngle: '弓の当て角度',
    lblRoomType: '音響空間・部屋モデル',
    lblRoomMix: '空間・初期反射ミックス',
    lblRoomSize: '部屋サイズ倍率',
    xrayBtn: 'FEM網',
    xrayTooltip: 'FEM計算メッシュのワイヤーフレーム表示を切替',
    specTabModes: 'モード',
    specTabWave: '波形',
    specTabBoth: '両方',

    // Right drawer
    secExciter: '励振源・アーティキュレーション',
    lblPlayMode: '演奏モード',
    modeInstrument: '楽器',
    modeSpatial: '空間打点',
    modeSampler: 'サンプラー',
    spatialHint: '固有ピッチを保ちつつ鍵盤 (MIDI 36–84) に応じて叩く位置（端 → 中央 → 縁）を変化させます。',
    btnCaptureSpot: 'スイートスポット収録',
    btnExportSampleWav: 'WAV 書き出し',
    samplerUncaptured: '未収録',
    samplerCapturing: '収録中...',
    samplerCapturedLabel: '収録済',
    lblSamplerRoot: '収録ルート音高',
    lblSamplerAttack: '立ち上がり (Attack)',
    lblSamplerRelease: 'リリース減衰 (Release)',
    lblSamplerLoop: 'クロスフェード・ループ',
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
    audition: '▶ 試奏',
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

export const TIP_DICT = {
  en: {
    youngs: 'Higher E stiffens the material, raising natural pitches and bright upper-partial attack.',
    density: 'Higher ρ adds inertia, lowering body resonances into deeper, weightier fundamentals.',
    poisson: 'Controls lateral cross-coupling between bending axes; shifts overtone spacing subtly.',
    aniso: 'Low Et/El recreates directional spruce grain; 1.0 gives isotropic metal/crystal rings.',
    loss: 'Higher α dampens body ring faster (short woody thud vs. long metallic sustain).',
    inharmonicity: 'Adds stiff-string dispersion, stretching upper partials sharper like real piano bass strings.',
    shimmer: 'Modulates modal pitches dynamically under strong hits for bronze/gong crash character.',
    damping: 'Master decay multiplier across both body modes and coupled waveguide.'
  },
  ja: {
    youngs: '上げると素材が硬くなり、固有ピッチが上昇し高域のアタック倍音が際立ちます。',
    density: '上げると重く重厚になり、ボディ全体の共振周波数が低く沈みます。',
    poisson: '縦横の曲げ連動性を決め、倍音同士のわずかな間隔・うねりを変化させます。',
    aniso: '低いと木材特有の繊維方向性が出ます。1.0で金属・水晶のような等方性の響きになります。',
    loss: '上げると素材の内部摩擦が増え、余韻が短くドライな木質トーンになります。',
    inharmonicity: '弦の曲げ剛性により高次倍音をわずかにシャープさせ、ピアノや金属弦のリアルな太さを出します。',
    shimmer: '強く叩いた時だけピッチや倍音が揺らぎ、銅鑼やシンバルのような非線形な広がりを生みます。',
    damping: 'ボディ共鳴と導波管全体の残響長さをまとめて調整します。'
  }
} as const;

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
    { title: '3D形状ファイル (.OBJ / .STL) 読込', desc: '右上の設定メニューから、自作の3Dモデルを読み込んで物理演算楽器に変換できます。' }
  ]
};
