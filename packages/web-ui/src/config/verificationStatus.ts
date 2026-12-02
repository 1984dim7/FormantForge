import { Lang } from './i18n';
import { InstrumentSpecJson } from '../protocol/BridgeProtocol';

export interface VerificationSummary {
  /** Short plain-text line shown in the HUD without decorative pills/chips */
  hudLine: string;
  /** Tooltip / plain-language scope note */
  scopeNote: string;
  /** Whether the 3D viewport currently includes pinned display-only framing */
  hasDisplayFraming: boolean;
  /** Stage rows for the Verification & ABX modal */
  stages: Array<{
    stageLabel: string;
    target: string;
    tolerance: string;
    status: 'passed' | 'pending';
    detail: string;
  }>;
}

export function describeVerificationStatus(
  spec: InstrumentSpecJson,
  hasCustomMesh: boolean,
  lang: Lang
): VerificationSummary {
  const bt = spec.bodyType;
  const isJa = lang === 'ja';

  if (hasCustomMesh) {
    return {
      hudLine: isJa
        ? '検証: 段0 (ボクセル四面体FEM) · 実物未検証'
        : 'Validation: Stage 0 (voxelized tet FEM) · physical object unverified',
      scopeNote: isJa
        ? '外部 .OBJ/.STL 形状から四面体要素を生成して固有値問題を解いています。実物との比較測定は未実施です。'
        : 'Eigenmodes are solved on voxelized tetrahedral elements from your imported mesh. Not yet measured against a physical specimen.',
      hasDisplayFraming: false,
      stages: buildStageList(isJa, 'custom')
    };
  }

  // BodyType mapping:
  // 0: GrandSoundboard (spruce DKT shell + ribs + 1D strings; outer rim/lid are pinned framing)
  // 1: RevolvedBell (hex8 solid bricks; fem_accuracy ring/bell <= 1.4%)
  // 2: ArchMarimbaBar (hex8 solid bricks; fem_accuracy beam/bar <= 0.1-0.4%)
  // 3: RectangularPlate (DKT thin shell; fem_accuracy <= 0.1%)
  // 4: HollowBox
  // 6: TubularBore
  // 7: AcousticGuitarBody (top+back shell + Helmholtz cavity + 1D strings)
  // 8: ArchedViolinBody (arched top+back shell + Helmholtz cavity + 1D strings)
  // 9: OutlineShell (DKT custom contour shell; circular disc benchmark verified)

  if (bt === 0) {
    return {
      hudLine: isJa
        ? '検証: 段0通過 (響板・駒・弦のみ計算 / 外枠・大屋根は固定枠) · 実物未検証'
        : 'Validation: Stage 0 passed (soundboard + ribs + strings solved; rim & lid are static frame) · unverified',
      scopeNote: isJa
        ? 'FEMが解いているのはスプルース響板と補強リブ（＋1D導波管の弦）です。外周リム・鍵盤台・大屋根は境界を示す固定枠で、音には寄与しません。'
        : 'FEM solves the orthotropic spruce soundboard and ribs coupled to 1D waveguide strings. The outer rim, keybed, and open lid are pinned visual framing and do not radiate sound.',
      hasDisplayFraming: true,
      stages: buildStageList(isJa, 'soundboard')
    };
  }

  if (bt === 3 || bt === 9) {
    return {
      hudLine: isJa
        ? '検証: 段0通過 (DKT薄肉板: 解析解と0.1%以内) · 段1〜4未検証'
        : 'Validation: Stage 0 passed (DKT shell within 0.1% of closed form) · Stages 1–4 unverified',
      scopeNote: isJa
        ? '離散キルヒホッフ薄肉シェル要素と補強梁で計算しています。解析解との一致（段0）は確認済みですが、実物試験体との突き合わせ（段1〜4）はこれからです。'
        : 'Solved with Discrete-Kirchhoff-Timoshenko shell elements. Verified within 0.1% of analytical plate solutions (Stage 0); physical specimen tests (Stages 1–4) are pending.',
      hasDisplayFraming: false,
      stages: buildStageList(isJa, 'plate')
    };
  }

  if (bt === 2) {
    return {
      hudLine: isJa
        ? '検証: 段0通過 (非適合6面体ソリッド: 解析解と0.1%以内) · 段1〜4未検証'
        : 'Validation: Stage 0 passed (incompatible-mode hex8 within 0.1%) · Stages 1–4 unverified',
      scopeNote: isJa
        ? '非適合モード付き8節点ブリック要素で3次元弾性体を解いています。棒の曲げ・縦振動の解析解（段0）は通過済み、実物比較は未検証です。'
        : 'Solved with 8-node incompatible-mode solid brick elements. Analytical beam/bar benchmarks (Stage 0) pass within 0.1%; physical bar validation is pending.',
      hasDisplayFraming: false,
      stages: buildStageList(isJa, 'bar')
    };
  }

  if (bt === 1) {
    return {
      hudLine: isJa
        ? '検証: 段0通過 (曲面ブリック要素: 閉じた式と1.4%以内) · 段1〜4未検証'
        : 'Validation: Stage 0 passed (curved hex8 within 1.4% of ring theory) · Stages 1–4 unverified',
      scopeNote: isJa
        ? '軸対称回転体の3DソリッドFEMです。曲面薄肉リング理論と1.4%以内で一致（段0）。現在の演奏モードでは人工的なうなりデチューンが含まれます。'
        : 'Solved on 3D revolved hex8 bricks (within 1.4% of curved ring theory at Stage 0). Current performance mode adds synthetic doublet beating.',
      hasDisplayFraming: false,
      stages: buildStageList(isJa, 'bell')
    };
  }

  if (bt === 7 || bt === 8) {
    return {
      hudLine: isJa
        ? '検証: 段0通過 (表裏板シェル + 空洞共鳴 + 1D弦) · 実物未検証'
        : 'Validation: Stage 0 passed (top/back shells + air cavity + 1D strings) · unverified',
      scopeNote: isJa
        ? '表板・裏板の異方性シェルFEM、ヘルムホルツ空気共鳴、1D導波管弦の連成モデルです。要素単体の段0検証は通過済み、実器測定は未検証です。'
        : 'Couples orthotropic top/back shell FEM, Helmholtz air cavity resonance, and 1D waveguide strings. Element-level Stage 0 benchmarks pass; physical instrument unverified.',
      hasDisplayFraming: false,
      stages: buildStageList(isJa, 'coupled')
    };
  }

  return {
    hudLine: isJa
      ? '検証: 段0通過 (要素方程式確認済) · 実物未検証'
      : 'Validation: Stage 0 passed (element equations verified) · physical object unverified',
    scopeNote: isJa
      ? '有限要素ソルバの基礎検証（段0）のみ通過しています。実物録音との比較検証（段1〜4・ABX）は未実施です。'
      : 'Passes Stage 0 finite-element solver verification; not yet validated against recorded physical specimens (Stages 1–4 & ABX).',
    hasDisplayFraming: false,
    stages: buildStageList(isJa, 'general')
  };
}

function buildStageList(
  isJa: boolean,
  kind: 'plate' | 'bar' | 'bell' | 'soundboard' | 'coupled' | 'custom' | 'general'
): VerificationSummary['stages'] {
  const s0DetailJa =
    kind === 'bell'
      ? 'fem_accuracy 53ケース通過（曲面リング・鐘で最大 1.4% 以内）'
      : kind === 'custom'
        ? 'ソリッド要素の閉じた式テスト通過（ボクセル分割誤差あり）'
        : 'fem_accuracy 53ケース通過（板・棒・リブ・異方性木材で 0.1% 以内）';
  const s0DetailEn =
    kind === 'bell'
      ? '53 fem_accuracy benchmarks pass (within 1.4% on curved thin-wall rings/bells)'
      : kind === 'custom'
        ? 'Solid element closed-form benchmarks pass (voxel discretization applies)'
        : '53 fem_accuracy benchmarks pass (within 0.1% on plates, bars, ribs, orthotropic wood)';

  if (isJa) {
    return [
      {
        stageLabel: '段 0',
        target: '方程式の解法（閉じた解析解との一致）',
        tolerance: 'ラチェット上限以内',
        status: 'passed',
        detail: s0DetailJa
      },
      {
        stageLabel: '段 1',
        target: 'モード周波数比・最低次周波数（合わせ込みなし）',
        tolerance: '比 ±0.5% / f0 ±0.2%',
        status: 'pending',
        detail: '未検証 — formant_measure 準備済、アルミ平棒・板の実測待ち'
      },
      {
        stageLabel: '段 2',
        target: 'モードごとの減衰時間 T60',
        tolerance: '±10%',
        status: 'pending',
        detail: '未検証 — 熱弾性減衰・自由空間放射減衰モデルの導入前'
      },
      {
        stageLabel: '段 3',
        target: '叩く位置・強さ・向きによる各モード振幅変化',
        tolerance: '±1 dB（向き ±2 dB）',
        status: 'pending',
        detail: '未検証 — 演奏用の傾き補正を外す「物理モード」の実装待ち'
      },
      {
        stageLabel: '段 4',
        target: '聴く位置でのモード強さ比（空間放射）',
        tolerance: '±1 dB',
        status: 'pending',
        detail: '未検証 — 無限バッフル近似から自由空間双極子/BEM放射への更新待ち'
      },
      {
        stageLabel: '最終 (ABX)',
        target: '実物録音とエンジン出力の目隠し聴き比べ',
        tolerance: '3人以上が 20回中14回以下 (p > 0.021)',
        status: 'pending',
        detail: '未検証 — 下のツールから任意の録音WAVと合成WAVで実施可能'
      }
    ];
  }

  return [
    {
      stageLabel: 'Stage 0',
      target: 'Solver equations vs closed-form analytical solutions',
      tolerance: 'Within ratchet cap',
      status: 'passed',
      detail: s0DetailEn
    },
    {
      stageLabel: 'Stage 1',
      target: 'Modal frequency ratios & f0 without tuning to the object',
      tolerance: 'Ratio ±0.5% / f0 ±0.2%',
      status: 'pending',
      detail: 'Unverified — formant_measure ready; awaiting Al bar/plate measurements'
    },
    {
      stageLabel: 'Stage 2',
      target: 'Per-mode decay time (T60)',
      tolerance: '±10%',
      status: 'pending',
      detail: 'Unverified — requires physical thermoelastic + radiation loss model'
    },
    {
      stageLabel: 'Stage 3',
      target: 'Modal level changes with strike position, velocity & angle',
      tolerance: '±1 dB (angle ±2 dB)',
      status: 'pending',
      detail: 'Unverified — requires uncolored Physics Mode (mass-normalized modes & SI hammer)'
    },
    {
      stageLabel: 'Stage 4',
      target: 'Modal balance at microphone position (radiation)',
      tolerance: '±1 dB',
      status: 'pending',
      detail: 'Unverified — requires unbaffled dipole / BEM radiation transfer'
    },
    {
      stageLabel: 'Final (ABX)',
      target: 'Blind listening test: real recording vs engine output',
      tolerance: '≤14 / 20 correct across ≥3 listeners',
      status: 'pending',
      detail: 'Unverified — run a 20-trial blind ABX session below with two WAV files'
    }
  ];
}
