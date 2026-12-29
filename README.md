# Retro-PC-Beeper

Beep 1 本で音楽を鳴らす不自由さと、その工夫を楽しむための VST3 インストゥルメントです。
昔の PC で、1 音しか出ない Beep の音程を高速に切り替えて和音のように聞かせた、あの鳴り方を使います。

![Retro-PC-Beeper の画面](docs/images/screen.png)

## 正式版について

永遠に出ません。

## 不具合が出たら

**Buy Claude and make them fix it!**

ソースは全部ここにあります。MIT ライセンスなので、直すのも、改造するのも、配るのも自由です。
このプラグインも Claude に作ってもらいました。

Claude に直してもらうときは、先に [docs/CONCEPT.md](docs/CONCEPT.md) と [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) を読ませてください。話が早いです。

## 動作環境

- 64bit の Windows
- VST3 に対応した 64bit の DAW(開発では ABILITY 6 で確認しています)

## 入れ方

1. [Releases](https://github.com/haruneko/retro-pc-beeper/releases) から `Retro-PC-Beeper-<版>-win64.zip` を取って展開します(公開前は、まだ何もありません)。
2. DAW を終了し、中の `Retro-PC-Beeper.vst3` を**フォルダーごと** `C:\Program Files\Common Files\VST3\` へコピーします。
3. DAW を起動します。一覧に出ないときは、DAW でプラグインを再検索してください。

外すときは、コピーしたフォルダーを削除します。

## ビルド

### 音の中核とテスト(Linux / WSL)

C++17 のコンパイラと CMake 3.25 以上が必要です。VST3 SDK は要りません。

```sh
cmake -S . -B build -DRPB_SANITIZE=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### プラグイン(WSL から)

Windows 側に Visual Studio 2022(C++ によるデスクトップ開発)が必要です。

```sh
tools/build-win.sh
```

SDK の取得、ビルド、中核のテスト、validator までを行い、最後にプラグインの場所を表示します。

### プラグイン(Windows の Git Bash から)

```sh
tools/fetch-sdk.sh ../vst3sdk
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 \
  -DVST3_SDK_DIR="$(cygpath -m "$PWD/../vst3sdk")" -DCMAKE_DISABLE_FIND_PACKAGE_EXPAT=ON
cmake --build build --config Release --parallel --target Retro-PC-Beeper rpb_core_tests validator
```

プラグインは `build/VST3/Release/Retro-PC-Beeper.vst3` にできます。

### 公開の手順

`CMakeLists.txt` の版を上げてコミットし、同じ版のタグ(例: 版が `0.1.0` なら `v0.1.0`)を push すると、GitHub Actions が zip を作って Releases に載せます。

### デモ

`demo/make-demo.sh 20` で、モーツァルト「トルコ行進曲」の 3 音版を MIDI と WAV にします。元の MIDI は [Mutopia Project](https://www.mutopiaproject.org/) のもの(パブリックドメイン)です。動画は `demo/make_video.py` で作ります。

## ライセンス

[MIT](LICENSE)。使っているライブラリのライセンスは [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) にあります。

VST は Steinberg Media Technologies GmbH の商標です。
