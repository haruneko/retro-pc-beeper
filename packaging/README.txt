Retro-PC-Beeper @VERSION@

SSG 音源なんかもなかった頃、Beep 音で音楽を作っていた頃の音を VSTi にしました。
Beep 音なので常に 1 音しか鳴らず、音程を細かく切り替えて無理やり和音っぽく聞かせます。


■ 動作環境

- 64bit の Windows
- VST3 に対応した 64bit の DAW


■ 入れ方

1. DAW を終了する。
2. 中の Retro-PC-Beeper.vst3 を「フォルダーごと」次の場所へコピーする。
     C:\Program Files\Common Files\VST3\
   管理者の許可を求められたら「続行」を選ぶ。
3. DAW を起動する。一覧に出ないときは、DAW でプラグインを再検索する。

新しい版に入れ替えるときは、古い Retro-PC-Beeper.vst3 フォルダーを
削除してからコピーしてください。


■ 外し方

DAW を終了し、次のフォルダーを削除する。
  C:\Program Files\Common Files\VST3\Retro-PC-Beeper.vst3


■ 操作

つまみ(Time、Fade In、Fade Out、Bend Range)の操作です。

- ドラッグ、ホイール: 値を変える(Shift を押しながらだと細かく動く)
- ダブルクリック: 初期値に戻す
- 右クリック: 数値を入力する(Enter で確定、Esc で取り消し。欄の外を押しても確定)
  単位(ms、st)は省略できます。全角のままでも入ります。


■ 不具合について

このソフトウェアは As-Is で提供されるものです。不具合などがあったら言ってくれたら直すかもしれませんが、
Claude などの AI を買ってソースコードからお直しいただいた方が確実かと思われます。


■ ライセンス

本体は MIT ライセンスです(LICENSE.txt)。
使っているライブラリのライセンスは THIRD-PARTY-NOTICES.txt にあります。

ソースコード: https://github.com/haruneko/retro-pc-beeper

VST は Steinberg Media Technologies GmbH の商標です。


------------------------------------------------------------
English
------------------------------------------------------------

A VST3 instrument that plays chords with a single beep by switching
its pitch rapidly, as old PCs did before sound chips were common.
Only one note is ever sounding.

Requirements: 64-bit Windows and a 64-bit DAW that supports VST3.

Install:
1. Close your DAW.
2. Copy the whole Retro-PC-Beeper.vst3 folder to
     C:\Program Files\Common Files\VST3\
3. Start your DAW. If the plug-in is not listed, rescan your plug-ins.
To update, delete the old folder first. To uninstall, delete the folder.

Knobs (Time, Fade In, Fade Out, Bend Range):
- Drag or use the wheel to change a value (hold Shift for fine steps).
- Double-click to reset.
- Right-click to type a value. Enter or a click outside the box applies
  it, Esc cancels. The unit (ms, st) is optional, and full-width
  characters work too.

The software is provided as-is. If you find a bug, tell me and I might
fix it, but getting an AI such as Claude and having it fix the source
code is probably the surer way.

License: MIT (LICENSE.txt).
Third-party licenses: THIRD-PARTY-NOTICES.txt
Source code: https://github.com/haruneko/retro-pc-beeper

VST is a trademark of Steinberg Media Technologies GmbH.
