#include "square_osc.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace rpb {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kCutoff = 0.9;  // ナイキスト比
constexpr double kBeta = 9.0;

double besselI0(double x) {
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 100; ++k) {
        const double r = x / (2.0 * k);
        term *= r * r;
        sum += term;
    }
    return sum;
}

}  // namespace

void SquareOsc::prepare() {
    const auto kernel = [](std::size_t i) {
        const double t = static_cast<double>(i) / kOversample - kHalf;
        const double r = t / kHalf;
        const double a = kPi * kCutoff * t;
        const double sinc = t == 0.0 ? 1.0 : std::sin(a) / a;
        return sinc * besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - r * r)));
    };
    double previous = kernel(0);
    step_[0] = 0.0;
    for (std::size_t i = 1; i < step_.size(); ++i) {
        const double h = kernel(i);
        step_[i] = step_[i - 1] + 0.5 * (previous + h);
        previous = h;
    }
    // 端がちょうど 0 と 1 になるので、補正は 32 サンプルで厳密に終わる。
    const double total = step_.back();
    for (double& s : step_) s /= total;
}

void SquareOsc::reset() {
    ring_.fill(0.0);
    now_ = 0;
    tail_ = 0;
    phase_ = 0.0;
    gain_ = 0.0;
}

void SquareOsc::restartPhase() {
    addStep(0.0, (1.0 - level()) * gain_);
    phase_ = 0.0;
}

void SquareOsc::jumpGain(double gain) {
    addStep(0.0, level() * (gain - gain_));
    gain_ = gain;
}

void SquareOsc::slideGain(double gain) { gain_ = gain; }

double SquareOsc::next(double phaseInc) {
    if (gain_ != 0.0) tail_ = kTailSamples;
    else if (tail_ > 0) --tail_;

    ring_[static_cast<std::size_t>(now_)] += level() * gain_;

    const double before = phase_;
    phase_ += phaseInc;
    if (before < 0.5 && phase_ >= 0.5) {
        addStep((0.5 - before) / phaseInc, -2.0 * gain_);
    } else if (phase_ >= 1.0) {
        addStep((1.0 - before) / phaseInc, 2.0 * gain_);
        phase_ -= 1.0;
    }

    double& slot = ring_[static_cast<std::size_t>((now_ - kLatencySamples) & kRingMask)];
    const double out = slot;
    slot = 0.0;
    now_ = (now_ + 1) & kRingMask;
    return out;
}

void SquareOsc::addStep(double position, double amount) {
    if (amount == 0.0) return;
    // 除算の丸めで 1 をわずかに超えることがある。
    position = std::min(std::max(position, 0.0), 1.0);
    const double start = (1.0 - position) * kOversample;
    const int index = std::min(static_cast<int>(start), kOversample - 1);
    const double a = start - index;
    for (int k = 0; k < kTaps; ++k) {
        const int offset = k - kHalf + 1;  // 今のサンプルから見た位置
        const std::size_t i = static_cast<std::size_t>(index + k * kOversample);
        const double smooth = (1.0 - a) * step_[i] + a * step_[i + 1];
        // 差は補間の後に引く。差の表を補間すると段差をまたぐ区間で大きく誤る。
        const bool passed = offset > 0 || (offset == 0 && position == 0.0);
        ring_[static_cast<std::size_t>((now_ + offset) & kRingMask)] += amount * (smooth - (passed ? 1.0 : 0.0));
    }
}

}  // namespace rpb
