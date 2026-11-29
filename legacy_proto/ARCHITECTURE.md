# FormantForge Architecture & Physics Reference

FormantForge は、オフラインの3D構造・音響解析（Phase 1）と、リアルタイムオーディオ合成（Phase 2）を分離した2段階アーキテクチャで実装されています。

## Phase 1: 3D形状・物性解析（バックグラウンド非同期スレッド）

1. **ジオメトリと四面体メッシュ化 (`Mesh3D`)**
   - パラメトリック形状（Bar / Plate / Bell / Tube / HollowBox）をコンフォーマルなKuhn 6分割四面体メッシュとして生成。
   - 任意の `.obj` / `.stl` 入力に対しては、正規化→表面距離＋レイパリティ判定によるボクセル化→6分割四面体化を行い、非多様体や穴あきメッシュでも必ず正体積の防水四面体メッシュを構築。
2. **異方性線形弾性 FEM (`FemSolver`)**
   - 4節点線形四面体（P1要素）の剛性行列 $K_e = V_e B^T D B$ と、整合質量行列＋集中質量行列のブレンド $M_e$ を構築。
   - 木材（Sitka Spruce, Rosewood）の繊維方向異方性は、正定値性を常に保証するスケーリング $D_{\text{aniso}} = S D_{\text{iso}} S$ で定式化。
   - Apple Accelerate framework の選択的対称一般化固有値ソルバー `dsygvx_` により、$(K - \omega^2 M)\phi = 0$ の低次〜可聴域モード（最大160モード）を約 70〜130 ms で抽出。
   - Rayleigh減衰 $d_i = \frac{1}{2}(\alpha + \beta \omega_i^2)$ により低域・高域の物理減衰を設定。
3. **音響放射解析（PAT: Rayleigh積分近似）**
   - 各固有モード $i$ の表面法線変位 $u_n = \phi_i \cdot \mathbf{n}$ を仮想ステレオマイク位置 $(\mathbf{r}_L, \mathbf{r}_R)$ へ遠方場レイリー積分：
     $$p_i(\mathbf{r}) = \sum_{f} \frac{j \omega_i \rho_0}{2\pi} \frac{e^{-j k_i R_f}}{R_f} (\phi_i(\mathbf{c}_f) \cdot \mathbf{n}_f) A_f$$
   - 左右放射ゲインを事前計算し、3D形状特有の表裏キャンセルと自然なステレオ定位を再現。

## Phase 2: リアルタイムDSP（オーディオコールバック内）

1. **励振源（Exciter）**
   - **Hertz非線形接触ハンマー**: $F = k_H \max(0, \delta)^{1.5}$ を4xオーバーサンプリングのSymplectic Eulerで積分。ハンマー硬度により接触時間（0.15ms〜3.5ms）と高域ロールオフが物理的に変化。
   - **スティック・スリップ摩擦（Bow）**: Friedlander型の非線形摩擦曲線により、シンギングボウルや擦弦楽器の持続音を合成。
2. **1D Digital Waveguide 弦＋3Dボディ連成**
   - 3次Lagrange分数遅延＋1次オールパス分散フィルタ（ピアノ弦のスティフネス非調和性）＋損失ローパス＋2本ユニゾン弦。
   - ブリッジ出力を3Dボディの選択頂点のモード群へ注入し、ボディ振動の受動性保証付き微細フィードバックで自然な吸収減衰を再現。
3. **ARM NEON SIMD 並列複素共振フィルタバンク**
   - 複素回転子形式 $z_k[n] = e^{(-d_k + j\omega_k)T} z_k[n-1] + g_k F[n]$ を Structure-of-Arrays (16-byte aligned) で配置し、`float32x4_t`（`vfmaq_f32` / `vfmsq_f32`）で4モード同時並列計算。
   - 実測（Apple Silicon）: 8ボイス × 88モード（704共振フィルタ）＋16本連成弦 @ 48kHz が **CPU負荷 1.2%（実時間の約83倍速）**。
   - 大振幅時の張力増加による擬似非線形ピッチグライドを搭載。

## 今後の本気拡張ロードマップ

1. **高次要素 / シェル要素の導入**: 薄い響板（ピアノ・ギター）におけるP1四面体のせん断ロッキングを解消するため、MITC3/DKTシェル要素または2次10節点四面体（P2）を導入。
2. **空洞音響モード（Helmholtz / 内部空気FEM）との連成**: アコースティックギターや管楽器向けに、内部空気領域の波動方程式 $(K_a - \omega^2 M_a) p = 0$ を構造モードと連成。
3. **VST3 / CLAP マルチフォーマット化**: `src/core/` はOS非依存の純粋C++20（Accelerate呼び出し部分のみEigen/Spectraへ差し替え可能）なので、JUCEまたはCLAP SDKでラップするだけでWindows/Linux対応VST3化可能。
4. **カスタムAudio Unit GUI (`AUCocoaUIView`)**: 現在のAUプラグインはホストの汎用パラメータUIで動作。`ui.html` の3Dビューポートを `WKWebView` ベースの `NSView` としてAUバンドルに組み込めば、DAW内でも3Dモデルを直接クリックして叩けるUIになる。
