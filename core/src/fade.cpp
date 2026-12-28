#include "fade.h"

#include <cmath>

namespace rpb {

namespace {

// 足し算の丸めで届き損ねて 1 サンプル延びるのを防ぐ。最小の変化量(200 ms、192 kHz)より十分小さい。
constexpr double kSnap = 1e-9;

}  // namespace

double fadeStep(double ms, double sampleRate) noexcept {
    const double samples = ms * sampleRate / 1000.0;
    return samples > 1.0 ? 1.0 / samples : 1.0;
}

double Fade::advance(double step) noexcept {
    const double rest = target_ - value_;
    value_ = std::fabs(rest) <= step + kSnap ? target_ : value_ + std::copysign(step, rest);
    return value_;
}

}  // namespace rpb
