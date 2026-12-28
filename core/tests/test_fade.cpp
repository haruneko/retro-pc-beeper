#include "doctest.h"

#include "fade.h"

#include <initializer_list>

using rpb::Fade;
using rpb::fadeStep;

namespace {

int samplesUntil(Fade& fade, double target, double step) {
    int n = 0;
    while (fade.value() != target && n < 1000000) {
        fade.advance(step);
        ++n;
    }
    return n;
}

}  // namespace

TEST_CASE("Fade: 変化量は設定の長さの逆数で、1 サンプル未満は瞬時") {
    CHECK(fadeStep(10.0, 48000.0) == doctest::Approx(1.0 / 480.0));
    CHECK(fadeStep(0.0, 48000.0) == 1.0);
    CHECK(fadeStep(0.001, 48000.0) == 1.0);
}

TEST_CASE("Fade: 設定どおりのサンプル数で端に着く") {
    // 足し算の丸めで 1 サンプル延びないことも見る。
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (double ms : {1.0, 5.0, 10.0, 30.0, 100.0, 200.0}) {
            const double exact = ms * rate / 1000.0;
            const int whole = static_cast<int>(exact);
            const int expected = whole + (exact - whole > 1e-6 ? 1 : 0);
            const double step = fadeStep(ms, rate);
            CAPTURE(rate);
            CAPTURE(ms);
            Fade fade;
            fade.rise();
            CHECK(samplesUntil(fade, 1.0, step) == expected);
            fade.fall();
            CHECK(samplesUntil(fade, 0.0, step) == expected);
        }
    }
}

TEST_CASE("Fade: 途中で向きを変えると今の値から動き、端で止まる") {
    Fade fade;
    fade.rise();
    CHECK(fade.advance(0.25) == 0.25);
    CHECK(fade.advance(0.25) == 0.5);
    fade.fall();
    CHECK(fade.advance(0.25) == 0.25);
    CHECK(fade.advance(0.25) == 0.0);
    CHECK(fade.advance(0.25) == 0.0);
    fade.rise();
    CHECK(fade.advance(1.0) == 1.0);
    CHECK(fade.advance(0.25) == 1.0);
    fade.reset();
    CHECK(fade.advance(0.25) == 0.0);
}
