#include "doctest.h"
#include "rpb/params.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

using namespace rpb;

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

struct Expected {
    std::uint32_t id;
    const char* name;
    double min, max, def;
    int steps;
    ParamCurve curve;
    bool list, saved;
};

// 実装の表を写さず DESIGN §4.1 から書き起こした値。うっかり変更を検出する。
const Expected kExpected[] = {
    {100, "Interval Mode", 0, 1, 0, 1, ParamCurve::Linear, true, true},
    {101, "Interval Time", 1, 200, 20, 0, ParamCurve::Exponential, false, true},
    {102, "Interval Sync", 0, 7, 2, 7, ParamCurve::Linear, true, true},
    {103, "Order", 0, 1, 0, 1, ParamCurve::Linear, true, true},
    {110, "Fade In", 0, 200, 0, 0, ParamCurve::Linear, false, true},
    {111, "Fade Out", 0, 200, 0, 0, ParamCurve::Linear, false, true},
    {120, "Bend Range", 0, 24, 2, 24, ParamCurve::Linear, false, true},
    {130, "Real Pitch", 0, 1, 0, 1, ParamCurve::Linear, true, true},
    {131, "Real Speaker", 0, 1, 0, 1, ParamCurve::Linear, true, true},
    {200, "Pitch Bend", 0, 1, 0.5, 0, ParamCurve::Linear, false, false},
    {201, "Sustain", 0, 1, 0, 1, ParamCurve::Linear, true, false},
};

bool near(double a, double b, double tolerance = 1e-9) { return std::fabs(a - b) <= tolerance; }

}  // namespace

TEST_CASE("params: 表が設計の固定値と一致する") {
    REQUIRE(paramTable().size() == sizeof(kExpected) / sizeof(kExpected[0]));
    std::size_t i = 0;
    for (const Expected& e : kExpected) {
        CAPTURE(e.id);
        const ParamInfo& p = paramTable()[i++];
        CHECK(static_cast<std::uint32_t>(p.id) == e.id);
        CHECK(std::string(p.name) == e.name);
        CHECK(p.minPlain == e.min);
        CHECK(p.maxPlain == e.max);
        CHECK(p.defaultPlain == e.def);
        CHECK(p.stepCount == e.steps);
        CHECK(p.curve == e.curve);
        CHECK(p.isList == e.list);
        CHECK(p.isSaved == e.saved);
        CHECK(findParam(e.id) == &p);
    }
}

TEST_CASE("params: 未知の ID") {
    for (std::uint32_t id : {0u, 99u, 104u, 202u, 0xffffffffu}) {
        CAPTURE(id);
        CHECK(findParam(id) == nullptr);
        const ParamId unknown = static_cast<ParamId>(id);
        double plain = 7.0;
        CHECK(clampPlain(unknown, 1.0) == 0.0);
        CHECK(normalizedToPlain(unknown, 1.0) == 0.0);
        CHECK(plainToNormalized(unknown, 1.0) == 0.0);
        CHECK(plainToText(unknown, 1.0).empty());
        CHECK_FALSE(textToPlain(unknown, "1", plain));
        CHECK(plain == 7.0);
    }
}

TEST_CASE("params: 正規化値と実値の往復") {
    for (const ParamInfo& p : paramTable()) {
        CAPTURE(p.name);
        CHECK(normalizedToPlain(p.id, 0.0) == p.minPlain);
        CHECK(normalizedToPlain(p.id, 1.0) == p.maxPlain);
        CHECK(plainToNormalized(p.id, p.minPlain) == 0.0);
        CHECK(plainToNormalized(p.id, p.maxPlain) == 1.0);
        CHECK(near(normalizedToPlain(p.id, plainToNormalized(p.id, p.defaultPlain)),
                   p.defaultPlain));
        if (p.stepCount > 0) {
            for (int s = 0; s <= p.stepCount; ++s) {
                CAPTURE(s);
                CHECK(normalizedToPlain(p.id, plainToNormalized(p.id, s)) == s);
            }
        } else {
            for (int i = 0; i <= 1000; ++i) {
                const double n = i / 1000.0;
                CAPTURE(n);
                CHECK(near(plainToNormalized(p.id, normalizedToPlain(p.id, n)), n));
            }
        }
    }
}

TEST_CASE("params: 範囲外と非数") {
    for (const ParamInfo& p : paramTable()) {
        CAPTURE(p.name);
        CHECK(clampPlain(p.id, -1000.0) == p.minPlain);
        CHECK(clampPlain(p.id, 1000.0) == p.maxPlain);
        CHECK(clampPlain(p.id, -kInf) == p.minPlain);
        CHECK(clampPlain(p.id, kInf) == p.maxPlain);
        CHECK(clampPlain(p.id, kNan) == p.defaultPlain);
        CHECK(clampPlain(p.id, p.defaultPlain) == p.defaultPlain);
        CHECK(normalizedToPlain(p.id, -0.1) == p.minPlain);
        CHECK(normalizedToPlain(p.id, 1.1) == p.maxPlain);
        CHECK(near(normalizedToPlain(p.id, kNan), p.defaultPlain));
        CHECK(plainToNormalized(p.id, -1000.0) == 0.0);
        CHECK(plainToNormalized(p.id, 1000.0) == 1.0);
    }
    CHECK(clampPlain(ParamId::BendRange, 2.4) == 2.0);
    CHECK(clampPlain(ParamId::BendRange, 2.6) == 3.0);
}

TEST_CASE("params: カーブと段の境目") {
    CHECK(near(normalizedToPlain(ParamId::IntervalTime, 0.5), std::sqrt(200.0)));
    CHECK(near(normalizedToPlain(ParamId::IntervalTime, 0.25), std::pow(200.0, 0.25)));
    CHECK(near(normalizedToPlain(ParamId::FadeIn, 0.5), 100.0));
    CHECK(near(normalizedToPlain(ParamId::PitchBend, 0.25), 0.25));
    // ペダルは 0.5 以上でオン。
    CHECK(normalizedToPlain(ParamId::Sustain, 0.499) == 0.0);
    CHECK(normalizedToPlain(ParamId::Sustain, 0.5) == 1.0);
    // 段は正規化値を等分する(VST3 の段階値と同じ割り方)。
    CHECK(normalizedToPlain(ParamId::IntervalSync, 0.124) == 0.0);
    CHECK(normalizedToPlain(ParamId::IntervalSync, 0.125) == 1.0);
}

TEST_CASE("params: ベンドの両極値") {
    CHECK(pitchBendToBipolar(0.0) == -1.0);
    CHECK(pitchBendToBipolar(0.5) == 0.0);
    CHECK(pitchBendToBipolar(0.75) == 0.5);
    CHECK(pitchBendToBipolar(1.0) == 1.0);
    CHECK(pitchBendToBipolar(-3.0) == -1.0);
    CHECK(pitchBendToBipolar(3.0) == 1.0);
    CHECK(pitchBendToBipolar(kNan) == 0.0);
}

TEST_CASE("params: Interval Sync の四分音符比") {
    const double expected[] = {1.0 / 8,  1.0 / 12, 1.0 / 16, 1.0 / 24,
                               1.0 / 32, 1.0 / 48, 1.0 / 64, 1.0 / 96};
    int i = 0;
    for (double e : expected) CHECK(intervalSyncQuarters(i++) == e);
    CHECK(intervalSyncQuarters(-1) == 1.0 / 8);
    CHECK(intervalSyncQuarters(8) == 1.0 / 96);
}

TEST_CASE("params: 文字列化") {
    CHECK(plainToText(ParamId::IntervalMode, 0) == "Time");
    CHECK(plainToText(ParamId::IntervalMode, 1) == "Sync");
    CHECK(plainToText(ParamId::IntervalTime, 20) == "20.0 ms");
    CHECK(plainToText(ParamId::IntervalTime, 1.26) == "1.3 ms");
    CHECK(plainToText(ParamId::IntervalTime, 999) == "200.0 ms");
    CHECK(plainToText(ParamId::Order, 0) == "Low First");
    CHECK(plainToText(ParamId::Order, 1) == "Press Order");
    CHECK(plainToText(ParamId::FadeIn, 0) == "0.0 ms");
    CHECK(plainToText(ParamId::FadeIn, -0.0) == "0.0 ms");
    CHECK(plainToText(ParamId::FadeOut, 12.5) == "12.5 ms");
    CHECK(plainToText(ParamId::BendRange, 2) == "\xC2\xB1" "2 st");
    CHECK(plainToText(ParamId::BendRange, 24) == "\xC2\xB1" "24 st");
    CHECK(plainToText(ParamId::RealPitch, 0) == "Off");
    CHECK(plainToText(ParamId::RealSpeaker, 1) == "On");
    CHECK(plainToText(ParamId::Sustain, 1) == "On");
    CHECK(plainToText(ParamId::PitchBend, 0) == "-1.00");
    CHECK(plainToText(ParamId::PitchBend, 0.5) == "+0.00");
    CHECK(plainToText(ParamId::PitchBend, 0.4999) == "+0.00");
    CHECK(plainToText(ParamId::PitchBend, 0.75) == "+0.50");
    CHECK(plainToText(ParamId::PitchBend, 1) == "+1.00");

    const char* sync[] = {"1/32", "1/32T", "1/64", "1/64T", "1/128", "1/128T", "1/256", "1/256T"};
    int i = 0;
    for (const char* s : sync) CHECK(plainToText(ParamId::IntervalSync, i++) == s);
}

TEST_CASE("params: 表示した文字列を読み戻すと同じ表示になる") {
    for (const ParamInfo& p : paramTable()) {
        const int points = p.stepCount > 0 ? p.stepCount : 500;
        for (int i = 0; i <= points; ++i) {
            const double plain = normalizedToPlain(p.id, static_cast<double>(i) / points);
            const std::string text = plainToText(p.id, plain);
            CAPTURE(p.name);
            CAPTURE(text);
            double back = -1.0;
            REQUIRE(textToPlain(p.id, text, back));
            CHECK(plainToText(p.id, back) == text);
            if (p.stepCount > 0) CHECK(back == plain);
        }
    }
}

TEST_CASE("params: 手入力の文字列を読む") {
    const auto parse = [](ParamId id, const char* text) {
        double plain = kNan;
        const bool ok = textToPlain(id, text, plain);
        CHECK(ok == !std::isnan(plain));
        return plain;
    };
    CHECK(parse(ParamId::IntervalTime, "20") == 20.0);
    CHECK(parse(ParamId::IntervalTime, "  12.5ms ") == 12.5);
    CHECK(parse(ParamId::IntervalTime, "12.5 MS") == 12.5);
    CHECK(parse(ParamId::IntervalTime, "+30") == 30.0);
    CHECK(parse(ParamId::IntervalTime, "0") == 1.0);
    CHECK(parse(ParamId::IntervalTime, "5000 ms") == 200.0);
    CHECK(parse(ParamId::IntervalSync, "1/64t") == 3.0);
    CHECK(parse(ParamId::IntervalMode, "sync") == 1.0);
    CHECK(parse(ParamId::Order, "press order") == 1.0);
    CHECK(parse(ParamId::BendRange, "12") == 12.0);
    CHECK(parse(ParamId::BendRange, "\xC2\xB1" "7 st") == 7.0);
    CHECK(parse(ParamId::PitchBend, "-0.5") == 0.25);
    CHECK(parse(ParamId::PitchBend, "+1") == 1.0);

    for (const char* bad : {"", "  ", "abc", "ms", "20 st", "20 ms x", "1.2.3", "nan", "inf",
                            "+-3", "1e999"}) {
        CAPTURE(bad);
        CHECK(std::isnan(parse(ParamId::IntervalTime, bad)));
    }
    for (const char* bad : {"", "1/65", "1/64TT", "1/6"}) {
        CAPTURE(bad);
        CHECK(std::isnan(parse(ParamId::IntervalSync, bad)));
    }
}
