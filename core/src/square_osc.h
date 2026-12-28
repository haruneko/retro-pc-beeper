#pragma once

#include <array>

namespace rpb {

// 帯域制限した矩形波(DESIGN §2.2)。出力は kLatencySamples だけ遅れる。
//
// 1 サンプルの使い方: 必要なら restartPhase / jumpGain / slideGain を呼び、最後に next を 1 回呼ぶ。
// これらの変更は、その次の next が作るサンプルの位置で起きたものとして扱う。
class SquareOsc {
public:
    static constexpr int kLatencySamples = 16;
    static constexpr int kTailSamples = 32;  // ゲインが 0 になってから出力が厳密に 0 になるまで

    void prepare();  // 表の計算。サンプルレートには依存しない。オーディオスレッド以外から呼ぶ
    void reset();    // 位相、ゲイン、遅延の中身を消す

    void restartPhase();          // 位相を 0 に戻す(無音からの鳴り始め用)
    void jumpGain(double gain);   // 瞬時の変化。段差として帯域制限する
    void slideGain(double gain);  // フェードの 1 歩。段差として扱わない

    // phaseInc = 周波数 / サンプルレート。0 以上 0.5 未満。
    double next(double phaseInc);

    // 今のサンプル位置から position(0〜1)だけ後ろで素の信号が amount だけ跳ぶ分の補正を足す。
    // 素の値は変えない。
    void addStep(double position, double amount);

    double phase() const { return phase_; }
    double gain() const { return gain_; }
    // ゲインが 0 で、遅延の中身も出し切った。
    bool isDrained() const { return gain_ == 0.0 && tail_ == 0; }

private:
    static constexpr int kHalf = kLatencySamples;
    static constexpr int kTaps = 2 * kHalf;
    static constexpr int kOversample = 64;
    static constexpr int kRingSize = 64;  // 必要なのは 33。添字を回すため 2 の冪にする
    static constexpr int kRingMask = kRingSize - 1;

    double level() const { return phase_ < 0.5 ? 1.0 : -1.0; }

    std::array<double, kTaps * kOversample + 1> step_{};  // 0 から 1 へ上がる滑らかなステップ
    std::array<double, kRingSize> ring_{};
    int now_ = 0;
    int tail_ = 0;
    double phase_ = 0.0;
    double gain_ = 0.0;
};

}  // namespace rpb
