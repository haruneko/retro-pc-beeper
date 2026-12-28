#include "doctest.h"

#include "spectrum.h"
#include "square_osc.h"

#include <algorithm>
#include <cmath>
#include <vector>

using rpb::SquareOsc;

namespace {

constexpr double kRates[] = {44100.0, 48000.0, 96000.0};

SquareOsc makeOsc() {
    SquareOsc osc;
    osc.prepare();
    osc.reset();
    return osc;
}

std::vector<double> steady(double freq, double rate, std::size_t n = 1u << 15) {
    SquareOsc osc = makeOsc();
    osc.jumpGain(1.0);
    for (int i = 0; i < 2048; ++i) osc.next(freq / rate);
    std::vector<double> x(n);
    for (double& v : x) v = osc.next(freq / rate);
    return x;
}

double maxDiff(const std::vector<double>& x) {
    double m = 0.0;
    for (std::size_t i = 1; i < x.size(); ++i) m = std::max(m, std::fabs(x[i] - x[i - 1]));
    return m;
}

}  // namespace

TEST_CASE("矩形波: 20 kHz 以下の折り返しは基音比 -70 dB 以下") {
    std::vector<double> freqs;
    for (double note : {24.0, 60.0, 84.0, 96.0, 101.0, 108.0, 115.0, 119.0, 122.0, 125.0, 126.0, 127.0, 129.0})
        freqs.push_back(spectrum::midiToHz(note));
    freqs.push_back(17000.0);
    freqs.push_back(19990.0);  // ベンドで届く上限付近
    for (double rate : kRates) {
        double worst = -999.0, worstFreq = 0.0;
        for (double f : freqs) {
            const double db = spectrum::worstNonHarmonicDb(steady(f, rate), f, rate);
            CAPTURE(rate);
            CAPTURE(f);
            CHECK(db <= -70.0);
            if (db > worst) worst = db, worstFreq = f;
        }
        MESSAGE("rate " << rate << " 折り返しの最悪 " << worst << " dB @ " << worstFreq << " Hz");
    }
}

TEST_CASE("矩形波: 17 kHz 付近までの奇数倍音は理想の矩形波から 1 dB 以内") {
    for (double rate : kRates) {
        double worst = 0.0, worstFreq = 0.0;
        for (double f : {261.6256, 1000.0, 1046.5023, 3400.0, 17000.0 / 3.0, 5587.6517, 8372.0181, 12543.8540, 17000.0}) {
            const std::vector<double> x = steady(f, rate);
            for (int k = 1; k * f <= 17001.0; k += 2) {
                const double db = spectrum::toDb(spectrum::amplitudeAt(x, k * f, rate) / (4.0 / (spectrum::kPi * k)));
                CAPTURE(rate);
                CAPTURE(f);
                CAPTURE(k);
                CHECK(std::fabs(db) <= 1.0);
                if (std::fabs(db) > std::fabs(worst)) worst = db, worstFreq = k * f;
            }
        }
        MESSAGE("rate " << rate << " 倍音のずれの最大 " << worst << " dB @ " << worstFreq << " Hz");
    }
}

TEST_CASE("矩形波: デューティ 50%(直流と偶数倍音が -60 dB 以下)") {
    for (double rate : kRates) {
        for (double note : {48.0, 69.0, 100.0}) {
            const double f = spectrum::midiToHz(note);
            const std::vector<double> x = steady(f, rate);
            const double base = spectrum::amplitudeAt(x, f, rate);
            for (int k = 0; k <= 8 && k * f < 20000.0; k += 2) {
                CAPTURE(note);
                CAPTURE(k);
                CHECK(spectrum::toDb(spectrum::amplitudeAt(x, k * f, rate) / base) <= -60.0);
            }
        }
    }
}

TEST_CASE("測定の小道具: 素の矩形波の折り返しを見つけられる") {
    const double inc = spectrum::midiToHz(127.0) / 44100.0;
    std::vector<double> x(1u << 15);
    double phase = 0.0;
    for (double& v : x) {
        v = phase < 0.5 ? 1.0 : -1.0;
        phase += inc;
        phase -= std::floor(phase);
    }
    const double db = spectrum::worstNonHarmonicDb(x, inc * 44100.0, 44100.0);
    CHECK(db > -11.0);
    CHECK(db < -9.0);
}

TEST_CASE("矩形波: 低い音の平らな部分はゲインそのもの") {
    SquareOsc osc = makeOsc();
    osc.jumpGain(0.25);
    double v = 0.0;
    for (int i = 0; i < 100; ++i) v = osc.next(1e-6);
    CHECK(v == 0.25);
}

TEST_CASE("矩形波: 鳴り始めの段差は 16 サンプル遅れ、中央を境に対称") {
    SquareOsc osc = makeOsc();
    osc.jumpGain(1.0);
    std::vector<double> x(33);
    for (double& v : x) v = osc.next(1e-6);
    CHECK(x[0] == doctest::Approx(0.0).epsilon(1e-3));
    CHECK(x[16] == doctest::Approx(0.5).epsilon(1e-9));
    for (std::size_t i = 1; i <= 16; ++i) CHECK(x[16 - i] + x[16 + i] == doctest::Approx(1.0).epsilon(1e-9));
    CHECK(x[32] == 1.0);
}

TEST_CASE("矩形波: 1 ms ごとに音程が変わっても位相は連続し、飛びは定常時を超えない") {
    const double rate = 44100.0;
    const double notes[] = {60.0, 64.0, 67.0, 84.0, 96.0};
    // 差は段差の小数位置で変わる。位置をほぼ網羅するまで長く測らないと定常時の最大を低く見誤る。
    double limit = 0.0;
    for (double n : notes) limit = std::max(limit, maxDiff(steady(spectrum::midiToHz(n), rate, 1u << 20)));

    SquareOsc osc = makeOsc();
    osc.jumpGain(1.0);
    std::vector<double> x;
    double expected = 0.0;
    for (int i = 0; i < 44100; ++i) {
        const double inc = spectrum::midiToHz(notes[(i / 44) % 5]) / rate;
        x.push_back(osc.next(inc));
        expected += inc;
        expected -= std::floor(expected);
        double d = std::fabs(osc.phase() - expected);
        d = std::min(d, 1.0 - d);
        REQUIRE(d < 1e-9);
    }
    const double got = maxDiff(x);
    MESSAGE("隣り合う差の最大: 切り替え時 " << got << " / 定常時 " << limit);
    CHECK(got <= limit);
}

TEST_CASE("矩形波: ゲインの飛びと位相の戻しも、鳴り始めと同じ形の段差になる") {
    const auto record = [](SquareOsc& osc) {
        std::vector<double> x(40);
        for (double& v : x) v = osc.next(1e-6);
        return x;
    };
    SquareOsc osc = makeOsc();
    osc.jumpGain(1.0);
    const std::vector<double> rise = record(osc);  // 0 → 1

    osc.jumpGain(0.0);
    const std::vector<double> fall = record(osc);  // 1 → 0

    osc.jumpGain(1.0);
    while (osc.phase() < 0.6) osc.next(0.01);
    record(osc);  // 谷で前の段差の余韻を出し切る
    osc.restartPhase();
    CHECK(osc.phase() == 0.0);
    const std::vector<double> restart = record(osc);  // -1 → 1

    for (std::size_t i = 0; i < rise.size(); ++i) {
        CHECK(std::fabs(fall[i] - (1.0 - rise[i])) < 1e-12);
        CHECK(std::fabs(restart[i] - (2.0 * rise[i] - 1.0)) < 1e-12);
    }
}

TEST_CASE("矩形波: slideGain は段差にならず、そのまま直線で出る") {
    SquareOsc osc = makeOsc();
    std::vector<double> x;
    for (int i = 0; i < 100; ++i) {
        osc.slideGain(i / 100.0);
        x.push_back(osc.next(1e-6));
    }
    for (int i = 0; i < 84; ++i) CHECK(x[static_cast<std::size_t>(i) + 16] == i / 100.0);
}

TEST_CASE("矩形波: ゲインが 0 になって 32 サンプル後から厳密に 0") {
    for (double f : {100.0, 5000.0, 12543.85, 19990.0}) {
        for (int length = 1; length < 80; ++length) {
            for (bool jump : {true, false}) {
                SquareOsc osc = makeOsc();
                CHECK(osc.isDrained());
                osc.jumpGain(0.2512);
                for (int i = 0; i < length; ++i) osc.next(f / 44100.0);
                if (jump) osc.jumpGain(0.0);
                else osc.slideGain(0.0);
                for (int i = 0; i < SquareOsc::kTailSamples; ++i) {
                    CHECK_FALSE(osc.isDrained());
                    osc.next(f / 44100.0);
                }
                CHECK(osc.isDrained());
                for (int i = 0; i < 100; ++i) REQUIRE(osc.next(f / 44100.0) == 0.0);
                CHECK(osc.isDrained());
            }
        }
    }
}

TEST_CASE("矩形波: 余韻の後と reset の後は、初回とビット単位で同じに鳴る") {
    SquareOsc osc = makeOsc();
    auto play = [&osc] {
        std::vector<double> x;
        osc.restartPhase();
        osc.jumpGain(1.0);
        for (int i = 0; i < 1000; ++i) x.push_back(osc.next(0.0123));
        return x;
    };
    const std::vector<double> first = play();
    osc.jumpGain(0.0);
    for (int i = 0; i < 45; ++i) osc.next(0.0123);
    CHECK(play() == first);
    osc.reset();
    CHECK(osc.isDrained());
    CHECK(play() == first);
}

TEST_CASE("矩形波: 段差がちょうどサンプル上に乗る進み量でも乱れない") {
    // 周期 8 サンプル。補正が正しければ 1 周期ごとに同じ値を繰り返し、直流が無い。
    const std::vector<double> x = steady(6000.0, 48000.0, 64);
    double sum = 0.0;
    for (std::size_t i = 0; i < 8; ++i) sum += x[i];
    CHECK(std::fabs(sum) < 1e-9);
    for (std::size_t i = 8; i < x.size(); ++i) CHECK(x[i] == doctest::Approx(x[i - 8]).epsilon(1e-9));
}
