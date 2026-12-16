# Orbit Pop

ELF-MN1 向けの Windows x64 ネイティブ音楽ゲームです。中央で踊る Lumi の足元からノーツが飛んできます。手前のキーと中心が重なる瞬間に、同じ文字のキーを押してください。

## 起動

1. Windows 10/11 x64、OpenGL 3.3 以上の GPU、使用できる音声出力を用意します。低遅延の有線ヘッドホンを推奨します。
2. 立体表示には [Sony の案内](https://xyn.sony.net/ja/developer/spatial-reality-display-mini/sdk-plugin) に従って ELF-MN1 のソフトウェアと OpenXR ランタイムを設定します。純正スタンドを通常位置にし、複数の SR 機器がある場合は Single Display で ELF-MN1 を選択します。
3. ZIP 全体を展開し、`OrbitPop.exe` を起動します。`assets`、`avatars`、`openxr_loader.dll` は隣に置いてください。Sony ランタイムは別途必要です。
4. 選曲画面で F1 を押すと、機器上で上のピンクが手前 6 mm、白が液晶面、下のミントが奥 6 mm に見えるか確認できます。二重に見えるときはプレイを中断し、表示機器と顔の追跡状態を確認してください。F1 または Enter で戻ります。

PC 側の縦長ウィンドウは単眼表示です。機器に接続できない場合もこの画面で遊べます。`OrbitPop.exe --pc` で自動接続を省略できます。配布 EXE はコード署名されていません。

## 操作

| 操作 | キーボード | XInput |
| --- | --- | --- |
| 選曲 | ← / → | 十字キー左右 |
| 演奏開始、結果から戻る | Enter | A |
| アバターを順に変更 | V | Y |
| ヘルプとタイミング調整 | F2 | X |
| 左から順に 4 レーン | D・F・J・K | X・A・Y・B |
| 頭の移動を代替 | Q / E 長押し | LB / RB 長押し |
| 一時停止、再開 | P | Start |
| 演奏をやめる、選曲画面から終了 | Esc | Back |

選曲時に R で機器に再接続、F10 でログを表示します。C で液晶位置と頭の中心を再計測します。ボタン表示は操作機器に連動します。ゲームパッドで遊ぶときは A で曲を開始してください。

### タイミングと体力

最初の 4 拍はカウントです。曲が始まる前の余分な入力も Fail になるので、最初のノーツがキーの中心に来るまで待ちます。

| 判定 | タイミングの絶対差 | 得点 | HP |
| --- | ---: | ---: | ---: |
| PERFECT | 45 ms 以内 | 1,000 | +1、最大 100 |
| GREAT | 90 ms 以内 | 600 | 変化なし |
| GOOD | 130 ms 以内 | 300 | 変化なし |
| FAIL | 範囲外、押し間違い、見逃し | 0 | −10 |

Fail でコンボが途切れ、HP が 0 になると音楽が止まります。PERFECT で星と花火、8 コンボごとにステージを包む光の演出が出ます。ヘルプを開いて左右で判定と画面を音に対して 5 ms ずつ、±200 ms まで調整できます。音が遅れて聞こえる場合は値を増やしてください。曲ごとのクリア最高点と調整値は `%LOCALAPPDATA%\OrbitPop\scores.txt` に保存されます。

### LEAN ボーナス

演奏開始時は正面で頭を静止させます。下に LEAN LEFT または LEAN RIGHT と出たら、その方向に頭を約 2 cm 動かして保持します。画面下の点が目印です。指定拍の前後 0.45 拍以内に中心から 18 mm 以上動くと 1,500 点、各曲最大 6 回です。失敗しても減点はありません。動かしづらい場合は Q / E または LB / RB だけで代用できます。

### VRM の変更

選曲画面の PC ウィンドウに、使用権のある信頼できる `.vrm` をドロップします。その回の起動中だけ候補に追加されます。毎回使う場合は `avatars` に入れてから起動し、V か Y で選択します。モデル名はウィンドウ上部にも表示されます。

標準的な VRM 0.x / 1.0 の一部を扱います。GLB 2.0 の三角形、ヒューマノイド骨格、頂点あたり最大 4 ウェイト、埋め込み PNG / JPEG が対象です。MToon の完全再現、揺れ物、表情モーフ、圧縮・スパース形状には対応していません。モデルの比率や初期姿勢により動きやクリップに差があります。ファイル上限は 256 MiB です。

## 楽曲

オリジナルのインスト 10 曲です。音源を選曲決定時に 44.1 kHz で合成します。1 曲は約 39〜58 秒、4 拍のカウントと 4 拍のエンディングを含みます。操作を覚えるには最初の曲がおすすめです。

| 曲名 | BPM | ノーツ |
| --- | ---: | ---: |
| Lemon Orbit | 108 | 108 |
| Poolside FM | 112 | 108 |
| Peach Radio | 116 | 108 |
| Velvet Sky | 120 | 132 |
| Bubble Rush | 126 | 132 |
| Moon Taxi | 132 | 132 |
| Pixel Picnic | 138 | 132 |
| Star Relay | 144 | 156 |
| Neon Comet | 150 | 156 |
| Supernova | 160 | 156 |

## ソースからビルド

Windows の Visual Studio 2022 で「C++ によるデスクトップ開発」と CMake を用意し、ソースのルートで実行します。生成済み VRM、フォント、アイコンを同梱しているため Python は不要です。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix dist
.\dist\OrbitPop.exe
```

配布版は MinGW-w64 GCC 14 の C++17 クロスビルドです。Kit は `third_party/MN1Kit` にあり、依存コンポーネントとライセンスは `licenses` と Kit の `runtime/licenses` に収録しています。

Linux では CMake と C/C++17 コンパイラで判定、楽曲、Kit の模擬 OpenXR を検証できます。EGL 開発ヘッダーと Mesa などの OpenGL 実装がある場合は下記のオプションで左右 2 層の描画テストも実行できます。Windows のウィンドウと Sony ランタイムを使わずに動作します。

```sh
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release -DORBIT_EGL_TEST=ON
cmake --build build-linux --parallel 2
ctest --test-dir build-linux --output-on-failure
```

`main.cpp` はフレーム更新と OpenXR、`host.hpp` は WGL と入力、`player.hpp` は音声時計、`game.hpp` は譜面と判定、`synth.hpp` は楽曲、`avatar.cpp` は VRM とダンス、`stage.hpp` はキーと演出を担当します。実機の接続と視差の記録は `%LOCALAPPDATA%\OrbitPop\session.log` に残ります。
