# FormantForge

任意の3D形状・材質から物理シミュレーション（FEM固有値解析＋音響放射解析＋リアルタイムモーダル合成＆1D弦連成）でリアルタイム音響合成を行うエンジン、**ネイティブ macOS Audio Unit DAWプラグイン（`.component`）**、および **インタラクティブ 3D スタジオアプリ（`.app`）**。

## すぐ触ってみる（ビルド済み成果物）

### 1. インタラクティブ 3D スタジオアプリを起動
```bash
open build/FormantForgeStudio.app
```
- **3Dメッシュの好きな場所をクリック**すると、その頂点の固有振動モード振幅 $\phi_i(x)$ で即座にリアルタイム発音し、メッシュ全体が実際の物理モードの重ね合わせで振動・発光します。
- ドラッグで360度回転、スクロールでズーム。
- 画面下のピアノ鍵盤、またはPCキーボード（`Z〜M`, `Q〜I`）で和音演奏できます。
- `Load .OBJ/.STL` ボタンから任意の3Dモデルを読み込み、自動ボクセル四面体化→FEM解析→演奏が可能です（`samples/bronze_bell.obj` で即テストできます）。

### 2. 生成済みの物理シミュレーション WAV デモを聴く
`renders/` に5種類の48kHzステレオWAVがレンダリング済みです：
- `renders/01_bronze_bell_arpeggio.wav` — 青銅の鐘（Bell形状 × Bronze、打撃位置違い＋和音アルペジオ）
- `renders/02_rosewood_marimba.wav` — アーチカット付きローズウッド音板（異方性Rosewood × ソフトマレット）
- `renders/03_spruce_soundboard_piano.wav` — スプルース響板＋複弦ピアノ連成（Sitka Spruce × 1D Waveguide＋スティフネス非調和性）
- `renders/04_crystal_glass_bowed.wav` — クリスタルガラスボウル（スティック・スリップ摩擦による連続擦弦）
- `renders/05_steel_plate_strike_positions.wav` — 鋼板の打撃位置スウィープ（角→辺→中央で音色が変化するデモ）

### 3. DAW（Logic Pro / Ableton Live / GarageBand / Reaper等）へ Audio Unit を導入
```bash
make install-au
```
`~/Library/Audio/Plug-Ins/Components/FormantForge.component` にコピーされます。DAWを再起動すると **FormantForge: FormantForge 3D**（Audio Unit Instrument `aumu / FmFg / FmFg`）として読み込めます。

検証コマンド：
```bash
auval -v aumu FmFg FmFg
```

### 4. CLIから任意の `.obj` / `.stl` をレンダリング
```bash
./build/formantforge_cli samples/bronze_bell.obj renders/custom_test.wav
```

## ビルド・テストコマンド
```bash
make all        # コア・テスト・CLI・AUプラグイン・Studioアプリをすべてビルド
make test       # 物理法則検証テスト＆ARM NEON DSPベンチマーク実行
make clean      # ビルド成果物をクリーン
```

## ディレクトリ構成
```text
FormantForge/
├── Makefile
├── README.md
├── ARCHITECTURE.md           # 物理モデル・数式・今後の拡張ロードマップ
├── src/
│   ├── core/
│   │   ├── MathTypes.hpp     # Vec3, Tet, Tri, 物理定数
│   │   ├── Material.hpp      # 7種の材質プリセット、SPD保証付き直交異方性弾性テンソル
│   │   ├── Mesh3D.hpp/.cpp   # パラメトリック3D四面体生成 + 任意OBJ/STLボクセル四面体化
│   │   ├── FemSolver.hpp/.cpp# P1四面体FEM + Accelerate dsygvx固有値解析 + Rayleigh積分PAT
│   │   ├── RealTimeSynth.*   # Hertz接触、擦弦、1D DWG複弦連成、ARM NEON並列モーダル合成
│   │   └── WavWriter.hpp     # 16-bit Stereo WAV ライター
│   ├── au/                   # ネイティブ macOS Audio Unit v2 Instrument (.component)
│   ├── studio/               # Cocoa + WKWebView + CoreAudio 3Dスタジオアプリ (.app)
│   └── cli/                  # バッチレンダラー & デモ生成CLI
├── tests/test_physics.cpp    # 理論値比較・スケーリング則・OBJパイプライン・DSPベンチマーク
├── samples/                  # テスト用3Dメッシュ (.obj)
└── renders/                  # 生成済みデモWAV
```
