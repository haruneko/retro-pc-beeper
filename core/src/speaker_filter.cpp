#include "speaker_filter.h"

#include <cmath>
#include <initializer_list>

namespace rpb {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kHighPassHz = 350.0;
constexpr double kHighPassQ = 0.71;
constexpr double kLowPassHz = 3500.0;
constexpr double kLowPassQ = 1.5;
constexpr double kSilence = 1e-9;

}  // namespace

void SpeakerFilter::prepare(double sampleRate) {
    // RBJ Audio EQ Cookbook の式。sign は通過域側の向き(ローパス +1、ハイパス -1)。
    const auto design = [sampleRate](double freq, double q, double sign) {
        const double w = 2.0 * kPi * freq / sampleRate;
        const double c = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        Biquad f;
        f.b0 = (1.0 - sign * c) / 2.0 / a0;
        f.b1 = sign * 2.0 * f.b0;
        f.b2 = f.b0;
        f.a1 = -2.0 * c / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    };
    highPass_ = design(kHighPassHz, kHighPassQ, -1.0);
    lowPass_ = design(kLowPassHz, kLowPassQ, 1.0);
}

void SpeakerFilter::reset() {
    highPass_.z1 = highPass_.z2 = 0.0;
    lowPass_.z1 = lowPass_.z2 = 0.0;
}

double SpeakerFilter::process(double x) { return lowPass_.process(highPass_.process(x)); }

bool SpeakerFilter::settle() {
    for (double z : {highPass_.z1, highPass_.z2, lowPass_.z1, lowPass_.z2})
        if (!(std::fabs(z) < kSilence)) return false;
    reset();
    return true;
}

double SpeakerFilter::Biquad::process(double x) {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
}

}  // namespace rpb
