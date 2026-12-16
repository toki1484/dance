# ELF-MN1 の立体表示を移植するためのメモ

**この環境での出発点は「OpenXR の左右 2 視点・OpenGL の配列テクスチャ 1 枚・2 層・投影レイヤー 1 枚」です。** Hiyori で `Check-3D-Array.cmd` が実機で良好に見えた構成を、通常起動と確認画面の両方に使います。ゲームエンジンを替える場合も以下の対応関係を保ちます。

## 別のプロジェクトに渡す実装要件

> Windows x64 の既存アプリに MN1Kit を組み込んでください。シーンは左右共通の時刻で更新し、各眼で `eye.panelMM` と液晶座標への等方変換を使って再描画します。左右 2 層の設定は診断時と通常時で共通です。液晶下端のクリップと純正スタンドの床角を維持します。アプリ本体の描画と確認図を切り替えられるようにし、片眼サイズ、左右の層番号、視差、機種選択のログを残してください。MN1 が使えない場合は PC 表示を継続してください。

## 取り違えやすい 4 つの値

| 値 | 役割 | この構成の例 |
|---|---|---|
| Windows 出力サイズ | モニターに送られる信号 | 3840 × 2160 |
| 片眼サイズ | `xrEnumerateViewConfigurationViews` の推奨値を各上限に収める | 1080 × 2160。実行時に決める |
| 取得画像の番号 | `xrAcquireSwapchainImage` が今回書ける画像を返す | 0, 1, 2 など。左右で同一 |
| 画像内の層番号 | GL の描画先と OpenXR の `imageArrayIndex` を一致させる | 左 0、右 1。毎フレーム同じ |

片眼 1080 × 2160 の場合の対応は次のとおりです。図の値は実例です。

```text
xrAcquireSwapchainImage → k
images[k].image  (GL_TEXTURE_2D_ARRAY)
    ├─ layer 0 ← 左の pose / FOV で描画 → views[0]  rect (0,0) 1080×2160  index 0
    └─ layer 1 ← 右の pose / FOV で描画 → views[1]  rect (0,0) 1080×2160  index 1
xrReleaseSwapchainImage
xrEndFrame → XrCompositionLayerProjection × 1, viewCount = 2
```

## 機種を確かめて接続する

1. ウィンドウを作る前にプロセスの DPI 対応を設定します。PC プレビューは通常モニターに置きます。出力ウィンドウの拡大や移動は Sony ランタイムに任せます。PC の `SwapBuffers` はプレビュー用です。
2. Windows のアクティブな表示経路と機種名を調べ、XR セッション作成前のウィンドウを記録します。OpenXR のシステム ID は Windows のディスプレイ番号とは別です。解像度だけで MN1 と断定しません。
3. 現在の WGL コンテキストで `XR_KHR_opengl_enable` を確認し、インスタンスを作成します。`xrGetSystem` で HMD と必要に応じて HANDHELD を調べ、`xrGetSystemProperties` で明示的な SR1 / SR2 を除外します。Sony の汎用名しか返らない場合があります。複数機器で曖昧なら出力先や計測した縦長の液晶面を照合し、不一致時は提出を止めます。
4. `PRIMARY_STEREO` と環境ブレンドモードを列挙します。`xrGetOpenGLGraphicsRequirementsKHR` を呼んで対応を確認してから、対象の HDC と HGLRC を `XrGraphicsBindingOpenGLWin32KHR` に入れてセッションを作成します。基準空間は STAGE を優先し、使えなければ LOCAL を試します。
5. 2 眼の推奨値を取得し、列挙された形式から GL_SRGB8_ALPHA8 または GL_RGBA8 を選択します。`arraySize=2`、`sampleCount=faceCount=mipCount=1` で 1 本作成します。実テクスチャの幅、高さ、層数も検査します。2 層が拒否されたらエラーをログに残します。

## 毎フレームの順序

1. `xrPollEvent`。READY で `xrBeginSession`、STOPPING で `xrEndSession`。終了やロスなら破棄し、次の接続で機器とシステム ID を取り直します。
2. `xrWaitFrame` → `xrBeginFrame`。描画時は `predictedDisplayTime` と同じ基準空間で `xrLocateViews`。2 眼で位置と姿勢が VALID か、眼のローカル右方向に対して左右の順序が正しいか確認します。TRACKED は別途追跡状態として扱います。描画不要・無効な視点なら `layerCount=0` でフレームを終了します。
3. シーンの時刻と入力を 1 回だけ更新し、1 本のスワップチェーンで acquire → wait。待機がタイムアウトしたら同じ画像の wait を再試行します。
4. 各眼で `glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, images[k].image, 0, i)` を呼びます。FBO 完全性を検査し、ビューポートを `(0,0,w,h)` にして、色と深度を毎眼クリアします。同じ世界を各眼の非対称投影で描きます。液晶座標と床の変換は [光学メモ](OPTICS.ja.md) を参照してください。
5. 左右の描画を終えてから release します。このキットでは右眼描画後に `glFinish()` で完了を待つ互換策を取っています。これは Hiyori で採用した同期方法です。GPU の待ちが発生するので、変更時は実機で計測します。借りた画像は release 後に書き換えません。
6. 各 `XrCompositionLayerProjectionView` に同じフレームの `pose`、符号付き `fov`、該当層の `subImage` を設定します。左右のカメラの入れ替え、眼間距離の増幅、追加の寄り目補正は行いません。両眼を 1 つの投影レイヤーに入れ、同じ `predictedDisplayTime` で `xrEndFrame` を 1 回呼びます。

## 過去の症状から切り分ける

| 症状 | 最初に見る箇所 |
|---|---|
| 画面の一部にしか出ない | 過去の例では 4K 信号、片眼推奨 1080 × 2160 に対し、横並びを縮めて片眼 540 × 1080 になっていました。推奨値・実テクスチャ・viewport・提出矩形を比較します。 |
| 全面に出るが二重、奥行きが逆 | 過去の 2 本のスワップチェーン方式で報告がありました。2 層方式に揃え、左の描画先と提出先は両方 0、右は両方 1 と照合します。左右を機械的に反転させません。 |
| 図形が横に 2 組ある | 左右を横に連結した画像全体を両眼に渡していないか調べます。SR2 用サンプルの固有設定を流用していないかも確認します。 |
| 1 組だが平面に見える | 左右とも同じ行列、同じ層、または PC プレビューを見ていないか確認。各眼の位置、追跡と投影の更新、前後で逆符号の視差を調べます。 |
| 下端に黒い隙間がある | 全面に確認図が出るなら、床の範囲と液晶下端のクリップ面を調べます。 |
| `XrResult -51` | OpenXR ローダーが有効なランタイムを利用できていません。Sony のソフトウェアがインストール済みで、OpenXR の Active Runtime に選ばれているか確認します。 |
| 他機種に出る、開始できない | Sony の Active Runtime と Single Display の選択、他アプリの使用状況、ログの機種名・出力先・エラーを確認後に再接続します。 |

ここで示した不具合と改善は個別環境での観測です。OpenXR 全体で横並びや 2 本のスワップチェーンが禁止されているわけではありません。Sony ランタイムの内部処理や全バージョンでの挙動までは断定できません。

## 合格の目安

次は眼間距離 64 mm、距離 400 mm、純正スタンド想定の模擬テスト例です。数値は顔の位置や推奨解像度に応じて変わります。

```text
XR request 1080x2160 layers=2
XR L chain=0 slice=0 rect=0,0+1080x2160
XR R chain=0 slice=1 rect=0,0+1080x2160
XR view flags=15 predicted L-R mm (front,glass,back)=0.974624,5.19104e-06,-0.945808
First stereo frame submitted via OpenGL, array 0=L 1=R
```

実際に左右の画像を読み戻した水平差は手前 +15.454 px、十字 0.000 px、奥 −15.000 px。これでアプリが用意した画像を検査できます。最終的な光学出力は MN1 上で、図形の重なり、奥行きの順序、顔を動かしたときの追従を確認します。

**移植後の確認順**　単色の確認図 → 既存モデル 1 個 → 床とクリップ → 時間変化のあるシーン → HUD とポストエフェクト。段階ごとに同じ確認図へ戻せるようにしておくと、接続の問題とシーンの問題を分けられます。

参考　[Khronos OpenXR 1.1 仕様書](https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html) ・ [OpenGL 連携](https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html#XR_KHR_opengl_enable) ・ [Sony ELF-MN1 SDK / Plugin](https://xyn.sony.net/ja/developer/spatial-reality-display-mini/sdk-plugin)
