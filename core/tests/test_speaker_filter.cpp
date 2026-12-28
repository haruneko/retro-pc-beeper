#include "doctest.h"

#include "spectrum.h"
#include "speaker_filter.h"

#include <cmath>
#include <complex>
#include <vector>

using rpb::SpeakerFilter;

namespace {

constexpr double kRates[] = {44100.0, 48000.0, 96000.0};

// 設計値(§5.2)。引数は各段の中心周波数に対する比。実装の係数とは独立に求める。
double responseDb(double highPassRatio, double lowPassRatio) {
    const std::complex<double> h(0.0, highPassRatio), l(0.0, lowPassRatio);
    const auto hp = h * h / (h * h + h / 0.71 + 1.0);
    const auto lp = 1.0 / (l * l + l / 1.5 + 1.0);
    return spectrum::toDb(std::abs(hp * lp));
}

double analogDb(double f) { return responseDb(f / 350.0, f / 3500.0); }

// §5.2 の「一般的な 2 次フィルターの式」(双一次変換)を通した後の特性。高域でアナログより落ちる。
double digitalDb(double f, double rate) {
    const auto warp = [rate](double hz) { return std::tan(spectrum::kPi * hz / rate); };
    return responseDb(warp(f) / warp(350.0), warp(f) / warp(3500.0));
}

double measuredDb(double f, double rate) {
    SpeakerFilter filter;
    filter.prepare(rate);
    std::complex<double> sum;
    double x = 1.0;
    for (int i = 0; i < 20000; ++i, x = 0.0)
        sum += filter.process(x) * std::polar(1.0, -2.0 * spectrum::kPi * f / rate * i);
    return spectrum::toDb(std::abs(sum));
}

}  // namespace

TEST_CASE("スピーカー: 6 kHz まではアナログの設計値の ±1 dB") {
    for (double rate : kRates) {
        for (double f : {50.0, 100.0, 200.0, 350.0, 500.0, 1000.0, 2000.0, 3000.0, 3500.0, 4000.0, 5000.0, 6000.0}) {
            CAPTURE(rate);
            CAPTURE(f);
            CHECK(std::fabs(measuredDb(f, rate) - analogDb(f)) <= 1.0);
        }
    }
}

TEST_CASE("スピーカー: 全域で 2 次フィルターの式どおりの特性") {
    for (double rate : kRates) {
        for (double f : {50.0, 350.0, 1000.0, 3500.0, 6000.0, 8000.0, 10000.0, 15000.0, 20000.0}) {
            CAPTURE(rate);
            CAPTURE(f);
            CHECK(std::fabs(measuredDb(f, rate) - digitalDb(f, rate)) <= 0.01);
        }
    }
}

TEST_CASE("スピーカー: 余韻は 1e-9 未満で 0 になり、その後は初回と同じ") {
    for (double rate : kRates) {
        SpeakerFilter filter;
        filter.prepare(rate);
        auto play = [&filter] {
            std::vector<double> y;
            for (int i = 0; i < 1000; ++i) y.push_back(filter.process((i / 50) % 2 ? -0.25 : 0.25));
            return y;
        };
        const std::vector<double> first = play();
        CHECK_FALSE(filter.settle());

        int n = 0;
        double last = 1.0;
        while (!filter.settle()) {
            last = filter.process(0.0);
            REQUIRE(++n < static_cast<int>(rate));
        }
        MESSAGE("rate " << rate << " 余韻 " << n * 1000.0 / rate << " ms");
        CHECK(std::fabs(last) < 1e-8);
        CHECK(n > 100);
        for (int i = 0; i < 100; ++i) CHECK(filter.process(0.0) == 0.0);
        CHECK(play() == first);
        filter.reset();
        CHECK(filter.settle());
        CHECK(play() == first);
    }
}
