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
import { getLocalizedPresetName, MaterialOptionItem, PresetBrowser, PresetCatalogItem } from './components/PresetBrowser';
import { SpectrumAndModes } from './components/SpectrumAndModes';
import { TutorialModalController } from './components/TutorialModal';
import { ExciterDirectionPad } from './components/ExciterDirectionPad';
import { RoomSpacePad } from './components/RoomSpacePad';
import { APP_VERSION } from './config/version';
import { DEFAULT_CHECKOUT_URL, isTrialMode, TRIAL_ALLOWED_SLUGS } from './config/edition';
import { trackSiteEvent } from './config/siteEvents';
import { getInitialLang, I18nKey, Lang, saveLang, t, TIP_DICT } from './config/i18n';
import { computeStringPhysics, getAllowedExciters, STRING_MATERIALS } from './config/physicsRules';
import { applyHostPlatform } from './config/platform';
import { applyTheme } from './config/themes';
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
  5: { labelEn: 'Imported 3D Mesh (.OBJ/.STL)', labelJa: '外部3Dメッシュ (.OBJ/.STL)' },
  9: { labelEn: 'Workshop Custom Outline', labelJa: '工房カスタム輪郭' },
  10: { labelEn: 'Revolved 3D Object', labelJa: '回転体オブジェクト (3D)' }
};

function getMaterialSwatchColor(matId: number): string {
  const map: Record<number, string> = {
    0: '#d6a674',  // Sitka Spruce
    13: '#c88355', // Red Cedar
    14: '#dba463', // Flamed Maple
    2: '#8f4f38',  // Rosewood
    11: '#495264', // Grenadilla
    15: '#b7c76b', // Bamboo
    25: '#e3cca6', // Paulownia Kiri
    1: '#d49d56',  // Bell Bronze
    16: '#e5be62', // Brass
    17: '#d47c55', // Copper
    4: '#a8bdd4',  // Steel
    20: '#6e7e91', // Cast Iron
    5: '#cbd9e8',  // Aluminum
    10: '#9ab4ce', // Titanium
    6: '#f4c855',  // 24K Gold
    22: '#9ab0c4', // Pure Beryllium
    23: '#4c5460', // Pure Tungsten
    24: '#c0ccd8', // Vitreloy Bulk Metallic Glass
    27: '#59616d', // Pure Lead
    29: '#8994a4', // Muonionalusta Meteorite
    33: '#a676e6', // Bismuth Crystal
    38: '#a6aebc', // Nitinol SMA
    18: '#eef4fa', // Porcelain
    3: '#80eeff',  // Quartz Crystal
    7: '#596b85',  // Obsidian
    21: '#9ce7ff', // Acrylic
    26: '#d4f4ff', // Bohemian Lead Crystal
    28: '#505a64', // Sanukite
    30: '#4e6386', // Single-Crystal Silicon
    39: '#9ef238', // Uranium Glass
    19: '#394557', // CFRP
    9: '#a8f3ff',  // Glacial Ice
    8: '#dffbff',  // Diamond
    12: '#c084fc', // Exotic
    31: '#d8c298', // Stretched Rawhide
    32: '#ede2c8', // Mammoth Ivory
    34: '#2ce0ec', // Auxetic Metamaterial
    35: '#9ad8ff', // Silica Aerogel
    36: '#323842', // Acoustic Elastomer
    37: '#444b57'  // Pyrolytic Graphite
  };
  return map[matId] ?? '#94a3b8';
}

const MATERIALS: Array<{
  value: number;
  labelEn: string;
  labelJa: string;
  descEn: string;
  descJa: string;
  group: MaterialOptionItem['group'];
  E: number;
  aniso: number;
  rho: number;
  nu: number;
  alpha: number;
}> = [
  { value: 0, labelEn: 'Sitka Spruce (Orthotropic Wood)', labelJa: 'シトカ・スプルース (木材/異方性)', descEn: 'Featherweight grain-aligned tonewood; crisp acoustic projection.', descJa: '軽量で繊維方向に強い楽器響板の王道。澄んだ立ち上がり。', group: 'wood', E: 13.8, aniso: 0.075, rho: 430, nu: 0.37, alpha: 1.6 },
  { value: 13, labelEn: 'Western Red Cedar (Warm Acoustic Top)', labelJa: 'ウエスタンレッドシダー (米杉)', descEn: 'Softer warm-voiced wood that blooms easily on gentle touches.', descJa: '柔らかく温かみのある杉材。弱打でも豊かな低中域。', group: 'wood', E: 9.2, aniso: 0.08, rho: 370, nu: 0.38, alpha: 1.9 },
  { value: 14, labelEn: 'Flamed Tone Maple (Carved Violin Back)', labelJa: 'フレイムド・メイプル (楓)', descEn: 'Dense curly maple balancing woody warmth and bright bite.', descJa: '適度な密度と張りを持つ楓材。輪郭がくっきり響く。', group: 'wood', E: 12.6, aniso: 0.12, rho: 630, nu: 0.36, alpha: 1.5 },
  { value: 2, labelEn: 'Honduran Rosewood (Tone Bar)', labelJa: 'ホンジュラス・ローズウッド', descEn: 'Oil-rich marimba hardwood with deep, focused fundamental.', descJa: 'マリンバに用いられる重厚硬質な黒檀系木材。深い基音。', group: 'wood', E: 16.5, aniso: 0.11, rho: 840, nu: 0.35, alpha: 1.4 },
  { value: 11, labelEn: 'Grenadilla Blackwood (Woodwind)', labelJa: 'グラナディラ (管楽器黒檀)', descEn: 'Ultra-dense African blackwood for dark, woody woodwind sheen.', descJa: '水に沈む超高密度木管材。重く引き締まった木質トーン。', group: 'wood', E: 17.6, aniso: 0.14, rho: 1270, nu: 0.36, alpha: 1.9 },
  { value: 15, labelEn: 'Moso Bamboo (Natural Fiber Tube)', labelJa: '孟宗竹 (バンブー)', descEn: 'Hollow vascular fibers give fast, hollow, Asian reed-like timbre.', descJa: 'しなやかな竹繊維による素早く中空感のある自然な響き。', group: 'wood', E: 18.5, aniso: 0.09, rho: 720, nu: 0.32, alpha: 1.3 },
  { value: 25, labelEn: 'Paulownia / Aizu Kiri (Ultra-Light)', labelJa: '桐・会津桐 (箏響板 / 超軽量材)', descEn: 'Ultra-light Japanese koto tonewood with airy, fastblooming decay.', descJa: '箏の響板に使う超軽量な桐材。柔らかく空気感のある余韻。', group: 'wood', E: 6.8, aniso: 0.068, rho: 280, nu: 0.36, alpha: 1.85 },
  { value: 1, labelEn: 'Cast Bell Bronze', labelJa: '鋳造青銅 (ベルブロンズ)', descEn: 'Classic B20 bell alloy with lush, long-ringing golden overtones.', descJa: '鐘やシンバルに使われる伝統的青銅。華麗な倍音と長い余韻。', group: 'metal', E: 105.0, aniso: 1.0, rho: 8600, nu: 0.34, alpha: 0.42 },
  { value: 16, labelEn: 'Cartridge Brass (Cymbal / Horn)', labelJa: '真鍮 (ブラス/シンバル)', descEn: 'Bright golden alloy with bold mid-high metallic shimmer.', descJa: '明るく華やかな金管の響き。中高域の張り出しが際立つ。', group: 'metal', E: 110.0, aniso: 1.0, rho: 8530, nu: 0.34, alpha: 0.46 },
  { value: 17, labelEn: 'Pure Oxygen-Free Copper', labelJa: '純銅 (コッパー)', descEn: 'Softer, slightly darker copper metal with warm mellow decay.', descJa: '柔らかく落ち着いた響きの純銅。金属感が角立ちにくい。', group: 'metal', E: 117.0, aniso: 1.0, rho: 8960, nu: 0.34, alpha: 0.72 },
  { value: 4, labelEn: 'Tempered Spring Steel', labelJa: '焼入れバネ鋼 (スチール)', descEn: 'Elastic high-carbon steel with clean, sustained bright chime.', descJa: '伸びやかで均一な金属音。スチールパンや鐘に最適。', group: 'metal', E: 205.0, aniso: 1.0, rho: 7850, nu: 0.29, alpha: 0.38 },
  { value: 20, labelEn: 'Gray Cast Iron (Pan / Frame)', labelJa: 'ねずみ鋳鉄 (キャストアイアン)', descEn: 'Flake graphite dampens ringing into a dry, gritty industrial thud.', descJa: '内部黒鉛により余韻が抑えられた無骨でドライな鉄の響き。', group: 'metal', E: 115.0, aniso: 1.0, rho: 7200, nu: 0.26, alpha: 1.25 },
  { value: 5, labelEn: 'Aerospace Aluminum 6061', labelJa: '航空機用アルミ合金 6061', descEn: 'Light, crisp aluminum alloy with fast attack and pure sustain.', descJa: '軽くクリアで素直な立ち上がり。音叉や鉄琴に近い響き。', group: 'metal', E: 69.0, aniso: 1.0, rho: 2700, nu: 0.33, alpha: 0.55 },
  { value: 10, labelEn: 'Titanium Grade 5', labelJa: 'チタン合金 Grade 5', descEn: 'High strength-to-weight ratio for pure, glassy metallic bell sustain.', descJa: '軽量高強度で澄み切った金属倍音が長く伸びるチタン合金。', group: 'metal', E: 114.0, aniso: 1.0, rho: 4430, nu: 0.34, alpha: 0.34 },
  { value: 6, labelEn: '24K Pure Gold (Ultra-Dense)', labelJa: '24K 純金 (超高密度金属)', descEn: 'Extreme mass lowers pitch for a syrupy, velvet-warm golden bell.', descJa: '圧倒的な比重で低く甘い音程が重厚に響く純金トーン。', group: 'metal', E: 79.0, aniso: 1.0, rho: 19300, nu: 0.42, alpha: 0.65 },
  { value: 22, labelEn: 'Pure Acoustic Beryllium (12.4 km/s)', labelJa: '純ベリリウム (超高音速ツイーター材)', descEn: 'Forbidden ultra-fast tweeter metal; razor-sharp pitch & air.', descJa: '高級ツイーター材の超音速金属。極めて高い音程と解像度。', group: 'metal', E: 287.0, aniso: 1.0, rho: 1850, nu: 0.05, alpha: 0.24 },
  { value: 23, labelEn: 'Pure Tungsten (Max Impedance)', labelJa: '純タングステン (超高音響インピーダンス)', descEn: 'Maximum acoustic impedance; heavy tank mass yet cold crystalline ring.', descJa: '最大級の音響インピーダンス。重戦車のような質量と硬質な鐘音。', group: 'metal', E: 411.0, aniso: 1.0, rho: 19250, nu: 0.28, alpha: 0.22 },
  { value: 24, labelEn: 'Bulk Metallic Glass (Vitreloy-1)', labelJa: 'バルク金属ガラス (リキッドメタル)', descEn: 'Amorphous alloy with near-zero internal friction and glassy sustain.', descJa: '結晶粒界ゼロのアモルファス金属。驚くほど減衰しない長い余韻。', group: 'metal', E: 96.0, aniso: 1.0, rho: 6125, nu: 0.36, alpha: 0.09 },
  { value: 27, labelEn: 'Pure Acoustic Lead (Heavy Damped)', labelJa: '純鉛 (高質量・無響重金属)', descEn: 'Ultra-heavy, ultra-soft metal producing a dull, deadened thud.', descJa: '極端に重く柔らかい無響金属。ほとんど響かない鈍い重低音。', group: 'metal', E: 16.0, aniso: 1.0, rho: 11340, nu: 0.44, alpha: 6.2 },
  { value: 29, labelEn: 'Muonionalusta Iron Meteorite', labelJa: 'ムオニオナルスタ鉄隕石 (ウィドマンシュテッテン)', descEn: 'Octahedrite crystal bands create slight stereo beating & shimmer.', descJa: '宇宙由来の結晶構造が微細な異方性のうなりと澄んだ余韻を生む。', group: 'metal', E: 198.0, aniso: 0.74, rho: 7870, nu: 0.29, alpha: 0.28 },
  { value: 33, labelEn: 'Hopper Bismuth Crystal (Stepped Oxide)', labelJa: 'ビスマス結晶 (虹色酸化皮膜)', descEn: 'Dense stepped crystal geometry yielding eerie, dense cluster partials.', descJa: '階段状結晶による独特で妖しい金属的クラスター倍音。', group: 'metal', E: 32.0, aniso: 1.0, rho: 9780, nu: 0.33, alpha: 0.92 },
  { value: 38, labelEn: 'Nitinol Shape-Memory Alloy (NiTi)', labelJa: 'ニチノール (温度相転移・形状記憶合金)', descEn: 'Superelastic alloy bridging muted low ring and shimmering high steel.', descJa: '超弾性を持つ特殊合金。温度で剛性と響きが劇的に変化。', group: 'metal', E: 83.0, aniso: 1.0, rho: 6450, nu: 0.33, alpha: 0.35 },
  { value: 18, labelEn: 'Fine Kiln Porcelain (Ceramic)', labelJa: '白磁・陶磁器 (ポーセリン)', descEn: 'Vitreous ceramic bowl tone—bright, delicate, and clean.', descJa: '高温焼成の磁器。凛とした透明感ある硬質な響き。', group: 'glass', E: 74.0, aniso: 1.0, rho: 2450, nu: 0.22, alpha: 0.52 },
  { value: 3, labelEn: 'Optical Quartz Crystal', labelJa: '光学石英クリスタル', descEn: 'Pure fused silica; celestial, long-sustaining glass singing tone.', descJa: '純粋な石英ガラス。天上的で透明感あふれる長いサステイン。', group: 'glass', E: 72.0, aniso: 1.0, rho: 2200, nu: 0.17, alpha: 0.28 },
  { value: 7, labelEn: 'Volcanic Obsidian (Glass)', labelJa: '黒曜石 (オブシディアン/火山ガラス)', descEn: 'Dense natural volcanic glass with icy attack and brittle sparkle.', descJa: '鋭利で澄んだ高域と冷たいアタックを持つ天然火山ガラス。', group: 'glass', E: 70.0, aniso: 1.0, rho: 2400, nu: 0.20, alpha: 0.22 },
  { value: 21, labelEn: 'Optical Acrylic (Polymer)', labelJa: '光学アクリル樹脂', descEn: 'Soft, damped clear polymer producing warm hollow xylophone thumps.', descJa: '柔らかく温かいプラスチック共鳴。素朴で短いマレット音。', group: 'glass', E: 3.2, aniso: 1.0, rho: 1180, nu: 0.37, alpha: 3.4 },
  { value: 26, labelEn: 'Bohemian Lead Crystal (24% PbO)', labelJa: 'ボヘミアン・レッドクリスタル', descEn: 'Lead-doped wine-glass crystal with rich, shimmering singing-rim ring.', descJa: '高密度鉛ガラスが奏でるワイングラス特有の豊潤な倍音。', group: 'glass', E: 62.0, aniso: 1.0, rho: 3100, nu: 0.23, alpha: 0.24 },
  { value: 28, labelEn: 'Sanukite Ringing Stone (Lithophone)', labelJa: 'サヌカイト (カンカン石・讃岐岩)', descEn: 'Japanese volcanic ringing stone famous for clear lithophone chimes.', descJa: '叩くと澄んだ高音が響く日本の天然石楽器（カンカン石）。', group: 'glass', E: 78.0, aniso: 0.86, rho: 2680, nu: 0.23, alpha: 0.16 },
  { value: 30, labelEn: 'Single-Crystal MEMS Silicon', labelJa: '単結晶シリコン (超ハイQ半導体)', descEn: 'Defect-free semiconductor wafer with ultra-high Q and subtle anisotropy.', descJa: '欠陥のない半導体ウェハ。極小損失と結晶方位のうなり。', group: 'glass', E: 169.0, aniso: 0.77, rho: 2329, nu: 0.22, alpha: 0.08 },
  { value: 39, labelEn: 'Fluorescent Uranium Glass (Vaseline)', labelJa: 'ウランガラス (紫外線蛍光ガラス)', descEn: 'Glowing emerald antique glass with liquid, jewel-like chime partials.', descJa: '蛍光発光する希少なウランガラス。宝石のように澄んだ響き。', group: 'glass', E: 66.0, aniso: 1.0, rho: 2580, nu: 0.21, alpha: 0.26 },
  { value: 19, labelEn: 'Carbon Fiber Composite', labelJa: 'カーボンファイバー (CFRP)', descEn: 'Featherweight woven carbon; super-stiff transient and dry acoustic punch.', descJa: '超軽量・超高剛性のCFRP。現代的でタイトなアタック感。', group: 'exotic', E: 135.0, aniso: 0.22, rho: 1580, nu: 0.28, alpha: 0.95 },
  { value: 9, labelEn: 'Glacial Ice', labelJa: '氷河の氷 (クリオ・アイス)', descEn: 'Sub-zero crystalline ice with fragile, watery decaying harmonics.', descJa: '極低温の氷河氷。儚く冷ややかなクリオ倍音と自然な減衰。', group: 'exotic', E: 9.3, aniso: 1.0, rho: 917, nu: 0.33, alpha: 2.4 },
  { value: 8, labelEn: 'Single-Crystal Diamond', labelJa: '単結晶ダイヤモンド', descEn: 'Extreme 17 km/s wave speed; stratospheric ultra-pure crystalline ping.', descJa: '秒速17kmの極限音速。超高音域まで一切濁らないダイヤモンド音色。', group: 'exotic', E: 1050.0, aniso: 1.0, rho: 3515, nu: 0.10, alpha: 0.12 },
  { value: 31, labelEn: 'Stretched Rawhide Parchment', labelJa: '天然羊皮紙・本革膜 (フレームドラム)', descEn: 'Supple organic skin membrane suited for deep frame drums & banjos.', descJa: '柔軟で温かみのある本革の膜。深い太鼓やバンジョーの鳴り。', group: 'exotic', E: 2.4, aniso: 0.45, rho: 960, nu: 0.40, alpha: 4.6 },
  { value: 32, labelEn: 'Fossil Mammoth Ivory', labelJa: '化石マンモスアイボリー (象牙)', descEn: 'Organic bio-mineral ivory blending wood warmth with porcelain clarity.', descJa: '木の温もりと磁器の芯を併せ持つ天然象牙の気品ある響き。', group: 'exotic', E: 17.5, aniso: 0.56, rho: 1880, nu: 0.32, alpha: 1.25 },
  { value: 34, labelEn: 'Auxetic Negative-Poisson Lattice', labelJa: 'オーゼティック負ポアソンメタマテリアル', descEn: 'Re-entrant metamaterial with negative Poisson ratio twisting overtones.', descJa: '負のポアソン比（ν=-0.38）が異常な曲げねじれ倍音比を生む特殊構造。', group: 'exotic', E: 45.0, aniso: 1.0, rho: 1650, nu: -0.38, alpha: 0.36 },
  { value: 35, labelEn: 'Silica Aerogel (Frozen Smoke)', labelJa: 'シリカエアロゲル (凍った煙 / 超低密度)', descEn: '99% air porous solid; bizarre sub-bass whispering fragile resonance.', descJa: '体積の大半が空気の超低密度固体。幽玄で不思議な極低域共鳴。', group: 'exotic', E: 0.025, aniso: 1.0, rho: 120, nu: 0.20, alpha: 1.65 },
  { value: 36, labelEn: 'Subsonic Acoustic Elastomer', labelJa: '超低音速エラストマー (亜音速ゴム)', descEn: 'Subsonic rubbery solid producing rubber-ball boings & heavy thuds.', descJa: '空気より遅い亜音速ポリマー。弾むような重厚な無響低音。', group: 'exotic', E: 0.08, aniso: 1.0, rho: 1150, nu: 0.47, alpha: 9.5 },
  { value: 37, labelEn: 'Pyrolytic Graphite Laminate', labelJa: '熱分解グラファイト (磁気浮上超異方性)', descEn: 'Extreme directional anisotropy splits modes into ghostly dual voices.', descJa: '異方性比0.03の積層炭素。直交方向のピッチ差が生む幻想的な響き。', group: 'exotic', E: 480.0, aniso: 0.03, rho: 2200, nu: 0.25, alpha: 0.26 },
  { value: 12, labelEn: 'Custom Exotic Material', labelJa: 'カスタム特殊素材', descEn: 'Freely dial E, density ρ, Poisson ν, and loss α directly.', descJa: 'ヤング率・密度・ポアソン比・内部減衰を自由に設計できるカスタム素材。', group: 'exotic', E: 85.0, aniso: 1.0, rho: 5000, nu: 0.30, alpha: 0.6 }
];

function getAllowedBoundariesForBody(
  bodyType: number,
  lengthM: number,
  widthM: number,
  lang: Lang
): Array<{ value: number; label: string }> {
  if (bodyType === 2) {
    return [
      { value: 3, label: t('supNodes', lang) },
      { value: 2, label: t('supFree', lang) },
      { value: 0, label: t('supClamped', lang) }
    ];
  }
  if (bodyType === 1 || bodyType === 10) {
    const isTallHungBell = bodyType === 1 && lengthM >= widthM * 0.92;
    return [
      { value: 4, label: isTallHungBell ? t('supCrown', lang) : t('supFloor', lang) },
      { value: 2, label: t('supFree', lang) }
    ];
  }
  if (bodyType === 7 || bodyType === 8) {
    return [
      { value: 0, label: t('supClamped', lang) },
      { value: 2, label: t('supFree', lang) }
    ];
  }
  if (bodyType === 4 || bodyType === 5 || bodyType === 6) {
    return [
      { value: 0, label: t('supPinned', lang) },
      { value: 2, label: t('supFree', lang) }
    ];
  }
  return [
    { value: 0, label: t('supClamped', lang) },
    { value: 1, label: t('supPinned', lang) },
    { value: 2, label: t('supFree', lang) }
  ];
}

interface UnifiedInstrumentEntry {
  key: string;
  slug: string;
  name: string;
  category: string;
  shapeFamily: number;
  isExotic: boolean;
  locked: boolean;
  source: { kind: 'preset'; index: number } | { kind: 'file'; file: string };
}

function resolveShapeFamily(slug: string, name: string): number {
  const s = `${slug} ${name}`.toLowerCase();
  if (/(flute|clarinet|oboe|bore|chime|tubular-bell)/.test(s)) return 6;
  if (/(guitar)/.test(s)) return 7;
  if (/(violin|cello)/.test(s)) return 8;
  if (/(marimba|glockenspiel)/.test(s)) return 2;
  if (/(bell|bowl|wine-glass|gong|tam-tam|skillet|pan|tongue-drum|drum)/.test(s)) return 1;
  if (/(piano|soundboard|harp|plate)/.test(s)) return 3;
  if (/(box|cajon)/.test(s)) return 4;
  return 3;
}

function classifyInstrument(slug: string, name: string): {
  category: string;
  shapeFamily: number;
  isExotic: boolean;
} {
  const s = `${slug} ${name}`.toLowerCase();
  const isExotic = /(gold|obsidian|diamond|cryo|ice|sapphire|titanium|beryllium|tungsten|meteorite|bismuth|auxetic|aerogel|uranium|nitinol)/.test(s);
  const shapeFamily = resolveShapeFamily(slug, name);
  if (/(wine-glass|gong|tam-tam|skillet|pan|tibetan-singing-bowl|tongue-drum)/.test(s)) {
    return { category: 'everyday', shapeFamily, isExotic };
  }
  if (/(flute|clarinet|oboe|bore)/.test(s)) return { category: 'winds', shapeFamily, isExotic };
  if (/(bell|marimba|bowl|glockenspiel|chime|drum)/.test(s)) return { category: 'percussion', shapeFamily, isExotic };
  return { category: 'strings', shapeFamily, isExotic };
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
  opts?: { labelHtml?: boolean; tooltip?: string; onGestureStart?: () => void; onGestureEnd?: () => void }
): {
  el: HTMLElement;
  setValue: (v: number) => void;
  setDefault: (v: number) => void;
  setLabel: (newLabel: string, asHtml?: boolean) => void;
  setTooltip: (tip: string) => void;
  setDisabled: (disabled: boolean) => void;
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

  // Gesture notifications + Shift+Drag fine adjustment (0.18x sensitivity)
  let fineState: { pointerId: number; startX: number; startVal: number; changed: boolean } | null = null;
  let sliderGestureActive = false;
  input.addEventListener('pointerdown', (ev) => {
    if (!sliderGestureActive) {
      sliderGestureActive = true;
      opts?.onGestureStart?.();
    }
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
    if (sliderGestureActive) {
      sliderGestureActive = false;
      opts?.onGestureEnd?.();
    }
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
    },
    setDisabled: (disabled: boolean) => {
      wrap.classList.toggle('is-disabled', disabled);
      input.disabled = disabled;
    }
  };
}

function createKnobField(
  label: string,
  min: number,
  max: number,
  step: number,
  value: number,
  format: (v: number) => string,
  onInput: (v: number) => void,
  onChange?: (v: number) => void,
  opts?: { tooltip?: string; onGestureStart?: () => void; onGestureEnd?: () => void }
): {
  el: HTMLElement;
  setValue: (v: number) => void;
  setDefault: (v: number) => void;
  setLabel: (newLabel: string) => void;
  setTooltip: (tip: string) => void;
} {
  const wrap = document.createElement('div');
  wrap.className = 'ff-knob';
  if (opts?.tooltip) wrap.title = opts.tooltip;

  const dial = document.createElement('div');
  dial.className = 'ff-knob-dial';
  dial.tabIndex = 0;
  dial.setAttribute('role', 'slider');
  dial.setAttribute('aria-label', label);
  dial.setAttribute('aria-valuemin', String(min));
  dial.setAttribute('aria-valuemax', String(max));
  dial.title = 'Drag up/down, scroll, or arrow keys · Double-click resets · Click value to type';

  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('viewBox', '0 0 48 48');
  svg.classList.add('ff-knob-svg');

  const R = 17.5;
  const CX = 24;
  const CY = 24;
  const START_DEG = 135;
  const SWEEP_DEG = 270;

  const arcPath = (degA: number, degB: number) => {
    const a = (degA * Math.PI) / 180;
    const b = (degB * Math.PI) / 180;
    const x1 = CX + Math.cos(a) * R;
    const y1 = CY + Math.sin(a) * R;
    const x2 = CX + Math.cos(b) * R;
    const y2 = CY + Math.sin(b) * R;
    const large = Math.abs(degB - degA) > 180 ? 1 : 0;
    return `M ${x1.toFixed(2)} ${y1.toFixed(2)} A ${R} ${R} 0 ${large} 1 ${x2.toFixed(2)} ${y2.toFixed(2)}`;
  };

  const track = document.createElementNS(ns, 'path');
  track.setAttribute('d', arcPath(START_DEG, START_DEG + SWEEP_DEG));
  track.setAttribute('class', 'ff-knob-track');

  const activeArc = document.createElementNS(ns, 'path');
  activeArc.setAttribute('class', 'ff-knob-arc');

  const cap = document.createElementNS(ns, 'circle');
  cap.setAttribute('cx', String(CX));
  cap.setAttribute('cy', String(CY));
  cap.setAttribute('r', '11.5');
  cap.setAttribute('class', 'ff-knob-cap');

  const needle = document.createElementNS(ns, 'line');
  needle.setAttribute('class', 'ff-knob-needle');

  svg.append(track, activeArc, cap, needle);
  dial.appendChild(svg);

  const lbl = document.createElement('div');
  lbl.className = 'ff-knob-label';
  lbl.textContent = label;

  const valEl = document.createElement('div');
  valEl.className = 'ff-knob-value';

  let curVal = value;
  let defaultVal = value;

  const render = (v: number) => {
    const span = Math.max(max - min, 1e-9);
    const norm = Math.max(0, Math.min(1, (v - min) / span));
    const endDeg = START_DEG + norm * SWEEP_DEG;
    if (norm < 0.005) {
      activeArc.style.display = 'none';
    } else {
      activeArc.style.display = '';
      activeArc.setAttribute('d', arcPath(START_DEG, endDeg));
    }
    const rad = (endDeg * Math.PI) / 180;
    needle.setAttribute('x1', (CX + Math.cos(rad) * 3.5).toFixed(2));
    needle.setAttribute('y1', (CY + Math.sin(rad) * 3.5).toFixed(2));
    needle.setAttribute('x2', (CX + Math.cos(rad) * 10.5).toFixed(2));
    needle.setAttribute('y2', (CY + Math.sin(rad) * 10.5).toFixed(2));
    const formatted = format(v);
    valEl.textContent = formatted;
    dial.setAttribute('aria-valuenow', String(v));
    dial.setAttribute('aria-valuetext', formatted);
  };
  render(curVal);

  const commit = (next: number, fireChange: boolean) => {
    const snapped = Math.round(Math.max(min, Math.min(max, next)) / step) * step;
    curVal = Math.max(min, Math.min(max, Number(snapped.toFixed(6))));
    render(curVal);
    onInput(curVal);
    if (fireChange && onChange) onChange(curVal);
  };

  dial.addEventListener('keydown', (ev) => {
    const coarseMult = ev.shiftKey ? 10 : 1;
    let handled = true;
    let next = curVal;
    if (ev.key === 'ArrowUp' || ev.key === 'ArrowRight') next = curVal + step * coarseMult;
    else if (ev.key === 'ArrowDown' || ev.key === 'ArrowLeft') next = curVal - step * coarseMult;
    else if (ev.key === 'PageUp') next = curVal + step * 10;
    else if (ev.key === 'PageDown') next = curVal - step * 10;
    else if (ev.key === 'Home') next = min;
    else if (ev.key === 'End') next = max;
    else handled = false;
    if (!handled) return;
    ev.preventDefault();
    opts?.onGestureStart?.();
    commit(next, true);
    opts?.onGestureEnd?.();
  });

  valEl.addEventListener('click', () => {
    if (valEl.querySelector('input')) return;
    const input = document.createElement('input');
    input.type = 'number';
    input.className = 'ff-knob-input';
    input.step = 'any';
    input.value = String(curVal);
    valEl.textContent = '';
    valEl.appendChild(input);
    input.focus();
    input.select();

    let finished = false;
    const finish = (apply: boolean) => {
      if (finished) return;
      finished = true;
      const parsed = Number(input.value);
      valEl.innerHTML = '';
      if (apply && Number.isFinite(parsed)) {
        opts?.onGestureStart?.();
        commit(parsed, true);
        opts?.onGestureEnd?.();
      } else {
        render(curVal);
      }
    };
    input.addEventListener('keydown', (ev) => {
      if (ev.key === 'Enter') {
        ev.preventDefault();
        finish(true);
      } else if (ev.key === 'Escape') {
        ev.preventDefault();
        finish(false);
      }
    });
    input.addEventListener('blur', () => finish(true));
  });

  let drag: { pointerId: number; startY: number; startVal: number; changed: boolean } | null = null;
  dial.addEventListener('pointerdown', (ev) => {
    ev.preventDefault();
    dial.setPointerCapture(ev.pointerId);
    drag = { pointerId: ev.pointerId, startY: ev.clientY, startVal: curVal, changed: false };
    opts?.onGestureStart?.();
  });
  dial.addEventListener('pointermove', (ev) => {
    if (!drag || drag.pointerId !== ev.pointerId) return;
    const sens = ev.shiftKey ? 520 : 140;
    const delta = ((drag.startY - ev.clientY) / sens) * (max - min);
    drag.changed = true;
    commit(drag.startVal + delta, false);
  });
  const endDrag = (ev: PointerEvent) => {
    if (!drag || drag.pointerId !== ev.pointerId) return;
    const changed = drag.changed;
    drag = null;
    try {
      dial.releasePointerCapture(ev.pointerId);
    } catch {
      /* ignore */
    }
    opts?.onGestureEnd?.();
    if (changed && onChange) onChange(curVal);
  };
  dial.addEventListener('pointerup', endDrag);
  dial.addEventListener('pointercancel', endDrag);
  dial.addEventListener('dblclick', () => commit(defaultVal, true));
  dial.addEventListener(
    'wheel',
    (ev) => {
      ev.preventDefault();
      const mult = ev.shiftKey ? 1 : Math.max(1, Math.round((max - min) / step / 48));
      commit(curVal - Math.sign(ev.deltaY) * step * mult, true);
    },
    { passive: false }
  );

  wrap.append(dial, lbl, valEl);
  return {
    el: wrap,
    setValue: (v: number) => {
      curVal = Math.max(min, Math.min(max, v));
      render(curVal);
    },
    setDefault: (v: number) => {
      defaultVal = v;
    },
    setLabel: (newLabel: string) => {
      lbl.textContent = newLabel;
      dial.setAttribute('aria-label', newLabel);
    },
    setTooltip: (tip: string) => {
      wrap.title = tip;
      lbl.title = tip;
    }
  };
}

async function bootstrap(): Promise<void> {
  let lang: Lang = getInitialLang();
  applyTheme('cyan');

  const urlTrialMode = isTrialMode();
  trackSiteEvent('demo_open');
  let licenseStatus: LicenseStatus | null = null;
  let showVirtualMics = false;
  try {
    const sm = localStorage.getItem('ff-show-mics-v2');
    if (sm === '1') showVirtualMics = true;
  } catch {
    /* ignore */
  }

  const root = document.getElementById('app')!;
  root.innerHTML = `
    <div class="ff-shell" id="ff-shell">
      <header class="ff-topbar">
        <div class="ff-topbar-left">
          <div class="ff-brand" title="Altview Audio - FormantForge">
            ${BRAND_ICON_SVG}
            ${BRAND_WORDMARK_SVG}
          </div>
        </div>

        <div class="ff-topbar-center">
          <div class="ff-inst-nav" id="inst-nav">
            <button class="ff-btn ff-step-btn" id="prev-inst-btn" type="button" title="Previous Instrument">‹</button>
            <div id="wb-capsule-host" style="display:flex; min-width:0; flex:1 1 auto;"></div>
            <select id="library-select" class="ff-library-sr" aria-label="Instrument selector" tabindex="-1" disabled>
              <option value="">Loading...</option>
            </select>
            <button class="ff-btn ff-step-btn" id="next-inst-btn" type="button" title="Next Instrument">›</button>
          </div>
        </div>

        <div class="ff-header-right">
          <button class="ff-btn ff-btn-sm amber" id="trial-badge-btn" type="button" hidden>TRIAL</button>
          <button class="ff-physics-badge" id="physics-mode-badge" type="button" hidden>Physics</button>
          <div class="ff-seg-pill ff-ab-group" id="ab-group" role="group" aria-label="A/B Compare">
            <button class="ff-seg-btn active" id="ab-slot-a" type="button">A</button>
            <button class="ff-seg-btn" id="ab-slot-b" type="button">B</button>
            <button class="ff-seg-btn ff-ab-copy-btn" id="ab-copy-btn" type="button">⧉</button>
          </div>
          <button class="ff-btn ff-btn-circle" id="save-ffinst-btn" type="button" aria-label="Save preset">${iconSvg('save-preset', 14)}</button>
          <button class="ff-btn ff-btn-circle active" id="toggle-right-drawer-btn" type="button" aria-label="Toggle sound panel">${iconSvg('panel-right', 14)}</button>
          <button class="ff-btn ff-btn-sm amber" id="audio-unlock-btn" type="button" hidden>Enable Audio</button>
        </div>
      </header>

      <main class="ff-viewport-stage" id="viewport-stage">
        <div class="ff-splitter ff-splitter-right" id="split-right" aria-hidden="true"></div>
        <button class="ff-edge-tab ff-edge-tab-right" id="edge-tab-right" type="button" aria-label="Toggle sound panel">›</button>

        <div class="ff-hud-overlay" id="hud-overlay">
          <div class="ff-hud-title" id="hud-preset-name">Bronze Cathedral Bell</div>
          <div class="ff-hud-meta" id="hud-fundamental" hidden></div>
        </div>

        <div class="ff-hud-actions">
          <div class="ff-solve-banner" id="solve-banner">Solving FEM...</div>
          <button class="ff-btn ff-btn-circle" id="showcase-btn" type="button" aria-label="Showcase"></button>
          <button class="ff-btn ff-btn-circle" id="help-btn" type="button" aria-label="Tutorials">?</button>
          <button class="ff-btn ff-btn-circle" id="settings-btn" type="button" aria-label="Settings"></button>
        </div>
        <div class="ff-viewport-dock" id="viewport-dock" aria-label="Viewport tools">
          <div class="ff-vp-group" role="group" aria-label="Render mode">
            <button class="ff-vp-pill ff-vp-icon-pill active" id="vp-vis-material" type="button">${iconSvg('vis-pbr', 17)}</button>
            <button class="ff-vp-pill ff-vp-icon-pill" id="vp-vis-heatmap" type="button">${iconSvg('vis-phase', 17)}</button>
            <button class="ff-vp-pill ff-vp-icon-pill" id="vp-vis-chladni" type="button">${iconSvg('vis-chladni', 17)}</button>
            <button class="ff-vp-pill ff-vp-icon-pill" id="vp-vis-xray" type="button">${iconSvg('vis-wire', 17)}</button>
          </div>
          <span class="ff-vp-sep" aria-hidden="true"></span>
          <div class="ff-vp-group" role="group" aria-label="Camera presets">
            <button class="ff-vp-pill ff-vp-icon-pill" id="vp-cam-iso" type="button">${iconSvg('cam-iso', 17)}</button>
            <button class="ff-vp-pill ff-vp-icon-pill" id="vp-cam-top" type="button">${iconSvg('cam-top', 17)}</button>
            <button class="ff-vp-pill ff-vp-icon-pill" id="vp-cam-side" type="button">${iconSvg('cam-side', 17)}</button>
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
          <button type="button" class="ff-footer-brand-btn" id="footer-brand">Altview Audio · v${APP_VERSION}</button>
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
              <option value="860x580">860×580</option>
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
              <button class="ff-btn ff-btn-sm" id="modal-back-btn" type="button" hidden>← Back</button>
              <span class="ff-modal-title" id="modal-title">Modal</span>
            </div>
            <button class="ff-btn ff-btn-circle" id="modal-close-btn" type="button" aria-label="Close">${iconSvg('close', 14)}</button>
          </div>
          <div class="ff-modal-body" id="modal-body"></div>
          <div class="ff-modal-actions" id="modal-actions" hidden></div>
        </div>
      </div>
      <div class="ff-toast" id="ff-toast" role="status" aria-live="polite" hidden></div>
    </div>
  `;

  const shellEl = document.getElementById('ff-shell')!;
  const toastEl = document.getElementById('ff-toast')!;
  let toastHideTimer: number | null = null;
  let toastRemoveTimer: number | null = null;
  const showToast = (message: string, tone: 'info' | 'error' = 'info', durationMs = 2800) => {
    if (toastHideTimer !== null) window.clearTimeout(toastHideTimer);
    if (toastRemoveTimer !== null) window.clearTimeout(toastRemoveTimer);
    toastEl.textContent = message;
    toastEl.classList.toggle('error', tone === 'error');
    toastEl.hidden = false;
    window.requestAnimationFrame(() => toastEl.classList.add('visible'));
    toastHideTimer = window.setTimeout(() => {
      toastEl.classList.remove('visible');
      toastRemoveTimer = window.setTimeout(() => {
        toastEl.hidden = true;
      }, 180);
    }, durationMs);
  };
  const viewportEl = document.getElementById('viewport-stage')!;
  const rightDrawer = document.getElementById('right-drawer')!;
  const solveBanner = document.getElementById('solve-banner')!;
  const hudOverlay = document.getElementById('hud-overlay')!;
  const hudName = document.getElementById('hud-preset-name')!;
  const hudFundamental = document.getElementById('hud-fundamental')!;
  const peakLabel = document.getElementById('peak-db-label')!;
  const audioBtn = document.getElementById('audio-unlock-btn')!;
  const saveBtn = document.getElementById('save-ffinst-btn')!;
  const toggleRightBtn = document.getElementById('toggle-right-drawer-btn')!;
  const physicsBadgeBtn = document.getElementById('physics-mode-badge') as HTMLButtonElement;
  const abSlotABtn = document.getElementById('ab-slot-a') as HTMLButtonElement;
  const abSlotBBtn = document.getElementById('ab-slot-b') as HTMLButtonElement;
  const abCopyBtn = document.getElementById('ab-copy-btn') as HTMLButtonElement;
  const prevInstBtn = document.getElementById('prev-inst-btn')!;
  const nextInstBtn = document.getElementById('next-inst-btn')!;
  const auditionBtn = document.getElementById('audition-btn')!;
  const showcaseBtn = document.getElementById('showcase-btn')!;
  const showcaseExitBtn = document.getElementById('showcase-exit-btn')!;
  const trialBadgeBtn = document.getElementById('trial-badge-btn')!;
  const helpBtn = document.getElementById('help-btn')!;
  const settingsBtn = document.getElementById('settings-btn')!;
  const wbCapsuleHost = document.getElementById('wb-capsule-host')!;
  const footerBrandBtn = document.getElementById('footer-brand')!;
  const librarySel = document.getElementById('library-select') as HTMLSelectElement;
  const uiScaleSel = document.getElementById('ui-scale-select') as HTMLSelectElement;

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

  const syncMicVisibility = (visible: boolean) => {
    showVirtualMics = visible;
    viewport.setShowMics(visible);
    try {
      localStorage.setItem('ff-show-mics-v2', visible ? '1' : '0');
    } catch {
      /* ignore */
    }
  };
  syncMicVisibility(showVirtualMics);

  (Object.keys(vpCamBtns) as CameraPreset[]).forEach((preset) => {
    vpCamBtns[preset].addEventListener('click', () => {
      viewport.setCameraPreset(preset);
    });
  });
  const syncActiveCamPreset = (preset: CameraPreset | null) => {
    (Object.keys(vpCamBtns) as CameraPreset[]).forEach((k) => {
      vpCamBtns[k].classList.toggle('active', k === preset);
    });
  };
  viewport.onCameraPresetChange?.((preset) => syncActiveCamPreset(preset));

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

  const tutorialModal = new TutorialModalController();
  let activeModalKind: 'settings' | 'help' | 'save' | 'trial' | null = null;
  let modalBackHandler: (() => void) | null = null;
  const closeModal = () => {
    tutorialModal.stopAnim();
    activeModalKind = null;
    modalBackHandler = null;
    modalBackBtn.hidden = true;
    modalBackdrop.hidden = true;
    modalBody.innerHTML = '';
    modalActions.innerHTML = '';
    modalActions.hidden = true;
  };
  modalBackBtn.addEventListener('click', () => {
    if (modalBackHandler) modalBackHandler();
    else closeModal();
  });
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

  // Right edge slide handle & draggable splitter (single-drawer 2-column stage)
  const edgeRightBtn = document.getElementById('edge-tab-right')!;
  const splitRightEl = document.getElementById('split-right')!;

  const DEFAULT_RIGHT_W = 276;
  const clampRightW = (w: number) => Math.max(220, Math.min(440, Math.round(w)));
  let rightPanelW = DEFAULT_RIGHT_W;
  try {
    const sr = Number(localStorage.getItem('ff-right-w'));
    if (Number.isFinite(sr) && sr >= 220) rightPanelW = clampRightW(sr);
  } catch {
    /* ignore */
  }
  const applyDrawerWidths = (rw: number) => {
    rightPanelW = clampRightW(rw);
    const scale = parseFloat(uiScaleSel.value) || 1;
    const scaledRight = Math.round(rightPanelW * scale);
    const shellW = shellEl.clientWidth;
    const minStageW = 400;
    const rightShowing = !shellEl.classList.contains('hide-right') && !shellEl.classList.contains('is-compact');
    let outRight = scaledRight;
    if (shellW > 0 && rightShowing && scaledRight > Math.max(0, shellW - minStageW)) {
      outRight = Math.max(185, Math.floor(Math.max(0, shellW - minStageW)));
    }
    shellEl.style.setProperty('--right-drawer-w', `${outRight}px`);
  };
  applyDrawerWidths(rightPanelW);
  let drawerResizeTimer: number | null = null;
  window.addEventListener('resize', () => {
    if (drawerResizeTimer !== null) window.clearTimeout(drawerResizeTimer);
    drawerResizeTimer = window.setTimeout(() => applyDrawerWidths(rightPanelW), 40);
  });

  {
    let drag: { pointerId: number; startX: number; startW: number } | null = null;
    splitRightEl.addEventListener('pointerdown', (ev) => {
      if (shellEl.classList.contains('is-compact')) return;
      ev.preventDefault();
      splitRightEl.setPointerCapture(ev.pointerId);
      shellEl.classList.add('is-resizing');
      drag = { pointerId: ev.pointerId, startX: ev.clientX, startW: rightPanelW };
    });
    splitRightEl.addEventListener('pointermove', (ev) => {
      if (!drag || drag.pointerId !== ev.pointerId) return;
      const dx = ev.clientX - drag.startX;
      applyDrawerWidths(drag.startW - dx);
    });
    const endDrag = (ev: PointerEvent) => {
      if (!drag || drag.pointerId !== ev.pointerId) return;
      drag = null;
      shellEl.classList.remove('is-resizing');
      try {
        splitRightEl.releasePointerCapture(ev.pointerId);
      } catch {
        /* ignore */
      }
      try {
        localStorage.setItem('ff-right-w', String(rightPanelW));
      } catch {
        /* ignore */
      }
      window.dispatchEvent(new Event('resize'));
    };
    splitRightEl.addEventListener('pointerup', endDrag);
    splitRightEl.addEventListener('pointercancel', endDrag);
    splitRightEl.addEventListener('dblclick', () => {
      applyDrawerWidths(DEFAULT_RIGHT_W);
      try {
        localStorage.setItem('ff-right-w', String(rightPanelW));
      } catch {
        /* ignore */
      }
      window.dispatchEvent(new Event('resize'));
    });
  }

  let workspaceMode: 'studio' | 'workshop' = 'studio';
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
    Array.from(rightDrawer.children).forEach((el) => {
      const htmlEl = el as HTMLElement;
      if (htmlEl === workshopPanel.rightRoot) htmlEl.hidden = !isWs;
      else htmlEl.hidden = isWs;
    });
    workshopPanel.hudBar.hidden = !isWs;
    shellEl.classList.toggle('workshop-mode', isWs);
  };

  const syncDrawerButtons = () => {
    const rightHidden = shellEl.classList.contains('hide-right');
    edgeRightBtn.textContent = rightHidden ? '‹' : '›';
    toggleRightBtn.classList.toggle('active', !rightHidden);
    toggleRightBtn.setAttribute('aria-pressed', String(!rightHidden));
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
  let onExitWorkshop: () => void = () => {};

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
  rightDrawer.appendChild(workshopPanel.rightRoot);
  viewportEl.appendChild(workshopPanel.hudBar);

  // Compact (phone) layout: right drawer becomes a slide-over sheet above the 3D stage.
  const compactMql = window.matchMedia('(max-width: 760px), (max-height: 500px)');
  const isCompact = () => shellEl.classList.contains('is-compact');
  const rightOpen = () => !shellEl.classList.contains('hide-right');
  const openRight = () => {
    shellEl.classList.remove('hide-right');
  };
  const closeSheets = () => {
    shellEl.classList.add('hide-right');
    syncDrawerButtons();
  };

  const toggleRightDrawer = () => {
    if (rightOpen()) shellEl.classList.add('hide-right');
    else openRight();
    syncDrawerButtons();
    applyDrawerWidths(rightPanelW);
    window.dispatchEvent(new Event('resize'));
  };
  edgeRightBtn.addEventListener('click', toggleRightDrawer);
  toggleRightBtn.addEventListener('click', toggleRightDrawer);

  // Tapping the dimmed stage behind an open sheet closes it instead of striking the instrument.
  viewportEl.addEventListener(
    'pointerdown',
    (ev) => {
      if (!isCompact() || !rightOpen()) return;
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
    shellEl.classList.toggle('hide-right', compact);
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
  let unifiedCatalog: UnifiedInstrumentEntry[] = [];
  let selectedInstrumentKey = 'bronze-cathedral-bell';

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

  const formatFundamentalMeta = (bundle: SolvedMeshBundle): string => {
    const femCount = Math.min(bundle.femModeCount || bundle.modeFreqs.length, bundle.modeFreqs.length);
    let f0 = 0;
    for (let i = 0; i < femCount; i++) {
      const f = bundle.modeFreqs[i];
      if (Number.isFinite(f) && f >= 22 && (f0 === 0 || f < f0)) f0 = f;
    }
    if (f0 < 22 && Number.isFinite(bundle.meanFreqHz) && bundle.meanFreqHz >= 22) {
      f0 = bundle.meanFreqHz;
    }
    if (f0 < 22) return '';
    const midiFloat = 69 + 12 * Math.log2(f0 / 440);
    const midiNearest = Math.round(midiFloat);
    const cents = Math.round((midiFloat - midiNearest) * 100);
    const noteNames = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
    const noteName = `${noteNames[((midiNearest % 12) + 12) % 12]}${Math.floor(midiNearest / 12) - 1}`;
    const centStr = cents === 0 ? '0¢' : (cents > 0 ? `+${cents}¢` : `${cents}¢`);
    return `f₀ ${f0.toFixed(1)} Hz · ${noteName} ${centStr}`;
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
      console.warn('FEM solve error:', bundle.error);
      showToast(`${t('toastSolveError', lang)}: ${bundle.error}`, 'error', 3600);
      return;
    }
    lastAppliedBundle = bundle;
    viewport.setMeshBundle(bundle, {
      thicknessM: activeSpec.thicknessM,
      ribHeightM: activeSpec.ribHeightM,
      bodyType: activeSpec.bodyType,
      boundary: activeSpec.boundary
    });
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);
    spectrum.setGhostFrequencies(workspaceMode === 'workshop' ? lastCommittedFreqs : null);
    spectrum.setModeFrequencies(bundle.modeFreqs);
    activeSpec.presetName = label;
    hudName.textContent = getLocalizedPresetName(selectedInstrumentKey, label, lang);
    const f0Meta = formatFundamentalMeta(bundle);
    hudFundamental.textContent = f0Meta;
    hudFundamental.hidden = !f0Meta;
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
      try {
        const bundle = customMeshCache
          ? await bridge.solveCustomMesh(customMeshCache.bytes, customMeshCache.filename, activeSpec)
          : await bridge.solveSpec(activeSpec);
        if (seq !== femSolveSeq) return;
        applySolvedBundle(bundle, label || hudName.textContent || 'Custom Acoustic Assembly');
      } catch (err) {
        if (seq === femSolveSeq) {
          const msg = err instanceof Error ? err.message : String(err);
          console.error('FEM solve threw:', err);
          showToast(`${t('toastSolveError', lang)}: ${msg}`, 'error', 3600);
        }
      } finally {
        if (seq === femSolveSeq) {
          solveBanner.classList.remove('visible');
        }
      }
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
  uiScaleSel.addEventListener('change', () => {
    document.documentElement.style.setProperty('--ui-scale', uiScaleSel.value);
    applyDrawerWidths(rightPanelW);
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

  const initPreset = presets[1] ?? presets[0];
  activeSpec = { ...initPreset.spec };
  activeSynth = { ...initPreset.synth };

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

  const makeAccordionSection = (parent: HTMLElement, title: string, collapsed = false, badgeText?: string) => {
    const head = document.createElement('button');
    head.type = 'button';
    head.className = `ff-section-head${collapsed ? ' collapsed' : ''}`;
    head.setAttribute('aria-expanded', collapsed ? 'false' : 'true');
    const titleWrap = document.createElement('span');
    titleWrap.className = 'ff-section-title-wrap';
    const labelSpan = document.createElement('span');
    labelSpan.textContent = title;
    const badgeSpan = document.createElement('span');
    badgeSpan.className = 'ff-section-badge';
    if (badgeText) badgeSpan.textContent = badgeText;
    else badgeSpan.hidden = true;
    titleWrap.append(labelSpan, badgeSpan);
    const chev = document.createElement('span');
    chev.className = 'ff-section-chev';
    chev.textContent = '▾';
    head.append(titleWrap, chev);

    const body = document.createElement('div');
    body.className = `ff-section-body${collapsed ? ' collapsed' : ''}`;
    const setOpen = (open: boolean) => {
      head.classList.toggle('collapsed', !open);
      body.classList.toggle('collapsed', !open);
      head.setAttribute('aria-expanded', open ? 'true' : 'false');
    };
    head.addEventListener('click', () => {
      setOpen(head.classList.contains('collapsed'));
    });
    parent.append(head, body);
    return {
      head,
      body,
      setTitle: (s: string) => {
        labelSpan.textContent = s;
      },
      setBadge: (text: string, on: boolean) => {
        badgeSpan.hidden = !text;
        badgeSpan.textContent = text;
        badgeSpan.classList.toggle('on', on);
      },
      setOpen
    };
  };

  // Workbench Popover host & deferred handlers (avoids TDZ while mounting dimension/material controls)
  let handleSelectShape: (bodyTypeVal: number) => void = () => {};
  let handleSelectMaterial: (matId: number) => void = () => {};
  let handleSelectPresetKey: (key: string) => void = () => {};
  let handleImportMeshClick: () => void = () => {};

  const presetBrowser = new PresetBrowser(wbCapsuleHost, document.body, {
    onSelect: (key) => handleSelectPresetKey(key),
    onSelectShape: (bt) => handleSelectShape(bt),
    onSelectMaterial: (mid) => handleSelectMaterial(mid),
    onImportMesh: () => handleImportMeshClick()
  });
  presetBrowser.setShapeOptions(BODY_TYPES);
  presetBrowser.setMaterialOptions(
    MATERIALS.map((m) => ({
      value: m.value,
      labelEn: m.labelEn,
      labelJa: m.labelJa,
      descEn: m.descEn,
      descJa: m.descJa,
      swatch: getMaterialSwatchColor(m.value),
      group: m.group,
      speedMs: Math.sqrt((m.E * 1e9) / Math.max(m.rho, 1))
    }))
  );

  const getBodyShapeLabel = (bodyTypeVal: number): string => {
    const found = BODY_TYPES.find((b) => b.value === bodyTypeVal);
    const hiddenFound = HIDDEN_BODY_TYPES[bodyTypeVal];
    if (found) return lang === 'ja' ? found.labelJa : found.labelEn;
    if (hiddenFound) return lang === 'ja' ? hiddenFound.labelJa : hiddenFound.labelEn;
    return lang === 'ja' ? 'カスタム物体' : 'Custom Object';
  };

  const buildCustomTitle = (): string => {
    const shapeLabel = customMeshCache ? customMeshCache.filename : getBodyShapeLabel(activeSpec.bodyType);
    const mat = MATERIALS.find((m) => m.value === activeSpec.materialId);
    const matRaw = mat ? (lang === 'ja' ? mat.labelJa : mat.labelEn) : '';
    const matShort = matRaw.replace(/\s*\([^)]*\)\s*/g, '').trim();
    return matShort ? `${matShort} (${shapeLabel})` : shapeLabel;
  };

  handleSelectShape = (v: number) => {
    customMeshCache = null;
    if (v !== 10) delete activeSpec.lathe;
    if (v !== 9) delete activeSpec.outline;
    activeSpec.bodyType = v;

    // Reset virtual strings OFF whenever switching object shape so the 3D body is heard directly.
    activeSpec.stringsEnabled = false;
    activeSynth.stringMix = 0.0;

    if (v === 1) {
      activeSpec.boundary = 4;
      activeSpec.lengthM = 0.26;
      activeSpec.widthM = 0.28;
      activeSpec.thicknessM = 0.008;
      activeSpec.archHeightM = 0.0;
      activeSpec.undercutDepth = 0.35;
      activeSpec.waistCurve = 0.35;
      activeSpec.cavityEnabled = true;
      activeSpec.soundholeRadiusM = 0.08;
      activeSpec.ribCount = 0;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.65;
    } else if (v === 2) {
      activeSpec.boundary = 3;
      activeSpec.lengthM = 0.34;
      activeSpec.widthM = 0.058;
      activeSpec.thicknessM = 0.018;
      activeSpec.archHeightM = 0.0;
      activeSpec.undercutDepth = 0.45;
      activeSpec.cavityEnabled = false;
      activeSpec.ribCount = 0;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.80;
    } else if (v === 3) {
      activeSpec.boundary = 2;
      activeSpec.lengthM = 0.38;
      activeSpec.widthM = 0.30;
      activeSpec.thicknessM = 0.005;
      activeSpec.archHeightM = 0.004;
      activeSpec.waistCurve = 0.0;
      activeSpec.cavityEnabled = false;
      activeSpec.ribCount = 0;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.80;
    } else if (v === 4) {
      activeSpec.boundary = 0;
      activeSpec.lengthM = 0.46;
      activeSpec.widthM = 0.31;
      activeSpec.thicknessM = 0.008;
      activeSpec.archHeightM = 0.003;
      activeSpec.waistCurve = 0.0;
      activeSpec.cavityEnabled = true;
      activeSpec.soundholeRadiusM = 0.055;
      activeSpec.ribCount = 2;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.85;
    } else if (v === 6) {
      activeSpec.boundary = 2;
      activeSpec.lengthM = 0.56;
      activeSpec.widthM = 0.036;
      activeSpec.thicknessM = 0.003;
      activeSpec.cavityEnabled = true;
      activeSpec.soundholeRadiusM = 0.014;
      activeSpec.ribCount = 0;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.72;
    } else if (v === 7) {
      activeSpec.boundary = 0;
      activeSpec.lengthM = 0.50;
      activeSpec.widthM = 0.40;
      activeSpec.thicknessM = 0.0035;
      activeSpec.archHeightM = 0.004;
      activeSpec.waistCurve = 0.68;
      activeSpec.cavityEnabled = true;
      activeSpec.soundholeRadiusM = 0.050;
      activeSpec.stringCount = 6;
      activeSpec.bridgeU = 0.30;
      activeSpec.bridgeV = 0.50;
      activeSpec.ribCount = 5;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.78;
    } else if (v === 8) {
      activeSpec.boundary = 0;
      activeSpec.lengthM = 0.36;
      activeSpec.widthM = 0.21;
      activeSpec.thicknessM = 0.003;
      activeSpec.archHeightM = 0.015;
      activeSpec.waistCurve = 0.72;
      activeSpec.cavityEnabled = true;
      activeSpec.soundholeRadiusM = 0.024;
      activeSpec.stringCount = 4;
      activeSpec.bridgeU = 0.48;
      activeSpec.bridgeV = 0.50;
      activeSpec.ribCount = 2;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.75;
    } else if (v === 0) {
      activeSpec.boundary = 0;
      activeSpec.lengthM = 1.24;
      activeSpec.widthM = 0.96;
      activeSpec.thicknessM = 0.0085;
      activeSpec.archHeightM = 0.016;
      activeSpec.waistCurve = 0.56;
      activeSpec.cavityEnabled = false;
      activeSpec.stringCount = 24;
      activeSpec.bridgeU = 0.58;
      activeSpec.bridgeV = 0.46;
      activeSynth.excitation = 0;
      activeSynth.dampingScale = 0.78;
    }

    bridge.applyAllParams(activeSynth);
    selectedInstrumentKey = '';
    const nextTitle = buildCustomTitle();
    activeSpec.presetName = nextTitle;
    renderInstrumentOptions();
    syncAllControls();
    triggerFemSolve(nextTitle);
  };

  const bcSel = makeSelect(t('lblBoundary', lang), [], activeSpec.boundary, (v) => {
    activeSpec.boundary = v;
    viewport.setBoundary(v);
    triggerFemSolve();
  });
  const syncBoundaryOptionsForBody = () => {
    const allowed = getAllowedBoundariesForBody(activeSpec.bodyType, activeSpec.lengthM, activeSpec.widthM, lang);
    bcSel.select.innerHTML = '';
    for (const optDef of allowed) {
      const opt = document.createElement('option');
      opt.value = String(optDef.value);
      opt.textContent = optDef.label;
      bcSel.select.appendChild(opt);
    }
    const chosen = allowed.some((a) => a.value === activeSpec.boundary) ? activeSpec.boundary : allowed[0].value;
    activeSpec.boundary = chosen;
    bcSel.select.value = String(chosen);
  };
  syncBoundaryOptionsForBody();

  const lengthCtl = createSliderField(t('lblLength', lang), 0.14, 1.8, 0.01, activeSpec.lengthM, (v) => `${v.toFixed(2)} m`, (v) => {
    activeSpec.lengthM = v;
    syncBoundaryOptionsForBody();
  }, () => triggerFemSolve());
  const widthCtl = createSliderField(t('lblWidth', lang), 0.05, 1.4, 0.01, activeSpec.widthM, (v) => `${v.toFixed(2)} m`, (v) => {
    activeSpec.widthM = v;
    syncBoundaryOptionsForBody();
  }, () => triggerFemSolve());
  const thickCtl = createSliderField(t('lblThickness', lang), 0.003, 0.05, 0.0005, activeSpec.thicknessM, (v) => `${(v * 1000).toFixed(1)} mm`, (v) => {
    activeSpec.thicknessM = v;
  }, () => triggerFemSolve());
  const isShellArchBody = (bt: number) => bt === 0 || bt === 3 || bt === 7 || bt === 8 || bt === 9;
  const archCtl = createSliderField(t('lblArch', lang), 0.0, 0.72, 0.01, activeSpec.archHeightM, (v) => v.toFixed(2), (v) => {
    if (isShellArchBody(activeSpec.bodyType)) {
      activeSpec.archHeightM = v * 0.05;
    } else {
      activeSpec.undercutDepth = v;
    }
  }, () => triggerFemSolve());
  const waistCtl = createSliderField(t('lblWaist', lang), 0.0, 1.0, 0.02, activeSpec.waistCurve ?? 0.56, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSpec.waistCurve = v;
  }, () => triggerFemSolve());
  const taperCtl = createSliderField(t('lblTaper', lang), 0.4, 1.1, 0.02, activeSpec.edgeTaperRatio ?? 1.0, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSpec.edgeTaperRatio = v;
  }, () => triggerFemSolve());
  const ribCountCtl = createSliderField(t('lblRibs', lang), 0, 10, 1, activeSpec.ribCount, (v) => `${Math.round(v)}`, (v) => {
    activeSpec.ribCount = Math.round(v);
    ribStiffCtl.setDisabled(activeSpec.ribCount <= 0);
  }, () => triggerFemSolve());
  const ribStiffCtl = createSliderField(t('lblRibStiff', lang), 0.2, 3.0, 0.05, activeSpec.ribStiffnessScale, (v) => `${v.toFixed(2)}x`, (v) => {
    activeSpec.ribStiffnessScale = v;
  }, () => triggerFemSolve());

  const syncGeometryControlsForBodyType = (bodyType: number) => {
    const isRevolved = bodyType === 1 || bodyType === 10;
    const isBar = bodyType === 2;
    const isTube = bodyType === 6;
    const isCustomMesh = bodyType === 5;
    const supportsRibs = bodyType === 0 || bodyType === 3 || bodyType === 4 || bodyType === 7 || bodyType === 8 || bodyType === 9;
    const supportsWaist = bodyType === 0 || bodyType === 1 || bodyType === 7 || bodyType === 8 || bodyType === 9 || bodyType === 10;
    const supportsTaper = !isBar && !isTube && !isCustomMesh;
    const supportsArch = !isTube && !isCustomMesh;

    ribCountCtl.el.hidden = !supportsRibs;
    ribStiffCtl.el.hidden = !supportsRibs;
    ribStiffCtl.setDisabled(activeSpec.ribCount <= 0);
    waistCtl.el.hidden = !supportsWaist;
    taperCtl.el.hidden = !supportsTaper;
    archCtl.el.hidden = !supportsArch;

    if (isRevolved) {
      lengthCtl.setLabel(t('lblHeight', lang));
      widthCtl.setLabel(t('lblRimDiameter', lang));
      thickCtl.setLabel(t('lblWallThickness', lang));
      archCtl.setLabel(t('lblCrownProfile', lang));
      waistCtl.setLabel(t('lblFlareCurve', lang));
      taperCtl.setLabel(t('lblLipTaper', lang));
    } else if (isBar) {
      lengthCtl.setLabel(t('lblBarLength', lang));
      widthCtl.setLabel(t('lblBarWidth', lang));
      thickCtl.setLabel(t('lblThickness', lang));
      archCtl.setLabel(t('lblUndercutDepth', lang));
    } else if (isTube) {
      lengthCtl.setLabel(t('lblTubeLength', lang));
      widthCtl.setLabel(t('lblOuterDiameter', lang));
      thickCtl.setLabel(t('lblWallThickness', lang));
    } else {
      lengthCtl.setLabel(t('lblLength', lang));
      widthCtl.setLabel(t('lblWidth', lang));
      thickCtl.setLabel(t('lblThickness', lang));
      archCtl.setLabel(t('lblArch', lang));
      waistCtl.setLabel(t('lblWaist', lang));
      taperCtl.setLabel(t('lblTaper', lang));
    }
    syncBoundaryOptionsForBody();
  };

  const cavityToggle = makeToggle(t('lblHelmholtz', lang), activeSpec.cavityEnabled, (b) => {
    activeSpec.cavityEnabled = b;
    triggerFemSolve();
  });

  const physicsPill = document.createElement('div');
  physicsPill.className = 'ff-physics-pill';
  const updatePhysicsPill = () => {
    const ePa = activeSpec.youngsModulusGPa * 1e9;
    const rho = Math.max(activeSpec.densityKgM3, 1);
    const c = Math.sqrt(ePa / rho);
    const zMRayl = (rho * c) / 1e6;
    physicsPill.innerHTML = `<span class="ff-math">c</span> = ${Math.round(c)} m/s  |  <span class="ff-math">Z</span> = ${zMRayl.toFixed(1)} MRayl`;
  };

  handleSelectMaterial = (v: number) => {
    const m = MATERIALS.find((x) => x.value === v);
    activeSpec.materialId = v;
    presetBrowser.setCurrentSpecMeta(activeSpec.bodyType, activeSpec.materialId);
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
    if (!selectedInstrumentKey) {
      const nextTitle = buildCustomTitle();
      activeSpec.presetName = nextTitle;
      triggerFemSolve(nextTitle);
    } else {
      triggerFemSolve();
    }
  };
  const youngsCtl = createSliderField(t('lblYoungs', lang), 0.02, 1150.0, 0.1, activeSpec.youngsModulusGPa, (v) => `${v < 1 ? v.toFixed(2) : v.toFixed(1)} GPa`, (v) => {
    activeSpec.youngsModulusGPa = v;
    updatePhysicsPill();
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].youngs });
  const densityCtl = createSliderField(t('lblDensity', lang), 80.0, 22000.0, 10.0, activeSpec.densityKgM3, (v) => `${Math.round(v)} kg/m³`, (v) => {
    activeSpec.densityKgM3 = v;
    updatePhysicsPill();
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].density });
  const poissonCtl = createSliderField(t('lblPoisson', lang), -0.45, 0.48, 0.01, activeSpec.poissonRatio ?? 0.33, (v) => v.toFixed(2), (v) => {
    activeSpec.poissonRatio = v;
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].poisson });
  const anisoCtl = createSliderField(t('lblAniso', lang), 0.03, 1.0, 0.01, activeSpec.anisotropyRatio, (v) => v.toFixed(2), (v) => {
    activeSpec.anisotropyRatio = v;
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].aniso });
  const lossCtl = createSliderField(t('lblLoss', lang), 0.05, 16.0, 0.04, activeSpec.rayleighAlpha ?? 0.8, (v) => v.toFixed(2), (v) => {
    activeSpec.rayleighAlpha = v;
  }, () => triggerFemSolve(), { labelHtml: true, tooltip: TIP_DICT[lang].loss });

  updatePhysicsPill();
  presetBrowser.matPhysicsMountEl.append(physicsPill, youngsCtl.el, densityCtl.el, poissonCtl.el, anisoCtl.el, lossCtl.el);

  // 2D XY Bridge Pad + Strings state (contextual right drawer section + experimental Shape tab toggle)
  const bridgeControlsWrap = document.createElement('div');
  const syncBridgeDimming = () => {
    bridgeControlsWrap.classList.toggle('ff-dimmed', !activeSpec.stringsEnabled);
  };

  let syncStringSectionVisibility = () => {};
  const applyStringsEnabled = (b: boolean) => {
    activeSpec.stringsEnabled = b;
    if (!b) {
      activeSynth.stringMix = 0.0;
      bridge.setParam('stringMix', 0.0);
    } else if ((activeSynth.stringMix ?? 0) <= 0.05) {
      activeSynth.stringMix = 0.78;
      bridge.setParam('stringMix', 0.78);
    }
    stringNetToggle.cb.checked = b;
    addStringsToggle.cb.checked = b;
    strMixCtl.setValue(activeSynth.stringMix);
    syncStringSectionVisibility();
    syncBridgeDimming();
    syncExciterAvailability();
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, b);
    triggerFemSolve();
  };

  const stringNetToggle = makeToggle(t('lblStringBridge', lang), activeSpec.stringsEnabled, applyStringsEnabled);
  const addStringsToggle = makeToggle(t('wbAddStrings', lang), activeSpec.stringsEnabled, applyStringsEnabled);

  presetBrowser.dimMountEl.append(
    bcSel.field,
    lengthCtl.el,
    widthCtl.el,
    thickCtl.el,
    archCtl.el,
    waistCtl.el,
    taperCtl.el,
    ribCountCtl.el,
    ribStiffCtl.el,
    cavityToggle.el
  );
  syncGeometryControlsForBodyType(activeSpec.bodyType);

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
    xyVal.textContent = `U ${u.toFixed(2)} / V ${v.toFixed(2)}`;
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

  bridgeControlsWrap.append(xyField, bridgeEditToggle.el, strMatSel.field, strCountCtl.el, strGaugeCtl.el, strTensionCtl.el);

  // Right Drawer: Section 1 — Exciter & Direction (always primary at top)
  const secExc = makeAccordionSection(rightDrawer, t('secExciter', lang));
  secExc.head.classList.add('ff-sec-exciter');
  secExc.body.classList.add('ff-sec-exciter');

  const excRow = document.createElement('div');
  excRow.className = 'ff-segmented-wrap ff-exc-icon-row';
  const excKeys: I18nKey[] = ['excHammer', 'excPluck', 'excBow', 'excAirJet', 'excReed'];
  const excIconNames = ['exc-mallet', 'exc-pick', 'exc-bow', 'exc-wind', 'exc-reed'] as const;
  const excButtons: HTMLButtonElement[] = [];

  const syncExciterVisual = () => {
    viewport.setExciterVisual(
      activeSynth.excitation,
      activeSynth.hammerHardness,
      0,
      activeSynth.strikeU,
      activeSynth.strikeV,
      activeSynth.strikeAngle ?? 12,
      activeSynth.strikeAzimuth ?? 0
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
      const label = t(excKeys[idx], lang);
      b.setAttribute('aria-label', label);
      b.setAttribute('data-tip', ok ? label : `${label} — ${lang === 'ja' ? (compat.reasonJa[idx] || '') : (compat.reasonEn[idx] || '')}`);
    });
    updateExciterLabels();
    syncStringSectionVisibility();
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
    strMixCtl.setLabel(t(isWind ? 'lblBoreCoupling' : 'lblStrCouplingShort', lang));
  };

  excKeys.forEach((k, idx) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = `ff-btn ff-exc-icon-btn${idx === activeSynth.excitation ? ' active' : ''}`;
    btn.innerHTML = iconSvg(excIconNames[idx], 17);
    btn.setAttribute('data-tip', t(k, lang));
    btn.setAttribute('aria-label', t(k, lang));
    btn.addEventListener('click', () => {
      if (btn.disabled) return;
      activeSynth.excitation = idx;
      bridge.setParam('excitation', idx);
      excButtons.forEach((b, bi) => b.classList.toggle('active', bi === idx));
      updateExciterLabels();
      syncStringSectionVisibility();
      syncExciterVisual();
    });
    excButtons.push(btn);
    excRow.appendChild(btn);
  });
  const inlineStringsBox = document.createElement('div');
  inlineStringsBox.className = 'ff-inline-strings ff-sec-strings';
  const inlineStringsHead = document.createElement('div');
  inlineStringsHead.className = 'ff-inline-strings-head';
  const inlineStringsTitle = document.createElement('span');
  inlineStringsTitle.className = 'ff-inline-strings-title';
  inlineStringsTitle.textContent = t('secStringsBridge', lang);
  const inlineStringsBadge = document.createElement('span');
  inlineStringsBadge.className = 'ff-inline-strings-badge';
  inlineStringsHead.append(inlineStringsTitle, inlineStringsBadge);
  inlineStringsBox.appendChild(inlineStringsHead);
  secExc.body.append(excRow, inlineStringsBox);

  // Moved into Settings modal so main right drawer stays focused on performance.
  let syncPhysicsModeUi: () => void = () => {};
  physicsBadgeBtn.addEventListener('click', () => openSettingsModal());
  const physicsModeToggle = makeToggle(t('lblPhysicsMode', lang), Boolean(activeSynth.physicsMode), (b) => {
    activeSynth.physicsMode = b;
    bridge.setParam('physicsMode', b);
    syncPhysicsModeUi();
  });
  physicsModeToggle.el.title = TIP_DICT[lang].physicsMode;

  const pitchToggle = makeToggle(t('lblPitchTrack', lang), activeSynth.pitchTracked, (b) => {
    activeSynth.pitchTracked = b;
    bridge.setParam('pitchTracked', b);
  });

  let handleSamplerToggleChange: (on: boolean) => void = () => {};
  const samplerToggle = makeToggle(t('lblSamplerShort', lang), Math.round(activeSynth.playMode ?? 0) === 2, (on) => {
    handleSamplerToggleChange(on);
  });

  const exciterDirPad = new ExciterDirectionPad({
    azimuthDeg: activeSynth.strikeAzimuth ?? 0,
    tiltDeg: activeSynth.strikeAngle ?? 12,
    onChange: (az, tilt) => {
      activeSynth.strikeAzimuth = az;
      activeSynth.strikeAngle = tilt;
      bridge.setParam('strikeAzimuth', az);
      bridge.setParam('strikeAngle', tilt);
      syncExciterVisual();
    },
    onGestureStart: () => {
      bridge.beginParamGesture?.('strikeAzimuth');
      bridge.beginParamGesture?.('strikeAngle');
    },
    onGestureEnd: () => {
      bridge.endParamGesture?.('strikeAzimuth');
      bridge.endParamGesture?.('strikeAngle');
    }
  });
  viewport.onExciterDirectionChange?.((az, tilt) => {
    activeSynth.strikeAzimuth = az;
    activeSynth.strikeAngle = tilt;
    exciterDirPad.setValue(az, tilt);
    bridge.setParam('strikeAzimuth', az);
    bridge.setParam('strikeAngle', tilt);
    syncExciterVisual();
  });
  viewport.onHoverModeCoupling?.((weights) => {
    spectrum.setHoverCoupling(weights);
  });

  const excTopRow = document.createElement('div');
  excTopRow.className = 'ff-exc-top-row';
  excTopRow.append(pitchToggle.el, samplerToggle.el);

  const paramGestures = (key: keyof SynthParamsJson) => ({
    onGestureStart: () => bridge.beginParamGesture?.(key),
    onGestureEnd: () => bridge.endParamGesture?.(key)
  });

  const hardnessCtl = createKnobField(
    t('lblHardnessHammer', lang),
    0,
    1,
    0.01,
    activeSynth.hammerHardness,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.hammerHardness = v;
      bridge.setParam('hammerHardness', v);
      syncExciterVisual();
    },
    undefined,
    paramGestures('hammerHardness')
  );
  const surfaceTextureCtl = createKnobField(
    t('lblSurfaceTextureShort', lang),
    0,
    1,
    0.01,
    activeSynth.surfaceTexture ?? 0.45,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.surfaceTexture = v;
      bridge.setParam('surfaceTexture', v);
    },
    undefined,
    paramGestures('surfaceTexture')
  );
  const dampingCtl = createKnobField(
    t('lblDampingShort', lang),
    0.15,
    2.8,
    0.01,
    activeSynth.dampingScale,
    (v) => `${v.toFixed(2)}x`,
    (v) => {
      activeSynth.dampingScale = v;
      bridge.setParam('dampingScale', v);
    },
    undefined,
    { tooltip: TIP_DICT[lang].damping, ...paramGestures('dampingScale') }
  );
  const handDampingCtl = createKnobField(
    t('lblHandDampingShort', lang),
    0,
    1,
    0.01,
    activeSynth.handDamping ?? 0,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.handDamping = v;
      bridge.setParam('handDamping', v);
      viewport.setHandDamping(v);
    },
    undefined,
    { tooltip: TIP_DICT[lang].handDamping, ...paramGestures('handDamping') }
  );
  const brightCtl = createKnobField(
    t('lblBrightnessShort', lang),
    0,
    1,
    0.01,
    activeSynth.brightness,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.brightness = v;
      bridge.setParam('brightness', v);
    },
    undefined,
    paramGestures('brightness')
  );

  const rollCtl = createKnobField(t('lblRollShort', lang), 0, 18, 0.1, activeSynth.rollRate ?? 0, (v) => (v <= 0 ? t('rollSingle', lang) : `${v.toFixed(1)} Hz`), (v) => {
    activeSynth.rollRate = v;
    bridge.setParam('rollRate', v);
  }, undefined, paramGestures('rollRate'));

  const excKnobGrid = document.createElement('div');
  excKnobGrid.className = 'ff-knob-grid ff-knob-grid-3';
  excKnobGrid.append(hardnessCtl.el, surfaceTextureCtl.el, brightCtl.el, dampingCtl.el, handDampingCtl.el, rollCtl.el);

  secExc.body.append(excTopRow, excKnobGrid, exciterDirPad.el);

  // Right Drawer: Contextual Strings & Bridge mounted inline under Pluck / Bow exciters
  const strMixCtl = createKnobField(t('lblStrCouplingShort', lang), 0, 1, 0.01, activeSynth.stringMix, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.stringMix = v;
    bridge.setParam('stringMix', v);
  }, undefined, paramGestures('stringMix'));
  const inhumCtl = createKnobField(
    t('lblInharmonicityShort', lang),
    0,
    1,
    0.01,
    activeSynth.inharmonicity ?? 0.25,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.inharmonicity = v;
      bridge.setParam('inharmonicity', v);
    },
    undefined,
    { tooltip: TIP_DICT[lang].inharmonicity, ...paramGestures('inharmonicity') }
  );
  const detuneCtl = createKnobField(t('lblDetuneShort', lang), 0, 1, 0.01, activeSynth.unisonDetune, (v) => `${(v * 6).toFixed(1)} ct`, (v) => {
    activeSynth.unisonDetune = v;
    bridge.setParam('unisonDetune', v);
  }, undefined, paramGestures('unisonDetune'));
  const strKnobGrid = document.createElement('div');
  strKnobGrid.className = 'ff-knob-grid ff-knob-grid-3';
  strKnobGrid.append(strMixCtl.el, inhumCtl.el, detuneCtl.el);

  const strSpecsDetails = document.createElement('details');
  strSpecsDetails.className = 'ff-sub-disclosure';
  const strSpecsSummary = document.createElement('summary');
  strSpecsSummary.textContent = t('lblStringSpecsBridge', lang);
  strSpecsDetails.append(strSpecsSummary, bridgeControlsWrap);

  const strMixWrap = document.createElement('div');
  strMixWrap.append(strKnobGrid, strSpecsDetails);
  inlineStringsBox.append(stringNetToggle.el, strMixWrap);

  syncStringSectionVisibility = () => {
    const exc = Math.round(activeSynth.excitation ?? 0);
    const isStringExciter = exc === 1 || exc === 2;
    const on = Boolean(activeSpec?.stringsEnabled);
    inlineStringsBox.hidden = !isStringExciter;
    addStringsToggle.cb.checked = on;
    inlineStringsBadge.textContent = on ? 'ON' : 'OFF';
    inlineStringsBadge.classList.toggle('on', on);
    strMixWrap.hidden = !on;
  };
  syncStringSectionVisibility();

  // Right Drawer: Section 3 — Radiation, Acoustic Space & Output
  const secRad = makeAccordionSection(rightDrawer, t('secOutput', lang));
  secRad.head.classList.add('ff-sec-space');
  secRad.body.classList.add('ff-sec-space');

  const roomSpacePad = new RoomSpacePad({
    roomType: activeSynth.roomType ?? 2,
    roomSize: activeSynth.roomSize ?? 1.0,
    roomDecay: activeSynth.roomDecay ?? 0.45,
    roomMix: activeSynth.roomMix ?? 0.28,
    onChange: (roomType, roomSize, roomDecay, turnedOnFromOff) => {
      activeSynth.roomType = roomType;
      activeSynth.roomSize = roomSize;
      activeSynth.roomDecay = roomDecay;
      bridge.setParam('roomType', roomType);
      bridge.setParam('roomSize', roomSize);
      bridge.setParam('roomDecay', roomDecay);
      if (turnedOnFromOff && (activeSynth.roomMix ?? 0) < 0.05) {
        activeSynth.roomMix = 0.28;
        roomMixCtl.setValue(0.28);
        bridge.setParam('roomMix', 0.28);
      }
      viewport.setRoomConfig(roomType, roomSize, activeSynth.roomMix ?? 0.28, roomDecay);
    },
    onGestureStart: () => {
      bridge.beginParamGesture?.('roomSize');
      bridge.beginParamGesture?.('roomDecay');
    },
    onGestureEnd: () => {
      bridge.endParamGesture?.('roomSize');
      bridge.endParamGesture?.('roomDecay');
    }
  });

  const roomMixCtl = createKnobField(t('lblRoomMixShort', lang), 0, 1, 0.01, activeSynth.roomMix ?? 0.28, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.roomMix = v;
    bridge.setParam('roomMix', v);
    roomSpacePad.setState(activeSynth.roomType ?? 2, activeSynth.roomSize ?? 1.0, activeSynth.roomDecay ?? 0.45, v);
    viewport.setRoomConfig(activeSynth.roomType ?? 2, activeSynth.roomSize ?? 1.0, v, activeSynth.roomDecay ?? 0.45);
  }, undefined, paramGestures('roomMix'));
  const gainCtl = createKnobField(t('lblMasterShort', lang), 0, 1.4, 0.01, activeSynth.masterGain, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.masterGain = v;
    bridge.setParam('masterGain', v);
  }, undefined, paramGestures('masterGain'));
  const stereoWidthCtl = createKnobField(t('lblStereoWidthShort', lang), 0, 1.5, 0.01, activeSynth.stereoWidth, (v) => `${Math.round(v * 100)}%`, (v) => {
    activeSynth.stereoWidth = v;
    bridge.setParam('stereoWidth', v);
  }, undefined, paramGestures('stereoWidth'));
  const roomKnobGrid = document.createElement('div');
  roomKnobGrid.className = 'ff-knob-grid ff-knob-grid-3';
  roomKnobGrid.append(roomMixCtl.el, stereoWidthCtl.el, gainCtl.el);

  const micOutputTitle = document.createElement('div');
  micOutputTitle.className = 'ff-subhead';
  micOutputTitle.textContent = t('lblMicOutputTitle', lang);

  const nonlinCtl = createKnobField(
    t('lblShimmerShort', lang),
    0,
    1,
    0.01,
    activeSynth.nonlinearity,
    (v) => `${Math.round(v * 100)}%`,
    (v) => {
      activeSynth.nonlinearity = v;
      bridge.setParam('nonlinearity', v);
    },
    undefined,
    { tooltip: TIP_DICT[lang].shimmer, ...paramGestures('nonlinearity') }
  );
  const micDistCtl = createKnobField(
    t('lblMicDistShort', lang),
    0.25,
    3.0,
    0.05,
    activeSpec.micDistanceRatio ?? 1.0,
    (v) => `${v.toFixed(2)}x`,
    (v) => {
      activeSpec.micDistanceRatio = v;
      viewport.setMicConfig(v, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);
    },
    () => triggerFemSolve()
  );
  const micAngCtl = createKnobField(
    t('lblMicAngleShort', lang),
    0,
    90,
    1,
    activeSpec.micAngleDeg ?? 35.0,
    (v) => `${Math.round(v)}°`,
    (v) => {
      activeSpec.micAngleDeg = v;
      viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, v, activeSpec.micHeightRatio ?? 0.75);
    },
    () => triggerFemSolve()
  );

  const radKnobGrid = document.createElement('div');
  radKnobGrid.className = 'ff-knob-grid ff-knob-grid-3';
  radKnobGrid.append(micDistCtl.el, micAngCtl.el, nonlinCtl.el);

  syncPhysicsModeUi = () => {
    const on = Boolean(activeSynth.physicsMode);
    physicsBadgeBtn.hidden = !on;
    physicsBadgeBtn.textContent = t('physicsBadgeLabel', lang);
    physicsBadgeBtn.title = t('physicsBadgeTip', lang);
    [roomSpacePad.el, roomMixCtl.el, brightCtl.el, detuneCtl.el, nonlinCtl.el].forEach((el) => {
      el.classList.toggle('ff-dimmed', on);
    });
  };
  syncPhysicsModeUi();

  secRad.body.append(roomSpacePad.el, roomKnobGrid, micOutputTitle, radKnobGrid);

  // Right Drawer: Section 4 (Bottom Optional) — Forge Sampler [OFF/ON]
  const fmtMidiNote = (n: number): string => {
    const r = Math.round(n);
    const names = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
    return `${names[((r % 12) + 12) % 12]}${Math.floor(r / 12) - 1} (${r})`;
  };

  let lastCapture: { frames: number; sampleRate: number; rootNote: number; durationSec: number } | null = null;
  let captureInFlight = false;

  const samplerSubHead = document.createElement('div');
  samplerSubHead.className = 'ff-section-head ff-sec-sampler ff-sampler-head';
  samplerSubHead.hidden = true;
  const samplerTitleEl = document.createElement('span');
  samplerTitleEl.textContent = t('lblForgeSampler', lang);
  samplerSubHead.append(samplerTitleEl);

  const samplerPanelEl = document.createElement('div');
  samplerPanelEl.className = 'ff-section-body ff-sec-sampler ff-sampler-body';
  samplerPanelEl.hidden = true;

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
    samplerStatusEl.textContent = `${t('samplerCapturedLabel', lang)} / ${fmtMidiNote(lastCapture.rootNote)} / ${lastCapture.durationSec.toFixed(2)}s / ${khz}kHz`;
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
    },
    undefined,
    paramGestures('samplerRoot')
  );
  const samplerAttackCtl = createSliderField(
    t('lblSamplerAttack', lang), 0.001, 0.25, 0.001, activeSynth.samplerAttack ?? 0.004,
    (v) => `${Math.round(v * 1000)} ms`,
    (v) => {
      activeSynth.samplerAttack = v;
      bridge.setParam('samplerAttack', v);
    },
    undefined,
    paramGestures('samplerAttack')
  );
  const samplerReleaseCtl = createSliderField(
    t('lblSamplerRelease', lang), 0.03, 4.0, 0.01, activeSynth.samplerRelease ?? 0.45,
    (v) => (v < 1 ? `${Math.round(v * 1000)} ms` : `${v.toFixed(2)} s`),
    (v) => {
      activeSynth.samplerRelease = v;
      bridge.setParam('samplerRelease', v);
    },
    undefined,
    paramGestures('samplerRelease')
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
    const isSampler = mode === 2;
    samplerToggle.cb.checked = isSampler;
    samplerSubHead.hidden = !isSampler;
    samplerPanelEl.hidden = !isSampler;
    pitchToggle.cb.disabled = isSampler;
    pitchToggle.el.classList.toggle('is-disabled', isSampler);
    updateSamplerStatus();
  };

  handleSamplerToggleChange = (on: boolean) => {
    const nextMode = on ? 2 : 0;
    activeSynth.playMode = nextMode;
    bridge.setParam('playMode', nextMode);
    syncPlayModeUi();
    if (nextMode === 2 && !lastCapture) {
      void runCapture();
    }
  };
  rightDrawer.append(samplerSubHead, samplerPanelEl);

  // Corpus-style 3D Physical Resonator FX section (shown only in FormantForge FX plugin)
  const secFx = makeAccordionSection(rightDrawer, t('secResonatorFx', lang), !isFxPlugin);
  secFx.head.hidden = !isFxPlugin;
  secFx.body.hidden = !isFxPlugin;
  if (isFxPlugin) {
    rightDrawer.prepend(secFx.head, secFx.body);
  }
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
    },
    undefined,
    paramGestures('fxMix')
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
    },
    undefined,
    paramGestures('fxInputGain')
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
    },
    undefined,
    paramGestures('fxInputHpf')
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
      isShellArchBody(activeSpec.bodyType) ? activeSpec.archHeightM / 0.05 : activeSpec.undercutDepth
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
    surfaceTextureCtl.setDefault(activeSynth.surfaceTexture ?? 0.45);
    dampingCtl.setDefault(activeSynth.dampingScale);
    handDampingCtl.setDefault(activeSynth.handDamping ?? 0);
    brightCtl.setDefault(activeSynth.brightness);
    strMixCtl.setDefault(activeSynth.stringMix);
    inhumCtl.setDefault(activeSynth.inharmonicity);
    detuneCtl.setDefault(activeSynth.unisonDetune);
    nonlinCtl.setDefault(activeSynth.nonlinearity);
    stereoWidthCtl.setDefault(activeSynth.stereoWidth);
    roomMixCtl.setDefault(activeSynth.roomMix ?? 0.28);
    rollCtl.setDefault(activeSynth.rollRate ?? 0);
    gainCtl.setDefault(activeSynth.masterGain);
    fxMixCtl.setDefault(activeSynth.fxMix ?? 0.65);
    fxDriveCtl.setDefault(activeSynth.fxInputGain ?? 1.0);
    fxHpfCtl.setDefault(activeSynth.fxInputHpf ?? 60);
  };

  const syncAllControls = () => {
    presetBrowser.setCurrentSpecMeta(activeSpec.bodyType, activeSpec.materialId);
    lengthCtl.setValue(activeSpec.lengthM);
    widthCtl.setValue(activeSpec.widthM);
    thickCtl.setValue(activeSpec.thicknessM);
    archCtl.setValue(
      isShellArchBody(activeSpec.bodyType) ? activeSpec.archHeightM / 0.05 : activeSpec.undercutDepth
    );
    workshopPanel.syncFromSpec(activeSpec);
    waistCtl.setValue(activeSpec.waistCurve ?? 0.56);
    taperCtl.setValue(activeSpec.edgeTaperRatio ?? 1.0);
    ribCountCtl.setValue(activeSpec.ribCount);
    ribStiffCtl.setValue(activeSpec.ribStiffnessScale);
    syncGeometryControlsForBodyType(activeSpec.bodyType);
    bcSel.select.value = String(activeSpec.boundary);
    youngsCtl.setValue(activeSpec.youngsModulusGPa);
    densityCtl.setValue(activeSpec.densityKgM3);
    poissonCtl.setValue(activeSpec.poissonRatio ?? 0.33);
    anisoCtl.setValue(activeSpec.anisotropyRatio);
    lossCtl.setValue(activeSpec.rayleighAlpha ?? 0.8);
    updatePhysicsPill();
    cavityToggle.cb.checked = activeSpec.cavityEnabled;
    stringNetToggle.cb.checked = activeSpec.stringsEnabled;
    addStringsToggle.cb.checked = activeSpec.stringsEnabled;
    strMatSel.select.value = String(activeSpec.stringMaterial ?? 0);
    strCountCtl.setValue(activeSpec.stringCount ?? 12);
    strGaugeCtl.setValue(activeSpec.stringGaugeMm ?? 0.65);
    strTensionCtl.setValue(activeSpec.stringTensionN ?? 75);
    viewport.setStringAppearance(activeSpec.stringMaterial ?? 0, activeSpec.stringGaugeMm ?? 0.65);
    viewport.setBoundary(activeSpec.boundary);
    syncBridgeDimming();
    syncStringSectionVisibility();
    syncBridgePadVisual(activeSpec.bridgeU, activeSpec.bridgeV);
    viewport.setBridgeUv(activeSpec.bridgeU, activeSpec.bridgeV, activeSpec.stringsEnabled);
    micDistCtl.setValue(activeSpec.micDistanceRatio ?? 1.0);
    micAngCtl.setValue(activeSpec.micAngleDeg ?? 35.0);
    viewport.setMicConfig(activeSpec.micDistanceRatio ?? 1.0, activeSpec.micAngleDeg ?? 35.0, activeSpec.micHeightRatio ?? 0.75);

    syncExciterAvailability();
    physicsModeToggle.cb.checked = Boolean(activeSynth.physicsMode);
    syncPhysicsModeUi();
    pitchToggle.cb.checked = activeSynth.pitchTracked;
    samplerRootCtl.setValue(activeSynth.samplerRoot ?? 60);
    samplerAttackCtl.setValue(activeSynth.samplerAttack ?? 0.004);
    samplerReleaseCtl.setValue(activeSynth.samplerRelease ?? 0.45);
    samplerLoopToggle.cb.checked = Boolean(activeSynth.samplerLoop);
    syncPlayModeUi();
    hardnessCtl.setValue(activeSynth.hammerHardness);
    surfaceTextureCtl.setValue(activeSynth.surfaceTexture ?? 0.45);
    dampingCtl.setValue(activeSynth.dampingScale);
    handDampingCtl.setValue(activeSynth.handDamping ?? 0);
    viewport.setHandDamping(activeSynth.handDamping ?? 0);
    brightCtl.setValue(activeSynth.brightness);
    strMixCtl.setValue(activeSynth.stringMix);
    inhumCtl.setValue(activeSynth.inharmonicity);
    detuneCtl.setValue(activeSynth.unisonDetune);
    nonlinCtl.setValue(activeSynth.nonlinearity);
    stereoWidthCtl.setValue(activeSynth.stereoWidth);
    exciterDirPad.setValue(activeSynth.strikeAzimuth ?? 0, activeSynth.strikeAngle ?? 12);
    roomMixCtl.setValue(activeSynth.roomMix ?? 0.28);
    roomSpacePad.setState(
      activeSynth.roomType ?? 2,
      activeSynth.roomSize ?? 1.0,
      activeSynth.roomDecay ?? 0.45,
      activeSynth.roomMix ?? 0.28
    );
    viewport.setRoomConfig(
      activeSynth.roomType ?? 2,
      activeSynth.roomSize ?? 1.0,
      activeSynth.roomMix ?? 0.28,
      activeSynth.roomDecay ?? 0.45
    );
    rollCtl.setValue(activeSynth.rollRate ?? 0);
    gainCtl.setValue(activeSynth.masterGain);
    fxMixCtl.setValue(activeSynth.fxMix ?? 0.65);
    fxDriveCtl.setValue(activeSynth.fxInputGain ?? 1.0);
    fxHpfCtl.setValue(activeSynth.fxInputHpf ?? 60);
  };

  if (bridge.onSolvedFromHost) {
    bridge.onSolvedFromHost((bundle) => {
      if (bundle.error) {
        applySolvedBundle(bundle, hudName.textContent || 'Instrument');
        return;
      }
      if (bundle.bodyType != null) {
        activeSpec.bodyType = bundle.bodyType;
      }
      if (bundle.materialId != null) {
        activeSpec.materialId = bundle.materialId;
      }
      if (bundle.boundary != null) {
        activeSpec.boundary = bundle.boundary;
      }
      presetBrowser.setCurrentSpecMeta(activeSpec.bodyType, activeSpec.materialId);
      syncGeometryControlsForBodyType(activeSpec.bodyType);
      syncStringSectionVisibility();
      applySolvedBundle(bundle, bundle.presetName || hudName.textContent || 'Instrument');
    });
  }

  if (bridge.onHostParamSync) {
    bridge.onHostParamSync((patch) => {
      activeSynth = { ...activeSynth, ...patch };
      syncAllControls();
    });
  }

  if (bridge.onHostSpecSync) {
    bridge.onHostSpecSync((hostSpec) => {
      activeSpec = { ...activeSpec, ...hostSpec };
      if (!hostSpec.lathe) delete activeSpec.lathe;
      if (!hostSpec.outline) delete activeSpec.outline;
      customMeshCache = null;
      syncAllControls();
      syncPresetDefaults();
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
      shellEl.classList.remove('hide-right');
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

  // Reserved for v2.x Workshop reactivation
  void onEnterWorkshop;

  onExitWorkshop = () => {
    workspaceMode = 'studio';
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

  // Wire Workbench Popover deferred handlers
  handleSelectPresetKey = (key) => {
    librarySel.value = key;
    librarySel.dispatchEvent(new Event('change'));
  };
  handleImportMeshClick = () => (isTrialLocked() ? openTrialModal() : meshInput.click());

  const renderInstrumentOptions = () => {
    librarySel.innerHTML = '';
    if (unifiedCatalog.length === 0) {
      const o = document.createElement('option');
      o.value = '';
      o.textContent = t('selectInstrument', lang);
      librarySel.appendChild(o);
    } else {
      for (const item of unifiedCatalog) {
        const o = document.createElement('option');
        o.value = item.key;
        o.textContent = item.locked ? `${item.name}${t('trialLockedOption', lang)}` : item.name;
        librarySel.appendChild(o);
      }
      if (unifiedCatalog.some((i) => i.key === selectedInstrumentKey)) {
        librarySel.value = selectedInstrumentKey;
      }
    }
    librarySel.disabled = false;
    presetBrowser.setCatalog(unifiedCatalog as PresetCatalogItem[], selectedInstrumentKey);
  };

  const selectPreset = async (idx: number) => {
    const p = presets[idx];
    if (!p) return;
    selectedInstrumentKey = p.slug;
    customMeshCache = null;
    activeSpec = { ...p.spec, presetName: p.name };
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
        onExitWorkshop();
        syncDrawerButtons();
      }
    }
  };

  const applyInstrumentJson = (
    parsed: { name?: string; slug?: string; spec?: Partial<InstrumentSpecJson>; synth?: Partial<SynthParamsJson> },
    fallbackName: string
  ) => {
    const resolvedName = parsed.name || fallbackName;
    customMeshCache = null;
    if (parsed.spec) {
      activeSpec = { ...activeSpec, ...parsed.spec, presetName: resolvedName };
      if (!parsed.spec.lathe) delete activeSpec.lathe;
      if (!parsed.spec.outline) delete activeSpec.outline;
    } else {
      activeSpec.presetName = resolvedName;
    }
    if (parsed.synth) activeSynth = { ...activeSynth, ...parsed.synth };
    syncAllControls();
    syncPresetDefaults();
    bridge.applyAllParams(activeSynth);
    presetBrowser.setActiveKey(selectedInstrumentKey);
    triggerFemSolve(resolvedName);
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
    customMesh?: { bytes: Uint8Array; filename: string } | null;
  }
  const abSlots: { A: AbSnapshot | null; B: AbSnapshot | null } = { A: null, B: null };
  let activeAbSlot: 'A' | 'B' = 'A';
  const persistCompareSlotsToHost = () => {
    if (!bridge.saveCompareSlots) return;
    try {
      const stripBinary = (s: AbSnapshot | null) =>
        s ? { spec: s.spec, synth: s.synth, name: s.name, key: s.key } : null;
      bridge.saveCompareSlots(
        JSON.stringify({ activeSlot: activeAbSlot, A: stripBinary(abSlots.A), B: stripBinary(abSlots.B) })
      );
    } catch {
      /* ignore */
    }
  };
  if (initData.compareSlotsJson) {
    try {
      const parsedCmp = JSON.parse(initData.compareSlotsJson) as {
        activeSlot?: 'A' | 'B';
        A?: AbSnapshot | null;
        B?: AbSnapshot | null;
      };
      if (parsedCmp && typeof parsedCmp === 'object') {
        if (parsedCmp.A) abSlots.A = parsedCmp.A;
        if (parsedCmp.B) abSlots.B = parsedCmp.B;
        if (parsedCmp.activeSlot === 'A' || parsedCmp.activeSlot === 'B') activeAbSlot = parsedCmp.activeSlot;
      }
    } catch {
      /* ignore */
    }
  }
  const updateAbButtonUi = () => {
    abSlotABtn.classList.toggle('active', activeAbSlot === 'A');
    abSlotBBtn.classList.toggle('active', activeAbSlot === 'B');
    abSlotABtn.setAttribute('data-tip', t('abSlotATip', lang));
    abSlotBBtn.setAttribute('data-tip', t('abSlotBTip', lang));
    abCopyBtn.setAttribute('data-tip', activeAbSlot === 'A' ? t('abCopyToB', lang) : t('abCopyToA', lang));
  };
  updateAbButtonUi();

  const captureCurrentAbSnapshot = (): AbSnapshot => ({
    spec: { ...activeSpec },
    synth: { ...activeSynth },
    name: hudName.textContent || 'Custom Instrument',
    key: selectedInstrumentKey,
    customMesh: customMeshCache
  });

  const switchAbSlot = (targetSlot: 'A' | 'B') => {
    if (targetSlot === activeAbSlot) return;
    const curSnap = captureCurrentAbSnapshot();
    abSlots[activeAbSlot] = curSnap;
    if (!abSlots[targetSlot]) {
      abSlots[targetSlot] = {
        spec: { ...curSnap.spec },
        synth: { ...curSnap.synth },
        name: curSnap.name,
        key: curSnap.key,
        customMesh: curSnap.customMesh
      };
      activeAbSlot = targetSlot;
      updateAbButtonUi();
      persistCompareSlotsToHost();
      showToast(`${t('toastAbSaved', lang)} [${targetSlot}]`);
      return;
    }
    const restore = abSlots[targetSlot]!;
    activeAbSlot = targetSlot;
    selectedInstrumentKey = restore.key;
    activeSpec = { ...restore.spec };
    activeSynth = { ...restore.synth };
    customMeshCache = restore.customMesh ?? null;
    syncAllControls();
    bridge.applyAllParams(activeSynth);
    triggerFemSolve(restore.name);
    updateAbButtonUi();
    persistCompareSlotsToHost();
    showToast(`${t('toastAbRestored', lang)} [${targetSlot}]`);
  };

  abSlotABtn.addEventListener('click', () => switchAbSlot('A'));
  abSlotBBtn.addEventListener('click', () => switchAbSlot('B'));
  abCopyBtn.addEventListener('click', () => {
    const snap = captureCurrentAbSnapshot();
    abSlots[activeAbSlot] = snap;
    const otherSlot: 'A' | 'B' = activeAbSlot === 'A' ? 'B' : 'A';
    abSlots[otherSlot] = {
      spec: { ...snap.spec },
      synth: { ...snap.synth },
      name: snap.name,
      key: snap.key,
      customMesh: snap.customMesh
    };
    persistCompareSlotsToHost();
    showToast(`${t('toastAbCopied', lang)} [${otherSlot}]`);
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
        shapeFamily: cls.shapeFamily,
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
            shapeFamily: cls.shapeFamily,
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

  const openTrialModal = (fromSettings = false) => {
    activeModalKind = 'trial';
    modalBackHandler = fromSettings ? () => openSettingsModal() : null;
    modalBackBtn.hidden = !fromSettings;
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
        trackSiteEvent('demo_buy_click', 'trial_modal');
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
  trialBadgeBtn.addEventListener('click', () => openTrialModal(false));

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
        console.warn('Library error:', err);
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
      console.warn('JSON error:', err);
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
    activeSpec.bodyType = 5;
    activeSpec.stringsEnabled = false;
    activeSynth.stringMix = 0.0;
    bridge.setParam('stringMix', 0.0);
    activeSpec.presetName = file.name;
    syncAllControls();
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
    modalBackHandler = null;
    modalBackBtn.hidden = true;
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
    const copyBtn = document.createElement('button');
    copyBtn.type = 'button';
    copyBtn.className = 'ff-btn active';
    copyBtn.textContent = t('btnCopyJson', lang);
    copyBtn.addEventListener('click', async () => {
      await copyText(jsonPreview.value);
      copyBtn.textContent = t('btnCopied', lang);
      window.setTimeout(() => (copyBtn.textContent = t('btnCopyJson', lang)), 1400);
    });
    modalActions.append(copyBtn);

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

  // Interactive Step-by-Step Tutorials Modal
  const openHelpModal = () => {
    activeModalKind = 'help';
    modalBackHandler = null;
    modalBackBtn.hidden = true;
    tutorialModal.open(lang, modalTitle, modalBody, modalActions, modalBackdrop, closeModal);
  };

  helpBtn.addEventListener('click', openHelpModal);

  // Language switcher + Settings Modal
  const recBtn = document.getElementById('rec-btn') as HTMLButtonElement;
  let recTimer: number | null = null;

  const applyLanguage = (newLang: Lang) => {
    lang = newLang;
    saveLang(newLang);

    workshopPanel.setLanguage(lang);
    renderInstrumentOptions();
    updateAbButtonUi();
    saveBtn.setAttribute('aria-label', t('saveTip', lang));
    saveBtn.setAttribute('data-tip', t('saveTip', lang));
    toggleRightBtn.setAttribute('aria-label', t('togglePanelTip', lang));
    toggleRightBtn.setAttribute('data-tip', t('togglePanelTip', lang));
    audioBtn.textContent = t('enableAudio', lang);
    trialBadgeBtn.textContent = t('trialBadge', lang);
    prevInstBtn.title = t('prevInst', lang);
    nextInstBtn.title = t('nextInst', lang);
    presetBrowser.setLanguage(lang);
    const setTip = (el: HTMLElement, _tip: string, aria: string) => {
      el.setAttribute('aria-label', aria);
      el.setAttribute('data-tip', aria);
    };
    setTip(vpVisBtns.material, `${t('visModePbr', lang)} — ${t('visModePbrTip', lang)}`, t('visModePbr', lang));
    setTip(vpVisBtns.heatmap, `${t('visModePhase', lang)} — ${t('visModePhaseTip', lang)}`, t('visModePhase', lang));
    setTip(vpVisBtns.chladni, `${t('visModeChladni', lang)} — ${t('visModeChladniTip', lang)}`, t('visModeChladni', lang));
    setTip(vpVisBtns.xray, `${t('visModeWire', lang)} — ${t('visModeWireTip', lang)}`, t('visModeWire', lang));
    vpDropTitle.textContent = t('dropMeshTitle', lang);
    vpDropHint.textContent = t('dropMeshHint', lang);
    setTip(vpCamBtns.iso, `${t('camIsoBtn', lang)} — ${t('camIsoTip', lang)}`, t('camIsoBtn', lang));
    setTip(vpCamBtns.top, `${t('camTopBtn', lang)} — ${t('camTopTip', lang)}`, t('camTopBtn', lang));
    setTip(vpCamBtns.side, `${t('camSideBtn', lang)} — ${t('camSideTip', lang)}`, t('camSideBtn', lang));
    syncDrawerButtons();
    if (activeSpec.presetName) {
      hudName.textContent = getLocalizedPresetName(selectedInstrumentKey, activeSpec.presetName, lang);
    }
    showcaseBtn.setAttribute('data-tip', t('showcaseTooltip', lang));
    showcaseBtn.setAttribute('aria-label', t('showcaseTooltip', lang));
    showcaseExitBtn.textContent = t('exitShowcase', lang);
    helpBtn.setAttribute('data-tip', t('helpTooltip', lang));
    helpBtn.setAttribute('aria-label', t('helpTooltip', lang));
    settingsBtn.setAttribute('data-tip', t('settingsTooltip', lang));
    settingsBtn.setAttribute('aria-label', t('settingsTooltip', lang));
    solveBanner.textContent = t('solvingFem', lang);
    edgeRightBtn.title = t('toggleRightDrawer', lang);
    spectrum.setLanguage(lang);
    document.querySelectorAll<HTMLElement>('.ff-knob-dial').forEach((d) => {
      d.title = t('knobDialTip', lang);
    });
    syncPhysicsModeUi();

    // Workbench Popover (Shape & Material) labels
    bcSel.setLang(lang, t('lblBoundary', lang));
    syncBoundaryOptionsForBody();
    ribCountCtl.setLabel(t('lblRibs', lang));
    ribStiffCtl.setLabel(t('lblRibStiff', lang));
    syncGeometryControlsForBodyType(activeSpec.bodyType);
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
    cavityToggle.setLabel(t('lblHelmholtz', lang));
    addStringsToggle.setLabel(t('wbAddStrings', lang));
    stringNetToggle.setLabel(t('lblStringBridge', lang));
    strSpecsSummary.textContent = t('lblStringSpecsBridge', lang);
    bridgeEditToggle.setLabel(t('lblDragBridge', lang));
    xyLabel.textContent = t('lblBridgePad', lang);
    strMatSel.setLang(lang, t('lblStringMaterial', lang));
    strCountCtl.setLabel(t('lblStringCount', lang));
    strGaugeCtl.setLabel(t('lblStringGauge', lang));
    strTensionCtl.setLabel(t('lblStringTension', lang));

    // Right drawer labels
    secExc.setTitle(t('secExciter', lang));
    samplerTitleEl.textContent = t('lblForgeSampler', lang);
    captureBtn.textContent = t('btnCaptureSpot', lang);
    exportSampleBtn.textContent = t('btnExportSampleWav', lang);
    samplerRootCtl.setLabel(t('lblSamplerRoot', lang));
    samplerAttackCtl.setLabel(t('lblSamplerAttack', lang));
    samplerReleaseCtl.setLabel(t('lblSamplerRelease', lang));
    samplerLoopToggle.setLabel(t('lblSamplerLoop', lang));
    updateSamplerStatus();
    syncExciterAvailability();
    exciterDirPad.setLanguage(lang);
    physicsModeToggle.setLabel(t('lblPhysicsMode', lang));
    physicsModeToggle.el.title = TIP_DICT[lang].physicsMode;
    pitchToggle.setLabel(t('lblPitchTrack', lang));
    samplerToggle.setLabel(t('lblSamplerShort', lang));
    updateExciterLabels();
    surfaceTextureCtl.setLabel(t('lblSurfaceTextureShort', lang));
    dampingCtl.setLabel(t('lblDampingShort', lang));
    dampingCtl.setTooltip(TIP_DICT[lang].damping);
    handDampingCtl.setLabel(t('lblHandDampingShort', lang));
    handDampingCtl.setTooltip(TIP_DICT[lang].handDamping);
    brightCtl.setLabel(t('lblBrightnessShort', lang));
    inlineStringsTitle.textContent = t('secStringsBridge', lang);
    syncStringSectionVisibility();
    inhumCtl.setLabel(t('lblInharmonicityShort', lang));
    inhumCtl.setTooltip(TIP_DICT[lang].inharmonicity);
    detuneCtl.setLabel(t('lblDetuneShort', lang));
    secRad.setTitle(t('secOutput', lang));
    roomSpacePad.setLanguage(lang);
    micOutputTitle.textContent = t('lblMicOutputTitle', lang);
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
    nonlinCtl.setLabel(t('lblShimmerShort', lang));
    nonlinCtl.setTooltip(TIP_DICT[lang].shimmer);
    stereoWidthCtl.setLabel(t('lblStereoWidthShort', lang));
    roomMixCtl.setLabel(t('lblRoomMixShort', lang));
    micDistCtl.setLabel(t('lblMicDistShort', lang));
    micAngCtl.setLabel(t('lblMicAngleShort', lang));
    rollCtl.setLabel(t('lblRollShort', lang));
    rollCtl.setValue(activeSynth.rollRate ?? 0);
    gainCtl.setLabel(t('lblMasterShort', lang));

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
    modalBackHandler = null;
    modalBackBtn.hidden = true;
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

    // 2. Display & Physics toggles
    const micToggle = makeToggle(t('lblShowMics', lang), showVirtualMics, (b) => {
      syncMicVisibility(b);
    });
    const physNote = document.createElement('div');
    physNote.className = 'ff-setting-note';
    physNote.textContent = t('physicsModeDesc', lang);
    modalBody.append(micToggle.el, physicsModeToggle.el, physNote);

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
      manageBtn.addEventListener('click', () => openTrialModal(true));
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
      selectedInstrumentKey = '';
      activeSpec.bodyType = 5;
      activeSpec.stringsEnabled = false;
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

    const aboutFooter = document.createElement('div');
    aboutFooter.className = 'ff-modal-about';
    aboutFooter.textContent = t('aboutLicenseLine', lang);
    modalBody.appendChild(aboutFooter);

    modalActions.innerHTML = '';
    modalActions.hidden = true;
    modalBackdrop.hidden = false;
  };
  settingsBtn.addEventListener('click', openSettingsModal);
  footerBrandBtn.addEventListener('click', openSettingsModal);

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
    selectedInstrumentKey = '';
    presetBrowser.setActiveKey('');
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
  } else if (bridge.backendKind === 'native-host' && initData.currentSpec && initData.currentParams) {
    activeSpec = { ...activeSpec, ...initData.currentSpec };
    activeSynth = { ...activeSynth, ...initData.currentParams };
    const matchedPreset = presets.find(
      (pr) => pr.id === activeSpec.presetId || (activeSpec.presetName && pr.name === activeSpec.presetName)
    );
    selectedInstrumentKey = matchedPreset ? matchedPreset.slug : '';
    presetBrowser.setActiveKey(selectedInstrumentKey);
    hudName.textContent = getLocalizedPresetName(selectedInstrumentKey, activeSpec.presetName || 'Custom Instrument', lang);
    syncAllControls();
    syncPresetDefaults();
  } else {
    await selectPreset(presets.length > 1 ? 1 : 0);
  }
}

void bootstrap();
