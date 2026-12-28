#include "pitch.h"

#include <algorithm>
#include <cmath>

namespace rpb {

double noteToFrequency(int pitch, double bendSemitones) noexcept {
    return 440.0 * std::exp2((pitch - 69 + bendSemitones) / 12.0);
}

double maxFrequency(double sampleRate) noexcept { return std::min(20000.0, sampleRate * 0.45); }

double timerFrequency(double f) noexcept {
    // 16 bit のタイマは 0 を 65536 として数えるので、分周値は 1〜65536。
    const double divisor = std::clamp(std::floor(kTimerClockHz / f + 0.5), 1.0, 65536.0);
    return kTimerClockHz / divisor;
}

double beepFrequency(int pitch, double bendSemitones, bool realPitch, double sampleRate) noexcept {
    const double f = std::min(noteToFrequency(pitch, bendSemitones), maxFrequency(sampleRate));
    return realPitch ? timerFrequency(f) : f;
}

}  // namespace rpb
