#include "doctest.h"
#include "pitch.h"

#include <algorithm>
#include <cmath>

using namespace rpb;

namespace {

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

}  // namespace

TEST_CASE("pitch: 平均律とベンド") {
    CHECK(noteToFrequency(69, 0.0) == doctest::Approx(440.0).epsilon(1e-12));
    CHECK(noteToFrequency(81, 0.0) == doctest::Approx(880.0).epsilon(1e-12));
    CHECK(noteToFrequency(60, 0.0) == doctest::Approx(261.6255653005986).epsilon(1e-12));
    CHECK(noteToFrequency(0, 0.0) == doctest::Approx(8.175798915643707).epsilon(1e-12));
    CHECK(noteToFrequency(127, 0.0) == doctest::Approx(12543.853951415975).epsilon(1e-12));
    CHECK(noteToFrequency(69, 2.0) == doctest::Approx(noteToFrequency(71, 0.0)).epsilon(1e-12));
    CHECK(noteToFrequency(69, -24.0) == doctest::Approx(110.0).epsilon(1e-12));
    for (int p = 0; p < 127; ++p) {
        CHECK(std::fabs(cents(noteToFrequency(p, 0.5), noteToFrequency(p, 0.0)) - 50.0) < 1e-6);
    }
}

TEST_CASE("pitch: 上限は 20 kHz とサンプルレートの 0.45 倍の低い方") {
    CHECK(maxFrequency(96000.0) == 20000.0);
    CHECK(maxFrequency(48000.0) == 20000.0);
    CHECK(maxFrequency(44100.0) == doctest::Approx(19845.0).epsilon(1e-12));
    CHECK(maxFrequency(22050.0) == doctest::Approx(9922.5).epsilon(1e-12));
    CHECK(beepFrequency(127, 24.0, false, 48000.0) == 20000.0);
    CHECK(beepFrequency(127, 0.0, false, 22050.0) == maxFrequency(22050.0));
    // 上限に届かない音はサンプルレートによらず同じ。
    for (int p = 0; p < 128; ++p) {
        CHECK(beepFrequency(p, 0.0, false, 44100.0) == noteToFrequency(p, 0.0));
        CHECK(beepFrequency(p, 0.0, false, 192000.0) == noteToFrequency(p, 0.0));
    }
}

TEST_CASE("pitch: 下限なし") {
    CHECK(beepFrequency(0, -24.0, false, 48000.0) ==
          doctest::Approx(8.175798915643707 / 4.0).epsilon(1e-12));
}

TEST_CASE("pitch: 分周は最も近い整数") {
    // 2457600 / 440 = 5585.45 → 5585、2457600 / 1000 = 2457.6 → 2458
    CHECK(timerFrequency(440.0) == 2457600.0 / 5585.0);
    CHECK(timerFrequency(1000.0) == 2457600.0 / 2458.0);
    CHECK(timerFrequency(2457600.0 / 1234.0) == 2457600.0 / 1234.0);
    // 範囲の両端
    CHECK(timerFrequency(37.5) == 37.5);
    CHECK(timerFrequency(1.0) == 37.5);
    CHECK(timerFrequency(1.0e9) == 2457600.0);
}

TEST_CASE("pitch: 実機風の周波数") {
    CHECK(beepFrequency(69, 0.0, true, 48000.0) == 2457600.0 / 5585.0);
    // ベンドも分周の段になる: 440 * 2^(1/12) = 466.1638 → 5271.97 → 5272
    CHECK(beepFrequency(69, 1.0, true, 48000.0) == 2457600.0 / 5272.0);
    // 上限をかけた後に分周する: 20 kHz → 122.88 → 123
    CHECK(beepFrequency(127, 24.0, true, 48000.0) == 2457600.0 / 123.0);
    for (int p = 0; p <= 26; ++p) CHECK(beepFrequency(p, 0.0, true, 48000.0) == 37.5);
    CHECK(beepFrequency(27, 0.0, true, 48000.0) > 37.5);
}

TEST_CASE("pitch: 音程のずれが設計の見積もりに収まる") {
    double middle = 0.0;
    double high = 0.0;
    for (int p = 27; p <= 127; ++p) {
        const double error = std::fabs(cents(beepFrequency(p, 0.0, true, 48000.0),
                                             noteToFrequency(p, 0.0)));
        (p <= 108 ? middle : high) = std::max(p <= 108 ? middle : high, error);
    }
    MESSAGE("MIDI 27-108: " << middle << " cent, 109-127: " << high << " cent");
    // 設計の数値は小数第 1 位まで。
    CHECK(middle < 0.75);
    CHECK(high < 3.65);
}
