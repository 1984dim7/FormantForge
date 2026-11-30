# 楽器形状ワークショップ：参照元リサーチ（ゲーム・おもちゃ編）

> 目的：Blender などのプロ用ツールではなく、**ゲームと子供向けのおもちゃ**から「誰でも触れる形づくり」の仕組みを取り出して、言葉にする。
> 位置づけ：UI/UX 設計書の前段にあたる下調べ。ここに書くのは「何を真似るか」だけで、画面仕様はまだ決めない。
> 調査日：2026-11-30

---

## 0. 前提の確認：「子供のおもちゃを参照元にする」は正しいか

**基本的には正しい。** ただし、真似る対象は「子供っぽい見た目」ではなく、次の **3つの仕組み** です。

1. **できることを絞る（文法を決める）**
   Spore の生き物エディタは、編集できる範囲をわざと狭め、「誰でも分かる形の文法」を作ることを一番の課題にしていました。建物エディタでは屋根・壁・窓・扉・煙突という決まった部品を用意しています。部品が決まっていないと、全体の形がまとまらないからです。
   → 楽器も同じで、「輪郭・反り・厚み・穴・裏の補強・支える場所・材質」の7つだけを触れればよく、これ以外は見せなくてかまいません。
2. **失敗が存在しない（どこを触っても成立する）**
   Townscaper は、ユーザーとアルゴリズムの役割分担がはっきりした「ゲームではなくおもちゃ」です。ユーザーはブロックを置くだけで、見た目を整えるのはアルゴリズムの仕事です。
   → FormantForge でも、ユーザーが壊れた形を作れない仕組みにします。「鳴らない形」「計算が破綻する形」は、操作の段階で物理的に作れないようにしておきます。
3. **触った瞬間に結果が返ってくる**
   Bret Victor の原則は「作り手は自分のしていることが見えなければならない」です。おもちゃが楽しい理由のほとんどはここにあります。
   → 初版では、ここが一番難しいと考えていました。ただ、実測すると FEM の計算は数十 ms で終わり、この壁はほぼありませんでした（§3 の訂正を参照）。初版の記述：「FEM の計算には数秒かかるため、そのままでは『触ってすぐ音が返る』体験になりません」。

**もう一つ補足すると**、子供向けツールは「入口が低い」ほど、天井も低くなりがちです。MIT の Resnick はこれを **低い床・高い天井・広い壁**（すぐ始められる・深く作り込める・いろいろな方向に遊べる）と呼んでいます。ユーザーは音楽家なので、天井まで低くしてしまうとプラグインとして物足りません。**入口はおもちゃ並みに低くし、奥には音を追い込める余地を残す**、という2層の構成を前提にします。

---

## 1. 参照元カタログ：何を盗むか

各項目は「何をしているか」→「FormantForge で真似ること」の順に書いています。見た目やキャラクターは真似ず、操作の仕組みだけを借ります。

### A. 形づくりのおもちゃ・ゲーム

| 参照元 | 仕組み | FormantForge で真似ること |
|---|---|---|
| **Spore 生き物エディタ** | 編集範囲をわざと絞り、誰でも分かる「形の文法」を設計した。何を作っても歩き、鳴き、動き出す。テスターは、うまくいかなかった作品でも気に入っていた | 何を作っても**必ず鳴る**ようにする。完成した瞬間に「鳴らしてみせる」演出を入れる |
| **Mii の顔づくり（3DS）** | 部品の数を増やすのではなく、各部品の**縦横の大きさや位置を少しずらせる**ようにして、少ない部品から無数のバリエーションを生んだ | 「サウンドホール」「補強材」などの部品は少なく保ち、それぞれ**大きさ・位置・角度だけ**を変えられるようにする |
| **Townscaper** | クリックで置くだけ。つなぎ目や屋根の処理はアルゴリズムが自動で整える。ゴールも点数もない | 形の細部（縁の丸め、厚みのつなぎ目、補強材の端の処理）は**自動で整える**。ユーザーには大まかな意図だけを入力してもらう |
| **Tiny Glade** | 道具は数種類だけだが、どれも周りに反応する。壁同士をつなげると角が自動で合わさり、道を壁に通すと門ができる。説明されていない隠し技も多い | 道具同士が**反応し合う**ようにする。例：穴を補強材の上に置くと、補強材が自動で穴をよけて曲がる |
| **Teddy（五十嵐健夫, 1999）** | 輪郭を一筆描くと、広いところは厚く、細いところは薄く、自動でふくらんで立体になる。ボタンもメニューも使わない | **輪郭を描く → 自動で板の形や反りがつく**。Step 1 の「B 案」はほぼこの仕組みで、研究の裏付けもある |
| **Womp（Goop）** | 球を2つ近づけると、液体のように溶け合って一体になる。逆向きに使うと、なめらかにえぐれる | 塊系の楽器（鐘・石）は「**くっつける・えぐる**」の2操作だけで作れるようにする |
| **陶芸ゲーム（ろくろ系）** | 回転している粘土に、指を当てる高さと深さだけで形を作る。左右対称は機械が保証してくれる | 鐘・太鼓の胴・ボウルのような**回転体は「ろくろモード」**で作れるようにする。触るのは横から見た線1本だけ |
| **Dreams（PS4）** | 本格的な彫刻ツールだが、初心者には「小さなものから」と勧めている。表面の硬さ・ゆるさをつまみ1つで変えられる | ある程度の自由度はあってもよい。ただし**最初の5分では見せない** |

### B. 作る → 試す の往復があるゲーム

| 参照元 | 仕組み | FormantForge で真似ること |
|---|---|---|
| **スーパーマリオメーカー** | カチンコのボタン1つで「作る」と「遊ぶ」を即座に切り替えられる。テストプレイでミスすると、すぐ編集画面に戻る。モードの切り替え自体に音の演出がある | 「**叩いてみる**」ボタン（またはキー入力）で、いつでも鳴らせるようにする。切り替えは一瞬で、音つきにする |
| **Kerbal Space Program** | 組み立てる → 打ち上げる → 失敗する → 直す、の往復そのものが楽しさになっている。失敗は笑えるものとして描かれる | FEM の計算待ちを**「試し打ち」の儀式**として演出する。予想と違う音が出たときも、それを面白がれる見せ方にする |
| **Poly Bridge 系** | 荷重をかけた状態で、部材ごとに力のかかり具合を色で表示する | 鳴らしたときに、**板のどこが一番揺れているか**を色で見せる（振動モードの可視化。既存の 3D ビューポートが使える） |
| **Nintendo Labo** | 「作る・遊ぶ・しくみを知る」の3段階で構成されている。仕組みを知った人だけが、自分で作れる Garage に進む | 最初は**プリセットを選んで遊ぶ**ところから始め、慣れたら**自分で形を作る**、さらに深く知りたい人は**なぜその音になるかを知る**、という3段階の導線にする |
| **Toca Boca** | 説明もチュートリアルもほぼなく、制限時間も点数もない | 初回の説明は最小限にする。**触れば分かる**状態を目指す |

### C. 音のおもちゃ

| 参照元 | 仕組み | FormantForge で真似ること |
|---|---|---|
| **エレクトロプランクトン（岩井俊雄）** | 「触れるメディアアート」。初めて見たものでも触りたくなるよう、ひと目見て魅力的なデザインを目指した。見ているだけで自動演奏されるモードもある | 編集中も**形が勝手に鳴り続ける**モード（一定間隔で自動的に叩く）を用意する。手を止めて聴き比べられる |
| **Blob Opera** | 一度に動かせるのは1体だけで、ハーモニーは自動で付く | ユーザーが一度に変えるのは**1つの要素だけ**にする。その結果起きる複雑な変化（倍音の動き）は自動で見せる |
| **Chrome Music Lab / Ableton Learning Synths** | 単純な図形を動かすと音が変わる。レッスンから「遊び場」に自然につながっている | 「この形だと、この音」が分かる短いお題（例：「くびれを強くしてみよう」）を、遊び場の中に置いておく |

---

## 2. 抽出した原則（FormantForge 用に翻訳したもの）

1. **形の文法は7語だけ**：輪郭／反り／厚み／穴／裏の補強／支える場所／材質。それ以外の用語は画面に出さない。
2. **どこを触っても鳴る**：操作の範囲そのものを、物理的に安全な範囲に収める。警告を出す前に、そもそも危ない形が作れないようにする（Townscaper・Spore 型）。
3. **意図はユーザー、仕上げは機械**：ユーザーは「ここをくびらせたい」と大まかに伝えるだけで、なめらかさ・つなぎ目・メッシュの整え方は自動で処理する。
4. **部品は少なく、ずらせる幅を広く**：Mii 型。部品の種類を増やすのではなく、大きさ・位置・角度の変化で多様性を出す。
5. **一度に1つ**：Blob Opera 型。変えた要素と、音への影響が1対1で結びつくようにする。
6. **作る ↔ 鳴らす は一瞬で切り替える**：マリオメーカー型。モードの切り替えに待ち時間を入れない。
7. **待ち時間は儀式にする**：Kerbal 型。避けられない計算待ちは「試し打ち」として演出し、楽しめる時間に変える。
8. **3段階の導線**：遊ぶ（プリセット）→ 作る（ワークショップ）→ 知る（なぜこの音か）。Labo 型。

---

## 3. 「すぐ返る」と FEM 再計算の速さ

> **訂正（2026-11-30）**：初版では「FEM 再計算に数秒かかる」と書いたが、これは誤り。`formant_analyzer --all-presets`（Mac ネイティブ Release）で実測すると、固有振動の計算は全プリセットで 11.7〜46.0 ms だった（鉄琴 11.7／ピアノ響板 15.5／ギター 24.6／ボウル 41.1／鐘 46.0）。
> 注意点：WASM（ブラウザ・iOS）では未計測。メッシュを作る時間は含まない。プリセットのメッシュは粗め。

おもちゃの楽しさは「触った瞬間に返ってくる」ことに支えられています。返ってくるまでの速さは、変化の種類によって3段階に分かれます。

| 変化の種類 | 再計算は必要？ | 理由（薄い板の場合） |
|---|---|---|
| 全体の大きさ（相似拡大・縮小） | **不要**（すぐ反映できる） | 固有振動数 ∝ 厚み / 大きさ² |
| 全体の厚み（一律） | **不要** | 固有振動数 ∝ 厚み |
| 材質（硬さ・重さ） | **不要** | 固有振動数 ∝ √(硬さ / 密度) |
| 減衰・響きの長さ | **不要** | 振動モードの形は変わらない |
| 輪郭・反り・穴・補強・支える場所 | **必要** | 振動モードの形そのものが変わる |

**3段階のレスポンス：**
1. **0 ms（鳴らしながら変わる）**：大きさ・一律の厚み・材質・減衰。FEM は回さず、数式で周波数をずらすだけで済む。
2. **数十 ms（指を離した瞬間に鳴る）**：輪郭・ろくろの断面・穴・補強材・支える場所。板と回転体の FEM で計算する。ドラッグ中も 1 秒に数回なら更新できる可能性がある（WASM で実測してから判断する）。
3. **数百 ms〜（焼き上がり演出）**：外部の 3D ファイルや、自由な塊（四面体）を使う場合だけ。

→ 主役を「輪郭描き」と「ろくろ」にすれば、待ち時間はほとんど意識されない。Kerbal 型の「試し打ち」演出は段階 3 にだけ使う。

---

## 4. Step 1 への示唆（再整理）

この調査を踏まえると、前回挙げた A〜D の選択肢は次のように整理し直せます。

- **A（プリセットを変形）** ＝ Mii・Labo の「遊ぶ」段階。**入口として必須**。
- **B（輪郭を描いてふくらませる）** ＝ Teddy・ろくろ。**主役の操作**として、研究の裏付けもある。
- **C（3D の塊を直接つまむ）** ＝ Dreams 寄り。**最初の5分では出さない**。
- **D（形を混ぜる）** ＝ シンセ奏者向けの「天井」の部分。**後から追加する機能**として扱う。

つまり「どれか1つを選ぶ」のではなく、**A を入口にし、B を主役にし、D を奥に置く**という3層の構成が、おもちゃ由来の原則と最も整合します。

---

## 5. 決定ログ

### Step 1：基本アプローチ（2026-11-30 確定）
- **入口**：A（定番の楽器を選んで、こねて変える）
- **主役**：次の2本立て
  - **輪郭描き**（Teddy 型）：ギター、バイオリン、響板、木琴の板、オリジナルの板
  - **ろくろ**（陶芸型）：鐘、シンギングボウル、シンバル、太鼓の胴
- **奥**：D（形を混ぜる）。後から追加する。
- **最初の5分では出さない**：C（3D の塊を直接つまむ）
- **対象外**：管楽器はろくろの対象にしない。管楽器の音は管の中の空気が鳴るもので、FEM ではなく `WaveguideBore` が担当している。
- **形のデータの持ち方（実装メモ）**：
  - ろくろ：高さごとの半径 r(z)
  - 輪郭：中心から見た角度ごとの半径 r(θ)。左右対称なら、高さごとの幅 w(y)
  - 点の数を固定した配列で持つので、自己交差が起きず、メッシュも速く作れる。D（形を混ぜる）も配列を足し合わせるだけで済み、混ぜた結果も必ず有効な形になる。
  - **制約**：
    - r(θ) は「中心から見て、輪郭を1回しか横切らない形」しか表せない（三日月形や L 字は作れない）。これは「失敗する形を作れない」ための意図的な制限として扱う。
    - r(z) は、平らな部分（ボウルの底、鐘の頭、シンバルの縁）を表せない。対策は2案ある。側面は r(z) で持ち底や頭は平らな円盤として別に持つか、輪郭と同じように「軸上の1点から見た角度ごとの距離」で持つ。どちらにするかは実装時に決める。

### Step 2：画面レイアウトと導線（2026-11-30 確定）
- **画面の形**：B「重ねる」。今の 3D ステージの上で直接編集する。
  - 描き始めるとカメラが自動で真上（輪郭）か真横（ろくろ）に回り、指を離すと斜めの視点に戻って鳴る。
  - 左右の引き出しは道具箱に変わる。音グラフと鍵盤はそのまま残す。
- **工房内の進み方**：ウ「タブ＋おすすめ順」。タブは「形・穴・補強・支え・材質」の5つ。初回だけ「次はこれ」と光らせる。
- **開き方**：上バーの切り替えボタンに「工房」を追加する。楽器を選ぶ画面に「この楽器を工房でこねる」を置く。
- **主な対象**：Mac / Windows のプラグイン（基準は 1160×720）。iPad / iPhone は「同じ操作で使える」ことを目指す二番手。

### 入力の原則（Step 2 で決定。全ステップに適用）
1. **すべての操作を「左クリック＋ドラッグ」（指1本）だけで完結させる。** 右クリック・中クリック・修飾キー（⌘・⌥・Shift）は近道としてだけ使い、同じ操作が必ず左クリックだけでもできるようにする。Mac のトラックパッドで不自由なく使えれば、iPad でもそのまま使える。
2. **マウスを乗せたときにしか分からない情報を作らない。** iPad にはホバーがない。ホバーは「ここはつかめる」というカーソルの変化など、補助にだけ使う。
3. **キーボードショートカットに頼らない。** プラグインのウィンドウでは、DAW がスペース（再生）や ⌘Z（DAW 側の取り消し）を先に受け取ってしまうことがある。取り消しボタンは画面上に常に置く。
4. **見た目は小さく、つかめる範囲は広く。** 取っ手や線のつかみ判定は、マウスでも指でも同じ広さ（指で 44pt 相当）にする。
5. **カメラは自動で回るのが基本。**
   - 手で回すときは、何もない場所をドラッグする。
   - 拡大・縮小は、ピンチ、二本指スクロール、ホイールのどれでもできる。
   - 「視点を戻す」ボタンを常に置く。
6. **ボタンは文字ではなくアイコンで伝える。**（Step 3 で追加）
   - **OS に依存する絵文字や記号文字は使わない**（⚙ ⛶ 🔒 など）。OS やフォントによって見た目が変わるうえ、安っぽく見えるため。アイコンはすべて SVG で同梱する。
   - 取り消し・やり直し・消す・複製・視点を戻すなどの共通操作は、オープンソースのアイコンセット1種類から取る。候補は Lucide（ISC ライセンス）か Tabler Icons（MIT ライセンス）で、線の太さを揃えて使う。
   - 楽器づくり特有の道具（ろくろ、補強材、支える場所、穴あけ、描き直しペン、叩く）は、同じ線の太さと同じ 24×24 の格子で自作する。
   - 文字がなくても迷わせないための工夫：
     - アイコンには抽象的な記号ではなく、道具そのものの形を描く。
     - 短い名前を出すのは、初回の「次はこれ」と光るときだけにする。
     - `aria-label` は必ず付ける。
     - マウスを乗せたときの名前表示は補助として使う（原則 2）。
   - **今の UI で既にこの原則に違反している箇所**：`main.ts:338`（⛶）、`main.ts:340`（⚙）、`main.ts:1588`（🔒）、`i18n.ts:374`（説明文の中の ⚙）。最終的な設計書の実装タスクに入れて、ワークショップの実装と一緒に直す。

### Step 3：3D 画面上での直接操作（2026-11-30 確定）
- **輪郭の変え方**：
  - 基本は B「粘土」。線のどこをつかんでも、その周りがなめらかに一緒に動く。
  - C「描き直しペン」を道具箱に置く。なぞった範囲が、その線に置き換わる。
  - 一緒に動く範囲の広さは、画面上のつまみで変える。二本指スクロールは近道としてだけ使う。
  - ろくろの線（横から見た断面）にも同じ操作を使う。
- **消す・複製・細かい設定**：ア「選んだものの横に小さなアイコンボタンが浮かぶ」。右クリックしたときも同じボタンを出す。
- 動作の参考：会話中に作ったデモの仕組みが、そのまま実装の下敷きになる。
  - 輪郭は、中心から見た角度ごとの半径を 120 点で持つ。
  - 粘土の動く範囲は、ガウス型のなだらかな山にする。
  - 描き直しのあとは軽くなめらかに整える。
  - 左右対称は、鏡写しの位置にある点へ同じ値を書き込んで実現する。

### Step 4：形を変えたときの音の見せ方と安全ガード（2026-11-30 確定）
- **主役の手がかり**：
  - **A. 耳（自動で叩き続ける）**：工房にいる間は、楽器を一定の間隔で自動的に叩く。形を変えると、次に叩いたときから新しい音になる。止めるボタンと、叩く間隔のつまみをアイコンで置く。
  - **B. 形の上の色**：楽器の表面で、よく揺れている場所ほど明るく光らせる。既存の振動模様の表示を、工房向けにはっきり見せる。
- **補助の手がかり**：**D. 倍音の影**。下の音グラフに、変更前の倍音の並びを薄い影として重ねる。
- **入れないもの**：C（音の高さ・明るさの2本メーター）。音を2つの数字に単純化しすぎるため。
- **安全ガード**：ア「ゴムの手ごたえ」。
  - 限界に近づくほど引っぱるのが重くなる。少し行きすぎても、指を離すとバネで安全な位置に戻る（iOS でリストの端を引っぱったときと同じ、減衰つきの行きすぎ）。
  - 形からは見えない限界のときだけ、補助として色で知らせる（例：音が人の耳に聞こえない高さになる）。
  - 限界の例：板が薄すぎる／穴が大きすぎて板が残らない／音が人の耳に聞こえない範囲に出る／形が細かすぎてプラグインが重くなる。
  - 音の出口の安全装置（NaN の検出、`peakDb < 0`、ループ利得 1 未満の制限）は、これまでどおりエンジン側で守る。ゴムの手ごたえは、その手前で「そもそも作れない」ようにするための層。

### Step 5：やり直し・保存・計算待ち（2026-11-30 確定）
- **やり直し**：ウ。取り消し・やり直しの矢印アイコンを常に置き、それとは別に聴き比べ用の箱を 4 つ置く。箱の見た目は、入れた形のシルエットにする。
- **保存**：イ。「棚に置く」ボタンを押したときだけ、マイ楽器の棚に残す。名前は自動で付け、あとから変えられる。棚の楽器からは、既存のサンプラー収録（`captureSweetSpot`）に進む入口を置く。
- **計算待ち**：計算中は前の音で叩き続け、計算が終わった次の一打から新しい音にする。0.15 秒より長くかかったときだけ、細い輪が回る表示を出す。重い計算のときだけ「試し打ち」の演出を使う。

→ ここまでの全決定は [shape-workshop-spec.md](shape-workshop-spec.md)（実装エージェント向けの設計書）にまとめた。

---

## 出典

- Spore / Chaim Gingold「Magic Crayons」: [GameSpot – GDC 07: Creating Spore](https://www.gamespot.com/articles/gdc-07-creating-spore/1100-6167215/), [Game Developer – Gingold talks Spore's magic crayon approach](https://www.gamedeveloper.com/game-platforms/gingold-talks-i-spore-i-s-magic-crayon-approach), [Beyond Sims – Spore's Crayon Approach](https://beyondsims.com/2008/06/spores-crayon-approach-discussion-with-chaim-gingold/)
- Townscaper: [PC Gamer – radically casual design](https://pcgamer.com/townscapers-developer-on-how-its-radically-casual-design-is-inspiring-a-new-wave-of-low-stress-builders-to-adapt-the-blueprint), [Game Developer – How Townscaper works](https://www.gamedeveloper.com/game-platforms/how-townscaper-works-a-story-four-games-in-the-making), [Wikipedia](https://en.wikipedia.org/wiki/Townscaper)
- Tiny Glade: [80.lv – developer interview](https://80.lv/articles/exclusive-tiny-glade-developers-discuss-bevy-proceduralism-publishers-cozy-games), [PC Gamer – new discoveries](https://www.pcgamer.com/games/city-builder/tiny-glade-wont-stop-delighting-me-with-new-discoveries), [Dissecting Creativity in Tiny Glade](https://deeprootdepths.substack.com/p/tiny-glades)
- Teddy: [Igarashi et al., SIGGRAPH 99 (PDF)](https://www-ui.is.s.u-tokyo.ac.jp:443/~takeo/papers/siggraph99.pdf), [Plushie (PDF)](https://www-ui.is.s.u-tokyo.ac.jp/~takeo/papers/mori_siggraph2007_plushie.pdf)
- Mii: [Iwata Asks – 3DS](https://iwataasks.nintendo.com/interviews/3ds/how-nintendo-3ds-made/4/1), [Iwata Asks – Wii Channels](https://nintendo.com/en-gb/Iwata-Asks/Iwata-Asks-Wii/Iwata-Asks-Wii-Channels/4-Aiming-For-Worldwide-Mii-Communication/4-Aiming-For-Worldwide-Mii-Communication-213650.html)
- Womp: [The ultimate guide to Goop](https://www.womp.com/blogs/the-ultimate-guide-to-goop-liquid-3d-modeling-thats-changing-everything), [80.lv](https://80.lv/articles/womp-creating-goopy-3d-models-in-your-browser)
- Dreams: [PlayStation – beginner's guide](https://www.playstation.com/en-us/editorial/dreams-beginners-guide), [Creative Bloq](https://www.creativebloq.com/features/dreams-on-ps4-all-you-need-to-know-to-get-started)
- Super Mario Maker: [MarioWiki – Course Maker](https://www.mariowiki.com/Course_Maker)
- Kerbal Space Program: [KSP Wiki – VAB](https://wiki.kerbalspaceprogram.com/wiki/VAB), [PC Gamer](https://www.pcgamer.com/sim-plicity-i-am-a-rocket-scientist)
- Poly Bridge（応力色表示 mod）: [GitHub – StressTypeVisualization](https://www.Github.com/56kyle/StressTypeVisualization)
- Nintendo Labo: [Nintendo – Labo developer interview](https://www.nintendo.com.au/nintendo-labo-developer-interview-part-1-the-concept), [Ask the Developer – Game Builder Garage](https://www.nintendo.com/us/whatsnew/ask-the-developer-vol-1-game-builder-garage-part-1/), [Press Start – Toy-Con Garage](https://press-start.com.au/?p=59290)
- Toca Boca: [Motionographer – design process](https://motionographer.com/2016/04/27/the-design-process-behind-toca-bocas-infectious-apps/), [Kill Screen – give them a toy, not a game](https://www.killscreen.com/secret-smart-kids-entertainment-give-them-toy-not-game/)
- エレクトロプランクトン / 岩井俊雄: [Wikipedia](https://en.wikipedia.org/wiki/Electroplankton), [Interview excerpts](https://nicolas-nova.squarespace.com/pasta-and-vinegar/2006/07/04/excerpts-of-toshio-iwais-interview)
- Blob Opera / Chrome Music Lab: [Experiments with Google – Blob Opera](https://experiments.withgoogle.com/blob-opera), [ITmedia（日本語）](https://www.itmedia.co.jp/news/spv/2203/31/news072.html), [Active Theory – Making Kandinsky](https://medium.com/@activetheory/chrome-music-lab-making-kandinsky-7de5ab04f4fe)
- Ableton Learning Synths: [Ableton blog](https://www.ableton.com/en/blog/new-in-learning-synths-export-to-live-record-your-creations-and-more/), [CDM](https://cdm.link/learn-synthesis-basics-in-your-browser-free-with-ableton/)
- Resnick「低い床・高い天井・広い壁」: [Scratch CACM (PDF)](https://web.media.mit.edu/~mres/papers/Scratch-CACM-final.pdf), [Design Principles for Tools to Support Creative Thinking](https://www.academia.edu/126307555/Design_Principles_for_Tools_to_Support_Creative_Thinking)
- Bret Victor「Inventing on Principle」: [James Clear（transcript）](https://jamesclear.com/great-speeches/inventing-on-principle-by-bret-victor), [Mozilla Hacks](https://hacks.mozilla.org/2012/04/bret-victors-inventing-on-principle-and-a-few-things-it-inspired/)

### 調べきれていないもの（次に掘るなら）
- 陶芸ゲーム（Let's Create! Pottery など）の具体的なタッチ操作は、一次資料が見つからなかった。
- Townscaper（IndieCade 2019）と Spore（GDC 2007 "Magic Crayons"）の講演本編。GDC Vault に動画がある。
- Poly Bridge 本体の応力表示の仕様（今回見つかったのはファン製 mod のみ）。
