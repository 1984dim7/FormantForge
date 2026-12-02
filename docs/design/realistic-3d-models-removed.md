# 写実 3D 楽器モデル（GLB）の撤去記録

- 状態：撤去済み（2026-11-30）。見た目の方針は再検討中で未決
- 読者：このリポジトリで作業するエージェント／開発者。担当やモデルが変わっても同じ前提で動けるよう、経緯を会話の外に残す
- 関連：[shape-workshop-spec.md](shape-workshop-spec.md)（工房）、[AGENTS.md](../../AGENTS.md)

## 結論

CC0 の写実 GLB（グランドピアノ・ヴァイオリン/チェロ・鐘）を撤去した。ビューポートはプリセットの手続き生成メッシュだけを描くようになった。ただし、ピアノのビルダには FEM に入らない表示専用の形が残っている（下の「残っている同種の矛盾」）。

## なぜ撤去したか

写実な見た目が「音も写実なはず」という期待を作るのに、実際の音は響板だけの FEM と 1D 導波管の弦で鳴っている。見た目が音の品質を先取りして偽る矛盾になった。プロジェクト主の判断（2026-11-30）。

## 撤去したもの

- `packages/web-ui/public/models/`（GLB 3 点、README、`manifest.json`、`models.config.json`）
- `packages/web-ui/scripts/sync-models.mjs`、および `package.json` の `sync:models` と `predev` / `prebuild` からの呼び出し
- `packages/web-ui/src/viewport/VisualModelManager.ts`
- `AcousticViewport3D.ts` の GLB 連携（`setInstrumentAssetKey`、FEM 範囲への寸法合わせ、毎フレームの発光、GLB 外形へのレイキャスト補完）と、`main.ts` の呼び出し 7 箇所
- `syncDualMeshVisibility` は GLB と FEM の二重表示がなくなったため `syncBodyVisibility` に改名

## 撤去後の挙動

- 常に FEM メッシュ（シェーダ付き）・リブ・弦を表示する。「FEM網」はワイヤーフレーム切替として残る
- 発音のクリックは FEM メッシュにだけ当てる

## 残っている同種の矛盾

- `ParametricBuilders.cpp` のグランドピアノのビルダ（`GrandSoundboard`）は、ケース、曲げ木のリム、鍵盤台、鉄骨の支柱、大屋根と突き上げ棒を立体で作る。コードのコメントのとおり、これらは固定点だけの表示用の形で、FEM が解くのは響板（とリブ）だけ。音には寄与しない
- 形状メニューの表記「グランドピアノ (3D筐体・響板・大屋根)」と、体験版の看板（`edition.ts`）にピアノが入っていることも、同じ期待を作る
- 扱いは未決（下の「未決」）

## 触っていないもの

- `core-cpp` 全体、`instruments/*.ffinst.json`、`SchemaPresets.cpp` の `slug`（プリセット名であってモデル名ではない）
- `PluginEditor.cpp` の `.glb` MIME 設定（汎用のため残置）
- `public/samples/bronze_bell.obj`（カスタム形状読込のサンプルで、写実モデルではない）

## 復元するなら

コミット `7ef4484` に GLB・ローダ・連携コードが入っている。

```bash
git checkout 7ef4484 -- packages/web-ui/public/models packages/web-ui/scripts/sync-models.mjs packages/web-ui/src/viewport/VisualModelManager.ts
```

連携は `AcousticViewport3D.ts` と `main.ts` の上記の撤去箇所を `7ef4484` から戻し、`package.json` の `sync:models` を復活させる。GLB 外形へのレイキャスト補完だけは未コミットだったため `7ef4484` にもない。

## 出所（再導入時のライセンス確認用）

| 配置名 | 元 | 作者 | ライセンス |
|---|---|---|---|
| grand-spruce-piano | https://opengameart.org/content/3d-piano-model | pickentcode | CC0-1.0 |
| arched-violin | https://opengameart.org/content/cello-and-bow | MNDV.ecb | CC0-1.0 |
| bronze-cathedral-bell | https://opengameart.org/content/high-poly-church-bell | Lamoot | CC0-1.0 |

## 決定

- 2026-11-30：製品の約束は「物理が正直」。本物そっくりはうたわない。形・素材・叩き方を変えたとき、直感どおりに音が変わる一貫性を売りにする（プロジェクト主の決定）
- 2026-11-30：世界の範囲は、まず 1 つの物体を深く。形状・剛性などを定義し、力の位置・向き・大きさから音が決まる物理モデルを、できるだけ完全に再現する。物体を並べる／物体どうしを響き合わせるのは、その後（プロジェクト主の決定）
- 2026-11-30：実現の方針は、式（物理）を土台にする。実物の測定は校正と検証に使い、機械学習は補助（FEM の高速代替など）にとどめる。録音からの機械学習を土台にする案は採らない（プロジェクト主の決定）

## 未決

次の順に 1 つずつ決めている。決まったら上の「決定」へ移す。

1. 「完璧」の基準：何をどこまで一致させたら完璧とするか。案（未確認）：①式を正しく解けているか（解析解との一致、メッシュを細かくしたときの収束）②実物の測定との一致（固有振動数・減衰時間）③聴き比べ。①から順に
2. 見た目と看板：表示専用の形の扱い、FEM 形状そのままか様式化か、プリセット名と体験版の看板。案（未確認）：実線で描くものは全部計算し、計算していないものは描かない（描くなら薄い補助線）。名前と見た目の写実さは、音が届いた分だけ寄せる
3. 音を磨く優先順位

見た目の方針が決まったら、工房の設計書側にも書く。
