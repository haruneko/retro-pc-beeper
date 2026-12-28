#pragma once

namespace rpb {

// 実機風の分周の元になるタイマ入力。資料が見つかったらここだけ直す(DESIGN §5.1)。
inline constexpr double kTimerClockHz = 2457600.0;

// 音程 + ベンド(半音)→ Hz。上限も分周もかけない。
double noteToFrequency(int pitch, double bendSemitones) noexcept;

// 矩形波の段差が 1 サンプルに高々 1 回で済む上限。
double maxFrequency(double sampleRate) noexcept;

// タイマの整数分周で出せる周波数に丸める。f は正の値。
double timerFrequency(double f) noexcept;

// 発音に使う周波数。分周は上限をかけた後に行う。
double beepFrequency(int pitch, double bendSemitones, bool realPitch, double sampleRate) noexcept;

}  // namespace rpb
