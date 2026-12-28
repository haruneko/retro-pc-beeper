#pragma once

#include <cstdint>

#include "note_set.h"
#include "rpb/params.h"

namespace rpb {

// 1 区間の長さ(サンプル、小数あり、最小 1)。DESIGN §3.3。
double intervalFromMs(double ms, double sampleRate) noexcept;
double intervalFromTempo(double quarterRatio, double bpm, double sampleRate) noexcept;

// 切り替えの時計と、今の音(DESIGN §3.2、§3.3)。
// 1 サンプルごとに「due() なら advance() → サンプルを作る → tick()」と呼ぶ。
// 長さを計算するのは start() と advance() の時だけでよい。
class Stepper {
public:
    using Order = rpb::Order;

    // 並びの先頭から始め、時計を 0 に戻す。集合は空でないこと。
    void start(const NoteSet& notes, Order order, double interval) noexcept;

    bool due() const noexcept { return static_cast<double>(k_) + kRounding >= next_; }
    // 次の音へ進み、interval をこれから始まる区間の長さにする。集合が空なら音は変えない。
    void advance(const NoteSet& notes, Order order, double interval) noexcept;
    void tick() noexcept { ++k_; }

    int pitch() const noexcept { return pitch_; }

private:
    // 44.1 × 10 のようにちょうどサンプル上に来る区切りが、足し算の丸めで 1 サンプル遅れるのを防ぐ。
    static constexpr double kRounding = 1e-6;

    void select(const NoteSet& notes, Order order, bool fromHead) noexcept;

    std::int64_t k_ = 0;
    double next_ = 0.0;
    // 今の音の鍵。集合から消えても、続きの位置を決めるために覚えておく。
    int pitch_ = 0;
    std::uint64_t seq_ = 0;
};

}  // namespace rpb
