# Retro-PC-Beeper

[English](#english)

SSG 音源なんかもなかった頃、Beep 音で音楽を作っていた頃の音を VSTi にしました。
Beep 音なので常に 1 音しか鳴らず、音程を細かく切り替えて無理やり和音っぽく聞かせます。

![Retro-PC-Beeper の画面](docs/images/screen.png)

**説明書: https://shurabap.channel/w/retro-pc-beeper/**

このソフトウェアは As-Is で提供されるものです。不具合などがあったら言ってくれたら直すかもしれませんが、
Claude などの AI を買ってソースコードからお直しいただいた方が確実かと思われます。

AI に直してもらうときは、先に [docs/CONCEPT.md](docs/CONCEPT.md) と [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) を読ませてください。話が早いです。

## English

Retro-PC-Beeper is a free, open source (MIT) VST3 instrument for 64-bit Windows. It recreates the sound of music made with the internal beeper of old PCs, from before sound chips were common.

A beeper can only play one note at a time, so programs switched its pitch rapidly between notes to suggest a chord. This plug-in does the same: however many keys you hold, only one note sounds at a time.

- **Install:** download the zip from [Releases](https://github.com/haruneko/retro-pc-beeper/releases) and extract it, close your DAW, delete any older `Retro-PC-Beeper.vst3`, and copy the whole `Retro-PC-Beeper.vst3` folder to `C:\Program Files\Common Files\VST3\`.
- **Settings:** switching interval (1 to 200 ms, or synced to tempo), note order, fade in/out, pitch bend range, and optional emulation of the slight pitch errors of old PC timer chips and of the sound of a small PC speaker.
- **Knobs:** drag or use the mouse wheel to change a value (hold Shift for fine adjustment), double-click to reset, right-click to type a value. Press Enter or click outside the box to apply it, or press Esc to cancel. The unit is optional, and full-width characters work too.
- **Tested in:** ABILITY 6 only, with plug-in versions up to 0.1.1. The changes in 0.2.0 have not been tried in a DAW yet.

The software is provided as-is. If you find a bug, tell me and I might fix it, but getting an AI such as Claude and having it fix the source code is probably the surer way.

## 動作環境

- 64bit の Windows
- VST3 に対応した 64bit の DAW(0.1.1 までは ABILITY 6 で確認しています。0.2.0 で変えた所は、DAW ではまだ試していません)

## 入れ方

1. [Releases](https://github.com/haruneko/retro-pc-beeper/releases) から `Retro-PC-Beeper-<版>-win64.zip` を取って展開します。
2. DAW を終了し、中の `Retro-PC-Beeper.vst3` を**フォルダーごと** `C:\Program Files\Common Files\VST3\` へコピーします。
3. DAW を起動します。一覧に出ないときは、DAW でプラグインを再検索してください。

外すときは、コピーしたフォルダーを削除します。

## 操作

つまみ(Time、Fade In、Fade Out、Bend Range)の操作です。

| 操作 | 動き |
|---|---|
| ドラッグ、ホイール | 値を変える。Shift を押しながらだと細かく動く |
| ダブルクリック | 初期値に戻す |
| 右クリック | 数値を入力する。Enter で確定、Esc で取り消し。欄の外を押しても確定 |

入力する数値の単位(`ms`、`st`)は省略できます。全角のままでも入ります。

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

こちらも Visual Studio 2022(C++ によるデスクトップ開発)が必要です。同梱の CMake は PATH に入らないので、最初の行で通します(Community 版の標準の場所。別の版や場所なら読み替えてください)。

```sh
export PATH="$PATH:/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin"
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
