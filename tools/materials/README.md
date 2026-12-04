# FormantForge Material Specimen Renderer

Tripo で生成した材質標本の `.glb` を一括読み込みし、FormantForge の暗所スタジオ（`#0d131f` + ソフトボックス + シアン/アンバー極薄リムライト）で **360° 完全シームレスループ動画** と **軽量 WebP サムネイル** に書き出すバッチパイプラインです。

## ディレクトリ構成

- `tools/materials/glb/` — Tripo から書き出した `.glb` を置く場所（例: `sitka-spruce.glb`, `24k-gold.glb`, `single-crystal-diamond.glb`）
- `tools/materials/out/` — 生成結果の出力先
  - `<slug>.webp`（256×256 静止画サムネイル：通常グリッド表示用）
  - `<slug>.webm`（320×320 VP9 / 24fps / 4秒 360°ループ：ホバー・選択時再生用）
  - `<slug>.mp4`（320×320 H.264 / faststart：Safari・iOS WKWebView / AUv3 フォールバック用）

## 実行コマンド（macOS）

全材質を一括レンダリング：

```bash
/Applications/Blender.app/Contents/MacOS/Blender --background \
  --python tools/materials/render_materials_blender.py -- \
  --in tools/materials/glb \
  --out tools/materials/out
```

1材質だけテストレンダリング（高速確認）：

```bash
/Applications/Blender.app/Contents/MacOS/Blender --background \
  --python tools/materials/render_materials_blender.py -- \
  --in tools/materials/glb \
  --out tools/materials/out \
  --only 24k-gold \
  --samples 24
```

透過背景（Alpha 付き WebP / WebM）で出したい場合：

```bash
/Applications/Blender.app/Contents/MacOS/Blender --background \
  --python tools/materials/render_materials_blender.py -- \
  --in tools/materials/glb \
  --out tools/materials/out \
  --transparent
```

## 自動処理される内容

1. **サイズ・中心の自動正規化**: どの `.glb` もバウンディングボックスを自動計算して原点揃え・統一スケールに正規化します。
2. **完全シームレス 360° ループ**: フレーム `1..N` をレンダリングし、`N+1` フレーム目でちょうど `360°` になるようリニア補間するため、ループの継ぎ目でカクつきません。
3. **透明素材の光学上書き**: ファイル名に `diamond` / `crystal` / `quartz` / `ice` / `acrylic` が含まれる場合、Tripo の不透明シェーダーを自動で物理透過（実測 IOR：ダイヤ 2.417、水晶 1.544、氷 1.31、アクリル 1.49）へ上書きして Cycles で屈折レンダリングします（不要な場合は `--no-optical-override`）。
4. **Apple Silicon Metal GPU 自動検出**: MacBook Pro の GPU を使って高速レンダリングします。

## アプリ同梱用の軽量化（`packages/web-ui/public/models/materials`）

材質プレビュー用 `.glb` はプラグインのバイナリにも埋め込まれるので、置く前に頂点データを量子化します（KHR_mesh_quantization、three.js の GLTFLoader がそのまま読めます。1 個あたり約 570KB → 約 350KB、見た目は変わりません）:

```bash
python3 tools/materials/quantize_glb.py packages/web-ui/public/models/materials/*.glb
```

量子化済みのファイルは読み飛ばすので、何度実行しても同じです。Blender の Decimate で形状を減らす方法は、再書き出しで表面に黒いまだらが出たので使っていません。
