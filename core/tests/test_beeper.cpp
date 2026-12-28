#include "doctest.h"

#include "alloc_counter.h"
#include "rpb/beeper.h"
#include "spectrum.h"
#include "speaker_filter.h"
#include "square_osc.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
#include <vector>

using rpb::Beeper;
using rpb::ParamId;
using spectrum::midiToHz;

namespace {

constexpr double kRate = 44100.0;
constexpr double kLevel = 0.2512;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

using Signal = std::vector<float>;

struct Event {
    int at;
    std::function<void(Beeper&)> apply;
};
using Events = std::vector<Event>;  // 位置の早い順

Event on(int at, int pitch) { return {at, [=](Beeper& b) { b.noteOn(pitch); }}; }
Event off(int at, int pitch) { return {at, [=](Beeper& b) { b.noteOff(pitch); }}; }
Event set(int at, ParamId id, double v) { return {at, [=](Beeper& b) { b.setParam(id, v); }}; }
Event bend(int at, double v) { return {at, [=](Beeper& b) { b.setBend(v); }}; }
Event pedal(int at, bool v) { return {at, [=](Beeper& b) { b.setPedal(v); }}; }
Event tempo(int at, double v) { return {at, [=](Beeper& b) { b.setTempo(v); }}; }

// 接続部と同じ手順: ホストのブロックごとに、変更の手前まで render してから適用する。
Signal play(Beeper& b, const Events& events, int total, int block = 512) {
    Signal out(static_cast<std::size_t>(total), 9.0f);
    std::size_t next = 0;
    for (int start = 0; start < total; start += block) {
        const int end = std::min(start + block, total);
        int pos = start;
        for (; next < events.size() && events[next].at < end; ++next) {
            b.render(out.data() + pos, events[next].at - pos);
            pos = events[next].at;
            events[next].apply(b);
        }
        b.render(out.data() + pos, end - pos);
    }
    return out;
}

Signal play(const Events& events, int total, int block = 512, double rate = kRate) {
    Beeper b;
    b.prepare(rate);
    b.reset();
    return play(b, events, total, block);
}

// 期待する波形を、区間の長さと周波数を手で並べて作る。状態遷移と時計を中核と共有しない。
class Expected {
public:
    explicit Expected(double rate = kRate) : rate_(rate) {
        osc_.prepare();
        osc_.reset();
    }
    Expected& rest(int n) {
        for (int i = 0; i < n; ++i) push(0.0);
        return *this;
    }
    Expected& start() {
        osc_.restartPhase();
        return gain(1.0);
    }
    Expected& gain(double g) {
        osc_.jumpGain(g * kLevel);
        return *this;
    }
    Expected& tone(double hz, int n) {
        for (int i = 0; i < n; ++i) push(hz);
        return *this;
    }
    // from は直前のサンプルのゲイン。n サンプル目で to に着く。
    Expected& fade(double from, double to, double hz, int n) {
        for (int i = 1; i <= n; ++i) {
            osc_.slideGain(kLevel * (from + (to - from) * i / n));
            push(hz);
        }
        return *this;
    }
    // notes を interval ごとに回す。n 回目の切り替えは n × interval の切り上げ(1e-7 は積の丸めの分)。
    Expected& cycle(const std::vector<int>& notes, double interval, int total) {
        int turn = 0;
        for (int k = 0; k < total; ++k) {
            while (k >= std::ceil((turn + 1) * interval - 1e-7)) ++turn;
            push(midiToHz(notes[static_cast<std::size_t>(turn) % notes.size()]));
        }
        return *this;
    }
    const std::vector<double>& signal() const { return out_; }
    std::size_t size() const { return out_.size(); }

private:
    void push(double hz) { out_.push_back(osc_.next(hz / rate_)); }
    double rate_;
    rpb::SquareOsc osc_;
    std::vector<double> out_;
};

// 切り替えが 1 サンプルずれると 1e-3 以上の差になる。1e-6 は float への丸めと式の違いの分。
void checkSame(const Signal& got, const Expected& expected) {
    REQUIRE(got.size() == expected.size());
    double worst = 0.0;
    std::size_t first = got.size();
    for (std::size_t i = 0; i < got.size(); ++i) {
        const double d = std::fabs(static_cast<double>(got[i]) - expected.signal()[i]);
        worst = std::max(worst, d);
        if (d > 1e-6 && first == got.size()) first = i;
    }
    CAPTURE(first);
    CHECK(worst <= 1e-6);
}

bool allZero(const Signal& x) {
    return std::all_of(x.begin(), x.end(), [](float v) { return v == 0.0f; });
}

std::vector<double> toDouble(const Signal& x, std::size_t from, std::size_t n) {
    std::vector<double> y;
    for (std::size_t i = from; i < from + n; ++i) y.push_back(static_cast<double>(x[i]));
    return y;
}

double maxDiff(const Signal& x, std::size_t from) {
    double m = 0.0;
    for (std::size_t i = from + 1; i < x.size(); ++i)
        m = std::max(m, std::fabs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
    return m;
}

// 設定・演奏のすべての経路を 1 度は通る列。
Events busyScore() {
    return {on(3, 67), on(3, 60), on(3, 64),
            set(700, ParamId::IntervalTime, 1.3),
            on(1500, 72), bend(1777, 0.37), off(2001, 60),
            set(2500, ParamId::Order, 1.0),
            set(3000, ParamId::RealPitch, 1.0), set(3333, ParamId::RealSpeaker, 1.0),
            set(4000, ParamId::IntervalMode, 1.0), set(4000, ParamId::IntervalSync, 7.0),
            tempo(4097, 173.21),
            set(5000, ParamId::FadeOut, 7.7), set(5000, ParamId::FadeIn, 3.1),
            off(6000, 64), off(6000, 67), off(6000, 72),
            on(6100, 90), bend(6111, -1.0), off(6200, 90), on(6200, 95),
            pedal(7000, true), off(7100, 95), on(7200, 40), pedal(7300, false), off(7400, 40),
            set(9000, ParamId::RealSpeaker, 0.0),
            on(12000, 127), set(12010, ParamId::BendRange, 24.0), bend(12011, 1.0),
            off(13000, 127)};
}

}  // namespace

TEST_CASE("何も押していなければ、渡された範囲を全部 0 で埋める") {
    std::array<float, 66> buf;
    buf.fill(1.0f);
    rpb::Beeper beeper;
    beeper.render(buf.data() + 1, 64);
    CHECK(std::all_of(buf.begin() + 1, buf.end() - 1, [](float x) { return x == 0.0f; }));
    CHECK(buf.front() == 1.0f);
    CHECK(buf.back() == 1.0f);
}

TEST_CASE("Beeper: 遅れは矩形波の遅れと同じ") {
    CHECK(Beeper::kLatencySamples == 16);
    CHECK(Beeper::kLatencySamples == rpb::SquareOsc::kLatencySamples);
}

TEST_CASE("Beeper: 1 音なら 10 秒間鳴りっぱなしで周期が乱れない") {
    const int n = 441000;
    checkSame(play({on(0, 69)}, n), Expected().start().tone(440.0, n));
}

TEST_CASE("Beeper: 初期値は 20 ms、低い音から。同じ位置なら届いた順に関係なく最低音から") {
    const int n = 44100;
    checkSame(play({on(100, 67), on(100, 64), on(100, 60)}, n),
              Expected().rest(100).start().cycle({60, 64, 67}, 882.0, n - 100));
}

TEST_CASE("Beeper: 時間指定 1 / 20 / 200 ms の切り替え位置") {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (double ms : {1.0, 20.0, 200.0}) {
            CAPTURE(rate);
            CAPTURE(ms);
            const int n = static_cast<int>(rate);
            checkSame(play({set(0, ParamId::IntervalTime, ms), on(0, 60), on(0, 76), on(0, 91)}, n, 512, rate),
                      Expected(rate).start().cycle({60, 76, 91}, ms * rate / 1000.0, n));
        }
    }
}

TEST_CASE("Beeper: テンポ同期 8 種。テンポが来ないか無効なら 120") {
    const double quarters[] = {1.0 / 8, 1.0 / 12, 1.0 / 16, 1.0 / 24, 1.0 / 32, 1.0 / 48, 1.0 / 64, 1.0 / 96};
    const auto check = [&](const Events& tempos, double bpm) {
        for (int i = 0; i < 8; ++i) {
            CAPTURE(bpm);
            CAPTURE(i);
            Events e = tempos;
            for (const Event& v : {set(0, ParamId::IntervalMode, 1.0), set(0, ParamId::IntervalSync, i), on(0, 60), on(0, 67)})
                e.push_back(v);
            checkSame(play(e, 20000), Expected().start().cycle({60, 67}, quarters[i] * 60.0 / bpm * kRate, 20000));
        }
    };
    check({}, 120.0);
    check({tempo(0, 0.0), tempo(0, -5.0), tempo(0, kNaN), tempo(0, kInf)}, 120.0);
    check({tempo(0, 87.3)}, 87.3);
    check({tempo(0, 87.3), tempo(0, 0.0)}, 87.3);
    check({tempo(0, 240.0)}, 240.0);
}

TEST_CASE("Beeper: 押した順。再打鍵で順番は動かない") {
    const Events press = {set(0, ParamId::Order, 1.0), on(0, 67), on(0, 60), on(0, 64)};
    checkSame(play(press, 10000), Expected().start().cycle({67, 60, 64}, 882.0, 10000));
    Events again = press;
    again.push_back(on(100, 67));
    again.push_back(off(200, 67));
    CHECK(play(again, 10000) == play(press, 10000));
}

TEST_CASE("Beeper: 128 音すべてで一巡する") {
    Events e = {set(0, ParamId::IntervalTime, 1.0)};
    std::vector<int> notes;
    for (int p = 0; p < 128; ++p) {
        e.push_back(on(0, 127 - p));
        notes.push_back(p);
    }
    checkSame(play(e, 12000), Expected().start().cycle(notes, 44.1, 12000));
}

TEST_CASE("Beeper: 鳴り始めの位置を変えても、鳴り始めからの音は同じ") {
    const auto phrase = [](int at) {
        return play({set(0, ParamId::IntervalMode, 1.0), on(at, 60), on(at, 67), off(at + 5000, 60), off(at + 5000, 67)}, at + 6000);
    };
    const Signal base = phrase(0);
    for (int at : {1, 511, 512, 12345}) {
        const Signal shifted = phrase(at);
        CHECK(allZero(Signal(shifted.begin(), shifted.begin() + at)));
        CHECK(Signal(shifted.begin() + at, shifted.end()) == base);
    }
}

TEST_CASE("Beeper: 隙間なく並んだ音は遅れず鳴り、時計も 0 から始まる") {
    const auto expected = Expected().start().tone(midiToHz(60), 300).cycle({62, 65}, 882.0, 5000);
    checkSame(play({on(0, 60), off(300, 60), on(300, 65), on(300, 62)}, 5300), expected);
    checkSame(play({on(0, 60), on(300, 65), on(300, 62), off(300, 60)}, 5300), expected);
    checkSame(play({on(0, 60), on(300, 65), off(300, 60), on(300, 62)}, 5300), expected);
}

TEST_CASE("Beeper: 音程を共有する和音が隙間なく並んでも、届いた順に関係なく鳴らし直す") {
    // 64 が鳴っている区間の途中で {60,64} → {60,67}
    const auto expected = Expected().start().tone(midiToHz(60), 882).tone(midiToHz(64), 20).cycle({60, 67}, 882.0, 5000);
    const Events head = {on(0, 60), on(0, 64)};
    std::vector<int> order = {0, 1, 2, 3};
    const Event changes[] = {off(902, 60), off(902, 64), on(902, 60), on(902, 67)};
    do {
        Events e = head;
        for (int i : order) e.push_back(changes[i]);
        CAPTURE(order[0]); CAPTURE(order[1]); CAPTURE(order[2]); CAPTURE(order[3]);
        checkSame(play(e, 5902), expected);
    } while (std::next_permutation(order.begin(), order.end()));

    // 押した順でも、並びは新しいオンの順だけで決まる
    const auto pressed = Expected().start().tone(midiToHz(60), 300).cycle({67, 60}, 882.0, 5000);
    const Event order1 = set(0, ParamId::Order, 1.0);
    checkSame(play({order1, on(0, 60), off(300, 60), on(300, 67), on(300, 60)}, 5300), pressed);
    checkSame(play({order1, on(0, 60), on(300, 67), on(300, 60), off(300, 60)}, 5300), pressed);
    // 前の音が 1 つでも残れば鳴らし直さない。前からの重なりも、ペダルで保たれた音も残った音
    const auto kept = Expected().start().tone(midiToHz(60), 882).tone(midiToHz(67), 882);
    checkSame(play({on(0, 60), on(10, 60), on(300, 67), on(300, 60), off(300, 60)}, 1764), kept);
    checkSame(play({on(0, 60), pedal(10, true), on(300, 67), on(300, 60), off(300, 60)}, 1764), kept);
    checkSame(play({on(0, 60), pedal(10, true), off(300, 60), on(300, 67), on(300, 60)}, 1764), kept);
}

TEST_CASE("Beeper: 切り替えと同じ位置で鳴らし直しても 2 回進まない") {
    checkSame(play({on(0, 60), off(882, 60), on(882, 62), on(882, 65)}, 5882),
              Expected().start().tone(midiToHz(60), 882).cycle({62, 65}, 882.0, 5000));
}

TEST_CASE("Beeper: 前からの音が残っていれば鳴らし直さない") {
    checkSame(play({on(0, 60), on(0, 64), off(300, 60), on(300, 67)}, 4 * 882),
              Expected().start().tone(midiToHz(60), 882).tone(midiToHz(64), 882).tone(midiToHz(67), 882).tone(midiToHz(64), 882));
    // 新しい音が入った後で古い音が離れた場合も、全員が新しいわけではない。
    checkSame(play({on(0, 60), on(300, 67), off(301, 60)}, 2 * 882),
              Expected().start().tone(midiToHz(60), 882).tone(midiToHz(67), 882));
}

TEST_CASE("Beeper: 隙間が 1 サンプルでもあれば無音からの鳴り始めになる") {
    checkSame(play({on(0, 60), off(300, 60), on(301, 62)}, 1301),
              Expected().start().tone(midiToHz(60), 300).gain(0.0).rest(1).start().tone(midiToHz(62), 1000));
}

TEST_CASE("Beeper: 和音が変わっても今の区間は守る") {
    // 足す
    checkSame(play({on(0, 60), on(500, 55), on(500, 64)}, 4 * 882),
              Expected().start().tone(midiToHz(60), 882).tone(midiToHz(64), 882).tone(midiToHz(55), 882).tone(midiToHz(60), 882));
    // 鳴っている音を離す
    checkSame(play({on(0, 60), on(0, 64), off(500, 60)}, 3 * 882),
              Expected().start().tone(midiToHz(60), 882).tone(midiToHz(64), 2 * 882));
}

TEST_CASE("Beeper: 設定とテンポの変更は次の区間から") {
    checkSame(play({on(0, 60), on(0, 64), set(500, ParamId::IntervalTime, 10.0)}, 882 + 3 * 441),
              Expected().start().tone(midiToHz(60), 882).tone(midiToHz(64), 441).tone(midiToHz(60), 441).tone(midiToHz(64), 441));
    // 1/64 は 120 BPM で 1378.125 サンプル、240 BPM で 689.0625 サンプル。
    checkSame(play({on(0, 60), on(0, 64), set(500, ParamId::IntervalMode, 1.0), tempo(1000, 240.0)}, 882 + 1379 + 689),
              Expected().start().tone(midiToHz(60), 882).tone(midiToHz(64), 1379).tone(midiToHz(60), 689));
    checkSame(play({on(0, 64), on(1, 60), on(2, 67), set(500, ParamId::Order, 1.0)}, 3 * 882),
              Expected().start().tone(midiToHz(64), 882).tone(midiToHz(60), 882).tone(midiToHz(67), 882));
}

TEST_CASE("Beeper: 同じ音程の重なりは 1 音で、全部離されたら消える") {
    checkSame(play({off(0, 60), on(0, 60), on(100, 60), off(200, 60), off(1000, 60)}, 2000),
              Expected().start().tone(midiToHz(60), 1000).gain(0.0).rest(1000));
}

TEST_CASE("Beeper: 範囲外の音程は無視する") {
    CHECK(allZero(play({on(0, -1), on(0, 128), off(0, 200)}, 100)));
}

TEST_CASE("Beeper: 一番低い音と一番短い切り替えでも有限") {
    for (double speaker : {0.0, 1.0}) {
        const Signal x = play({set(0, ParamId::IntervalTime, 1.0), set(0, ParamId::BendRange, 24.0),
                               set(0, ParamId::RealSpeaker, speaker), bend(0, -1.0), on(0, 0), on(0, 1)}, 44100);
        CHECK(std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v) && std::fabs(v) < 1.0f; }));
        CHECK_FALSE(allZero(x));
    }
}

TEST_CASE("Beeper: ベンドは区間の途中でも即時に効く") {
    const double hz = midiToHz(60);
    checkSame(play({on(0, 60), bend(100, 1.0), bend(300, -1.0), bend(500, 0.0), bend(600, 5.0), bend(700, kNaN)}, 900),
              Expected().start().tone(hz, 100).tone(midiToHz(62), 200).tone(midiToHz(58), 200).tone(hz, 100).tone(midiToHz(62), 300));
    checkSame(play({bend(0, 0.5), on(0, 60), set(100, ParamId::BendRange, 12.0), set(300, ParamId::BendRange, 99.0)}, 600),
              Expected().start().tone(midiToHz(61), 100).tone(midiToHz(66), 200).tone(midiToHz(72), 300));
}

TEST_CASE("Beeper: ペダルで保ち、上げると消える") {
    const double hz = midiToHz(60);
    checkSame(play({pedal(0, true), on(0, 60), off(100, 60), pedal(500, false)}, 1000),
              Expected().start().tone(hz, 500).gain(0.0).rest(500));
    checkSame(play({pedal(0, true), on(0, 60), off(100, 60), on(200, 60), pedal(500, false), off(700, 60)}, 1000),
              Expected().start().tone(hz, 700).gain(0.0).rest(300));
}

TEST_CASE("Beeper: パラメータとして来たベンドとペダルも同じに効く") {
    CHECK(play({on(0, 60), set(100, ParamId::PitchBend, 0.75), set(200, ParamId::Sustain, 1.0), off(300, 60), set(400, ParamId::Sustain, 0.0)}, 600) ==
          play({on(0, 60), bend(100, 0.5), pedal(200, true), off(300, 60), pedal(400, false)}, 600));
}

TEST_CASE("Beeper: 範囲外の設定は丸め、未知の ID は無視する") {
    const auto with = [](double ms) { return play({set(0, ParamId::IntervalTime, ms), on(0, 60), on(0, 67)}, 20000); };
    CHECK(with(-3.0) == with(1.0));
    CHECK(with(1e9) == with(200.0));
    CHECK(play({set(0, static_cast<ParamId>(999), 1.0), on(0, 60), on(0, 67)}, 20000) == with(20.0));
}

TEST_CASE("Beeper: 平らな部分は -12 dBFS、直流と偶数倍音は -60 dB 以下、折り返しは -70 dB 以下") {
    const Signal low = play({on(0, 24)}, 44100);
    CHECK(*std::max_element(low.begin() + 100, low.end()) < 0.2512f * 1.26f);
    CHECK(low[200] == doctest::Approx(kLevel).epsilon(1e-6));
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (int note : {60, 101, 127}) {
            CAPTURE(rate);
            CAPTURE(note);
            const std::vector<double> x = toDouble(play({on(0, note)}, 4096 + 32768, 512, rate), 4096, 32768);
            const double base = spectrum::amplitudeAt(x, midiToHz(note), rate);
            CHECK(spectrum::toDb(spectrum::amplitudeAt(x, 0.0, rate) / base) <= -60.0);
            CHECK(spectrum::toDb(spectrum::amplitudeAt(x, 2.0 * midiToHz(note), rate) / base) <= -60.0);
            CHECK(spectrum::worstNonHarmonicDb(x, midiToHz(note), rate) <= -70.0);
        }
    }
}

TEST_CASE("Beeper: 1 ms 切り替えの隣り合う差は定常時を超えない") {
    const int notes[] = {60, 64, 67, 84, 96};
    // 段差の小数位置をほぼ網羅するまで長く測らないと、定常時の最大を低く見誤る。
    double limit = 0.0;
    for (int p : notes) limit = std::max(limit, maxDiff(play({on(0, p)}, 1 << 20, 4096), 64));
    Events e = {set(0, ParamId::IntervalTime, 1.0)};
    for (int p : notes) e.push_back(on(0, p));
    const double got = maxDiff(play(e, 10 * 44100, 4096), 64);
    MESSAGE("隣り合う差の最大: 切り替え時 " << got << " / 定常時 " << limit);
    CHECK(got <= limit);
}

TEST_CASE("Beeper: フェードは設定どおりの長さの直線。0 なら帯域制限された段差") {
    const double hz = midiToHz(60);
    checkSame(play({set(0, ParamId::FadeIn, 10.0), set(0, ParamId::FadeOut, 20.0), on(0, 60), off(1000, 60)}, 3000),
              Expected().start().gain(0.0).fade(0.0, 1.0, hz, 441).tone(hz, 1000 - 441).fade(1.0, 0.0, hz, 882).rest(3000 - 1882));
    checkSame(play({on(0, 60), off(1000, 60)}, 2000),
              Expected().start().tone(hz, 1000).gain(0.0).rest(1000));
}

TEST_CASE("Beeper: 終わりのフェード中は最後の音程のまま、切り替えず、ベンドは効く") {
    checkSame(play({set(0, ParamId::FadeOut, 100.0), on(0, 60), on(0, 67), off(500, 60), off(500, 67), bend(2705, 1.0)}, 6000),
              Expected().start().tone(midiToHz(60), 500).fade(1.0, 0.5, midiToHz(60), 2205)
                  .fade(0.5, 0.0, midiToHz(62), 2205).rest(6000 - 4910));
}

TEST_CASE("Beeper: 終わりのフェード中の再発音は、位相を保って今の大きさから上げ、先頭から鳴らす") {
    checkSame(play({set(0, ParamId::FadeOut, 100.0), set(0, ParamId::FadeIn, 20.0), on(0, 60), off(1000, 60),
                    on(3205, 67), on(3205, 64)}, 3205 + 2 * 882),
              Expected().start().gain(0.0).fade(0.0, 1.0, midiToHz(60), 882).tone(midiToHz(60), 118)
                  .fade(1.0, 0.5, midiToHz(60), 2205)
                  .fade(0.5, 1.0, midiToHz(64), 441)
                  .tone(midiToHz(64), 441).tone(midiToHz(67), 882));
}

TEST_CASE("Beeper: フェードの途中で離す・設定を変える") {
    const double hz = midiToHz(60);
    // 鳴り始めの途中で離したら、その大きさから下げる
    checkSame(play({set(0, ParamId::FadeIn, 20.0), set(0, ParamId::FadeOut, 10.0), on(0, 60), off(588, 60)}, 1500),
              Expected().start().gain(0.0).fade(0.0, 588.0 / 882.0, hz, 588).fade(588.0 / 882.0, 0.0, hz, 294).rest(1500 - 882));
    // 変化量だけ新しい値になる
    checkSame(play({set(0, ParamId::FadeIn, 20.0), on(0, 60), set(441, ParamId::FadeIn, 40.0)}, 2000),
              Expected().start().gain(0.0).fade(0.0, 0.5, hz, 441).fade(0.5, 1.0, hz, 882).tone(hz, 2000 - 1323));
    checkSame(play({set(0, ParamId::FadeOut, 20.0), on(0, 60), off(500, 60), set(941, ParamId::FadeOut, 0.0)}, 1500),
              Expected().start().tone(hz, 500).fade(1.0, 0.5, hz, 441).gain(0.0).rest(1500 - 941));
}

TEST_CASE("Beeper: 鳴らし直しは鳴り始めのフェードをやり直さない") {
    checkSame(play({set(0, ParamId::FadeIn, 10.0), on(0, 60), off(1000, 60), on(1000, 64)}, 1800),
              Expected().start().gain(0.0).fade(0.0, 1.0, midiToHz(60), 441).tone(midiToHz(60), 559).tone(midiToHz(64), 800));
}

TEST_CASE("Beeper: 実機風の音程は分周した周波数。下限に張り付き、ベンドも段になる") {
    const auto divided = [](double hz) { return 2457600.0 / std::min(65536.0, std::round(2457600.0 / hz)); };
    for (int note : {10, 26, 60, 100, 127}) {
        CAPTURE(note);
        checkSame(play({set(0, ParamId::RealPitch, 1.0), on(0, note), bend(5000, 0.3), set(10000, ParamId::RealPitch, 0.0)}, 15000),
                  Expected().start().tone(divided(midiToHz(note)), 5000).tone(divided(midiToHz(note + 0.6)), 5000).tone(midiToHz(note + 0.6), 5000));
    }
}

TEST_CASE("Beeper: 実機風のスピーカーは出力の最後に掛かり、オンにした時の状態は 0 から") {
    const Signal dry = play({on(0, 60), on(0, 67)}, 6000);
    const Signal wet = play({on(0, 60), on(0, 67), set(1000, ParamId::RealSpeaker, 1.0), set(3000, ParamId::RealSpeaker, 0.0),
                             set(4000, ParamId::RealSpeaker, 1.0), set(4500, ParamId::RealSpeaker, 1.0)}, 6000);
    rpb::SpeakerFilter filter;
    filter.prepare(kRate);
    double worst = 0.0;
    for (std::size_t i = 0; i < dry.size(); ++i) {
        double y = static_cast<double>(dry[i]);
        if (i == 4000) filter.reset();
        if ((i >= 1000 && i < 3000) || i >= 4000) y = filter.process(y);
        worst = std::max(worst, std::fabs(y - static_cast<double>(wet[i])));
    }
    CHECK(worst < 1e-6);
    CHECK(play({set(0, ParamId::RealSpeaker, 1.0), set(0, ParamId::RealPitch, 1.0), set(0, ParamId::RealSpeaker, 0.0),
                set(0, ParamId::RealPitch, 0.0), on(0, 60), on(0, 67)}, 6000) == dry);
}

TEST_CASE("Beeper: どう区切って render してもビット単位で同じ") {
    const int n = 20000;
    const Signal base = play(busyScore(), n, 1);
    CHECK_FALSE(allZero(base));
    for (int block : {1, 7, 64, 512, 4096, n}) {
        CAPTURE(block);
        CHECK(play(busyScore(), n, block) == base);
    }
}

TEST_CASE("Beeper: 余韻が消えた後と reset の後は、初回とビット単位で同じ") {
    for (double speaker : {0.0, 1.0}) {
        for (double fade : {0.0, 5.0}) {
            Beeper b;
            b.prepare(kRate);
            b.reset();
            const Events phrase = {set(0, ParamId::RealSpeaker, speaker), set(0, ParamId::FadeIn, fade), set(0, ParamId::FadeOut, fade),
                                   on(0, 67), on(0, 60), off(3000, 60), off(3000, 67)};
            const Signal first = play(b, phrase, 6000);
            CHECK(b.isSilent());
            CHECK(play(b, phrase, 6000) == first);
            // 音もペダルの保持も残した途中で止める
            play(b, {pedal(0, true), on(0, 40), on(0, 41), off(10, 41)}, 777);
            CHECK_FALSE(b.isSilent());
            b.setPedal(false);
            b.reset();
            CHECK(b.isSilent());
            CHECK(play(b, phrase, 6000) == first);
        }
    }
}

TEST_CASE("Beeper: reset は設定値・ベンド・ペダル・テンポを残し、音は消す") {
    const Events settings = {set(0, ParamId::IntervalMode, 1.0), set(0, ParamId::Order, 1.0), tempo(0, 200.0), bend(0, 0.5), pedal(0, true)};
    const Events notes = {on(0, 67), on(0, 60), off(100, 60), off(100, 67)};
    Beeper b;
    b.prepare(kRate);
    b.reset();
    play(b, settings, 1);
    play(b, {on(0, 50), off(5, 50), on(10, 52)}, 100);
    b.reset();
    CHECK(allZero(play(b, {}, 500)));
    Events both = settings;
    both.insert(both.end(), notes.begin(), notes.end());
    CHECK(play(b, notes, 6000) == play(both, 6000));
}

TEST_CASE("Beeper: サンプルレートを変えて prepare し直すと、最初からそのレートの時と同じ") {
    const Events e = {set(0, ParamId::FadeIn, 5.0), set(0, ParamId::RealSpeaker, 1.0), on(0, 60), on(0, 67)};
    Beeper b;
    b.prepare(44100.0);
    b.reset();
    play(b, e, 1000);
    b.prepare(96000.0);
    b.reset();
    CHECK(play(b, {on(0, 60), on(0, 67)}, 9000) == play(e, 9000, 512, 96000.0));
}

TEST_CASE("Beeper: 無音の判定") {
    std::array<float, 1> one{};
    for (double fade : {0.0, 5.0}) {
        CAPTURE(fade);
        Beeper b;
        b.prepare(48000.0);
        b.reset();
        b.setParam(ParamId::FadeOut, fade);
        CHECK(b.isSilent());
        b.noteOn(60);
        CHECK_FALSE(b.isSilent());  // render の前でも、これから鳴る
        for (int i = 0; i < 1000; ++i) {
            b.render(one.data(), 1);
            CHECK_FALSE(b.isSilent());
        }
        b.noteOff(60);
        CHECK_FALSE(b.isSilent());
        const int fading = fade > 0.0 ? 240 - 1 : 0;  // 最後の 1 歩で 0 に着く
        int n = 0;
        while (!b.isSilent() && n < 100000) {
            b.render(one.data(), 1);
            ++n;
        }
        CHECK(n == fading + rpb::SquareOsc::kTailSamples);
        CHECK(allZero(play(b, {}, 1000)));
        CHECK(b.isSilent());
        // 押してすぐ離したものは鳴らない
        b.noteOn(60);
        b.noteOff(60);
        CHECK(b.isSilent());
    }
}

TEST_CASE("Beeper: スピーカーの余韻が消えるまでは無音としない") {
    Beeper b;
    b.prepare(kRate);
    b.reset();
    play(b, {set(0, ParamId::RealSpeaker, 1.0), on(0, 60), off(1000, 60)}, 1000 + 32);
    CHECK_FALSE(b.isSilent());
    std::array<float, 1> one{};
    int n = 0;
    while (!b.isSilent() && n < 44100) {
        b.render(one.data(), 1);
        ++n;
    }
    MESSAGE("スピーカーの余韻 " << n * 1000.0 / kRate << " ms");
    CHECK(n > 100);
    CHECK(n < 4410);
    CHECK(std::fabs(one[0]) < 1e-8f);
    CHECK(allZero(play(b, {}, 1000)));
    CHECK(b.isSilent());
}

TEST_CASE("Beeper: prepare 以外で確保しない") {
    long before = allocationCount();
    ::operator delete(::operator new(8));
    REQUIRE(allocationCount() == before + 1);  // 数える仕掛けが効いている

    Beeper b;
    b.prepare(kRate);
    const Events e = busyScore();
    std::array<float, 256> buf;
    before = allocationCount();
    b.reset();
    for (int p = 0; p < 128; ++p) b.noteOn(p);
    b.render(buf.data(), 256);
    b.reset();
    int pos = 0;
    for (const Event& v : e) {
        while (pos < v.at) {
            const int n = std::min(256, v.at - pos);
            b.render(buf.data(), n);
            pos += n;
        }
        v.apply(b);
    }
    for (int i = 0; i < 40; ++i) b.render(buf.data(), 256);
    const bool silent = b.isSilent();
    CHECK(allocationCount() == before);
    CHECK(silent);
}

TEST_CASE("Beeper: 最悪条件 1 秒ぶんの処理時間を記録する") {
    for (double rate : {44100.0, 96000.0, 192000.0}) {
        Beeper b;
        b.prepare(rate);
        b.reset();
        b.setParam(ParamId::IntervalTime, 1.0);
        b.setParam(ParamId::Order, 1.0);
        b.setParam(ParamId::RealPitch, 1.0);
        b.setParam(ParamId::RealSpeaker, 1.0);
        b.setParam(ParamId::BendRange, 24.0);
        b.setBend(1.0);
        for (int p = 104; p < 128; ++p) b.noteOn(p);  // ベンド込みで全部が上限の 20 kHz 付近
        std::vector<float> buf(static_cast<std::size_t>(rate));
        double best = 1e9;
        for (int i = 0; i < 5; ++i) {
            const auto t0 = std::chrono::steady_clock::now();
            b.render(buf.data(), static_cast<int>(buf.size()));
            best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        MESSAGE("最悪条件 1 秒ぶん @ " << rate << " Hz: " << best << " ms");
        CHECK(std::all_of(buf.begin(), buf.end(), [](float v) { return std::isfinite(v); }));
    }
}
