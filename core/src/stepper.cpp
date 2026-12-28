#include "stepper.h"

#include <cmath>

namespace rpb {

namespace {

// 非数も 1 に落とす。
double atLeastOne(double samples) noexcept { return samples > 1.0 ? samples : 1.0; }

}  // namespace

double intervalFromMs(double ms, double sampleRate) noexcept {
    return atLeastOne(ms * sampleRate / 1000.0);
}

double intervalFromTempo(double quarterRatio, double bpm, double sampleRate) noexcept {
    return atLeastOne(quarterRatio * 60.0 / bpm * sampleRate);
}

void Stepper::start(const NoteSet& notes, Order order, double interval) noexcept {
    k_ = 0;
    next_ = interval;
    select(notes, order, true);
}

void Stepper::advance(const NoteSet& notes, Order order, double interval) noexcept {
    // 端数を捨てないよう、k ではなく前の時刻に足す。
    // 整数ぶんを両方から引くのは、値を小さく保って丸め誤差を溜めないため。
    const double whole = std::floor(next_);
    k_ -= static_cast<std::int64_t>(whole);
    next_ = next_ - whole + interval;
    select(notes, order, false);
}

void Stepper::select(const NoteSet& notes, Order order, bool fromHead) noexcept {
    const auto key = [&](int p) {
        return order == Order::LowFirst ? static_cast<std::uint64_t>(p) : notes.seq(p);
    };
    const std::uint64_t current = order == Order::LowFirst ? static_cast<std::uint64_t>(pitch_) : seq_;

    int head = -1;
    int following = -1;
    for (int p = 0; p < NoteSet::kNumPitches; ++p) {
        if (!notes.contains(p)) continue;
        if (head < 0 || key(p) < key(head)) head = p;
        if (key(p) > current && (following < 0 || key(p) < key(following))) following = p;
    }

    const int chosen = (fromHead || following < 0) ? head : following;
    if (chosen < 0) return;
    pitch_ = chosen;
    seq_ = notes.seq(chosen);
}

}  // namespace rpb
