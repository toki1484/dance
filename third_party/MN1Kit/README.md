# MN1 OpenXR Kit

Sony ELF-MN1 向けの立体表示を、Windows x64 の C++17 アプリに組み込むためのキットです。Hiyori で実機確認の取れた `Check-3D-Array.cmd` と同じ **OpenGL・左右 2 層** を使います。ゲームのアセット、VRM、Unity は不要です。

- [ほかのプロジェクトへ移すときの実装手順と失敗例](PORTING.ja.md)
- [液晶面の座標、床の傾き、手前のクリップ、視差の検算](OPTICS.ja.md)
- [完成した描画ループ](sample/main.cpp) ・ [公開 API](include/mn1/session.hpp) ・ [FBO の接続](include/mn1/target.hpp)

![確認アプリの PC 側。模擬 OpenXR への送信時の画面](preview.png)

## 1　実機で確認する

1. [Sony の開発者向け案内](https://xyn.sony.net/ja/developer/spatial-reality-display-mini/sdk-plugin) に従い、MN1 用ソフトウェアと OpenXR ランタイムをセットアップします。純正スタンドの通常設置が前提です。複数の SR 機器がある場合は Spatial Reality Display Settings で Single Display と ELF-MN1 を選びます。
2. 実行ファイル付き ZIP をすべて展開し、`bin/MN1Check.exe` を起動します。隣の `openxr_loader.dll` が必要です。Sony ランタイムは同梱していません。ソース版の場合は下の手順でビルドします。
3. PC に「２層の画像を送信中」と出たら **MN1 本体** を見ます。PC の左側の図は平面プレビューです。MN1 で橙の円が手前、白い十字が液晶面、水色のひし形が奥に見え、図形が 1 組に重なるのが目標です。顔の位置を少し変えても十字が液晶面に留まるか確認します。
4. 表示がおかしいときは PC 側の「ログを開く」を押します。ログは `%LOCALAPPDATA%\MN1Kit\session.log` です。起動時に上書きされます。ランタイムの設定やレジストリは変更しません。

| 操作 | 動作 |
|---|---|
| R | 現在の XR セッションを破棄して再接続 |
| C | 次の有効なフレームで液晶の位置を再計測 |
| F10 | ログをメモ帳で開く |
| Esc | 終了 |

## 2　自分のアプリに組み込む

配布 ZIP 内の **`MN1Kit` フォルダー全体** をプロジェクトにコピーします。ソース、ヘッダー、テスト、必要なサードパーティのファイルが入っています。`bin` と `sample` は製品への組み込みには不要です。

GitHub の Hiyori ツリーから取り出す場合は、リポジトリ直下で次のコマンドを実行します。指定先には未作成のフォルダーを選びます。ゲームと共用のソースを抽出するため、リポジトリ内の `mn1-kit` だけをコピーすると不足します。

```powershell
py -3 mn1-kit/export.py ../MN1Kit
```

既存アプリの CMake では、アプリのターゲットを作成した後で追加します。ここでは実行ファイルのターゲット名を `MyApp` とします。

```cmake
add_subdirectory(MN1Kit)
target_link_libraries(MyApp PRIVATE mn1::opengl)
mn1_copy_loader(MyApp)
```

親プロジェクトではサンプルとテストのビルドは既定でオフです。アプリの OpenGL ローダーを先に初期化し、現在の WGL コンテキスト上で以下を使います。GLM はサンプルの内部実装で、公開 API は列優先の float 配列を渡します。

```cpp
#include <glad/gl.h>  // 自分のプロジェクトの GL 3.3 宣言に置き換え可能
#include <mn1/session.hpp>
#include <mn1/target.hpp>
#include <fstream>

// コンテキスト作成後。log、target、xr をループ外で保持する。
std::ofstream log("mn1.log");
mn1::Target target;
mn1::Session xr(log, "MyApp");

// 1 フレームごと。シーンの時間や物理演算はここより前に 1 回進める。
const auto result = xr.frame([&](const mn1::Eye& eye) {
    target.render(eye, [&] {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        // drawScene は自分の描画関数。panelMM を頂点シェーダーへ渡す。
        drawScene(eye.panelMM.data(), eye.viewerMM.data());
    });
});
```

- シェーダーでは `gl_Position = panelMM * worldToPanel * vec4(worldPosition, 1.0)` とします。`panelMM` は投影まで含みます。`glUniformMatrix4fv` の transpose は `GL_FALSE`。世界座標を mm に揃える [worldToPanel の例](OPTICS.ja.md) があります。
- `Target` は左右の描画先と深度バッファを準備し、終了時に FBO、レンダーバッファ、ビューポート、シザーテストの有効状態を戻します。色空間、深度テスト、マスク、シェーダーなどの管理はアプリ側です。サンプルは表示用に符号化済みの色を使い `GL_FRAMEBUFFER_SRGB` を切っています。
- `Frame::submitted` は 2 眼の提出済み、`held` は今回の描画を保留、`idle` は開始待ちなどです。`closed` または例外が発生したらセッションを破棄します。再試行時は新しい `Session` を作ります。コンテキストを破棄する前に同じ描画スレッドで `Session` と `Target` を破棄してください。
- `WM_DISPLAYCHANGE` はフラグで覚え、フレームの間で `routesChanged()` が true なら再接続します。詳細は [サンプル](sample/main.cpp) にあります。
- 既に独自の FBO がある場合は `Target` を省いて直接 `glFramebufferTextureLayer` を使えます。左右の層と借用期間は [移植メモ](PORTING.ja.md) のとおりです。

## 3　ソースからビルドする

Visual Studio 2022 の「C++ によるデスクトップ開発」、Windows SDK、CMake 3.20 以上を使います。配布版の `MN1Kit` またはリポジトリ内の `mn1-kit` が作業ディレクトリです。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\MN1Check.exe
```

ソースと確認アプリを 1 本の ZIP にする場合は `py -3 export.py ../MN1Kit.zip --exe build/Release/MN1Check.exe` を実行します。既存ファイルは上書きしません。Visual Studio の動的ランタイムを使ったビルドの配布時は Visual C++ 再頒布可能パッケージも確認してください。

Linux では模擬ランタイムによるテストだけを実行できます。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## 検証範囲

- 収録テストは推奨サイズの変更、左右の層、液晶上の投影、追跡の復帰、機種の判定、配列不対応時の失敗を検査します。
- 配布用 Windows x64 版は MinGW-w64 でビルドし、Wine と別途用意した模擬 OpenXR 環境で描画結果を読み戻しました。画像はその PC 画面です。模擬ランタイム DLL は配布していません。
- キット単体の MN1 実機表示、Windows ネイティブ実行、Visual Studio ビルドは未確認です。対応範囲は WGL と OpenGL 3.3 以上です。Direct3D、Vulkan、別のスタンド角については個別の対応が必要です。

[同梱ライブラリとライセンス表記](THIRD_PARTY.md)
