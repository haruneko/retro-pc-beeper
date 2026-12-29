#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "alloc_counter.h"
#include "doctest.h"
#include "ids.h"
#include "plugin.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/utility/stringconvert.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using rpb::Beeper;
using rpb::ParamId;

namespace {

constexpr double kRate = 48000.0;

ParamID tag(ParamId id) { return static_cast<ParamID>(id); }

double norm(ParamId id, double plain) { return rpb::plainToNormalized(id, plain); }

Event noteEvent(int32 offset, bool isOn, int16 pitch, float velocity = 1.0f, int16 channel = 0) {
    Event e{};
    e.sampleOffset = offset;
    if (isOn) {
        e.type = Event::kNoteOnEvent;
        e.noteOn.channel = channel;
        e.noteOn.pitch = pitch;
        e.noteOn.velocity = velocity;
        e.noteOn.noteId = -1;
    } else {
        e.type = Event::kNoteOffEvent;
        e.noteOff.channel = channel;
        e.noteOff.pitch = pitch;
        e.noteOff.velocity = velocity;
        e.noteOff.noteId = -1;
    }
    return e;
}

// 1 ブロックずつ呼ぶ最小のホスト。
struct Host {
    IPtr<rpb::Plugin> plugin = owned(new rpb::Plugin);
    EventList events{256};
    ParameterChanges changes{32};
    ProcessContext context{};
    bool hasContext = false;
    IParameterChanges* changesOverride = nullptr;
    uint64 silenceFlags = 0;

    explicit Host(double rate = kRate) {
        REQUIRE(plugin->initialize(nullptr) == kResultOk);
        ProcessSetup setup{kRealtime, kSample32, 4096, rate};
        REQUIRE(plugin->setupProcessing(setup) == kResultOk);
        REQUIRE(plugin->setActive(true) == kResultOk);
    }
    ~Host() {
        plugin->setActive(false);
        plugin->terminate();
    }

    void on(int32 offset, int16 pitch, float velocity = 1.0f, int16 channel = 0) {
        Event e = noteEvent(offset, true, pitch, velocity, channel);
        events.addEvent(e);
    }
    void off(int32 offset, int16 pitch, int16 channel = 0) {
        Event e = noteEvent(offset, false, pitch, 0.0f, channel);
        events.addEvent(e);
    }
    void param(int32 offset, ParamId id, double plain) {
        int32 index = 0;
        changes.addParameterData(tag(id), index)->addPoint(offset, norm(id, plain), index);
    }

    std::vector<float> process(int32 n, bool hasOutput = true) {
        std::vector<float> out(static_cast<std::size_t>(n), 99.0f);
        float* channels[] = {out.data()};
        AudioBusBuffers bus;
        bus.numChannels = 1;
        bus.silenceFlags = 0;
        bus.channelBuffers32 = channels;
        ProcessData data;
        data.numSamples = n;
        data.numOutputs = hasOutput ? 1 : 0;
        data.outputs = hasOutput ? &bus : nullptr;
        data.inputEvents = &events;
        data.inputParameterChanges = changesOverride ? changesOverride : &changes;
        data.processContext = hasContext ? &context : nullptr;
        const long before = allocationCount();
        const tresult result = plugin->process(data);
        CHECK(allocationCount() == before);
        CHECK(result == kResultOk);
        silenceFlags = bus.silenceFlags;
        events.clear();
        changes.clearQueue();
        return out;
    }
};

// 期待値: 同じ列で中核を直接呼んだもの。
struct Reference {
    Beeper beeper;
    std::vector<float> out;

    explicit Reference(double rate = kRate) {
        beeper.prepare(rate);
        beeper.reset();
    }
    void param(ParamId id, double plain) {
        beeper.setParam(id, rpb::normalizedToPlain(id, norm(id, plain)));
    }
    void render(int n) {
        const std::size_t at = out.size();
        out.resize(at + static_cast<std::size_t>(n));
        beeper.render(out.data() + at, n);
    }
    std::vector<float> take() { return std::exchange(out, {}); }
};

bool isAllZero(const std::vector<float>& v) {
    for (float x : v)
        if (x != 0.0f) return false;
    return true;
}

// vector のまま CHECK すると、失敗時に全サンプルが表示される。
bool same(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] == b[i]) continue;
        MESSAGE("最初の違い: " << i << " 番目 " << a[i] << " / " << b[i]);
        return false;
    }
    return true;
}

// SDK の ParameterChanges は点を並べ替え、同じ ID をまとめる。そうしないホストの代わり。
struct RawQueue : IParamValueQueue {
    ParamID id;
    std::vector<std::pair<int32, ParamValue>> points;
    RawQueue(ParamID i, std::vector<std::pair<int32, ParamValue>> p) : id(i), points(std::move(p)) {}
    virtual ~RawQueue() = default;
    ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return static_cast<int32>(points.size()); }
    tresult PLUGIN_API getPoint(int32 i, int32& offset, ParamValue& value) override {
        if (i < 0 || i >= getPointCount()) return kResultFalse;
        offset = points[static_cast<std::size_t>(i)].first;
        value = points[static_cast<std::size_t>(i)].second;
        return kResultTrue;
    }
    tresult PLUGIN_API addPoint(int32, ParamValue, int32&) override { return kResultFalse; }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct RawChanges : IParameterChanges {
    std::vector<RawQueue> queues;
    bool hasNull = false;  // 最後に中身の無い列を 1 本足す
    virtual ~RawChanges() = default;
    int32 PLUGIN_API getParameterCount() override {
        return static_cast<int32>(queues.size()) + (hasNull ? 1 : 0);
    }
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override {
        return i < static_cast<int32>(queues.size()) ? &queues[static_cast<std::size_t>(i)] : nullptr;
    }
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID&, int32&) override { return nullptr; }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

// 状態のバイト列。ホストの CPU に関係なくリトルエンディアンで組む。
struct Bytes {
    std::vector<char> data;
    Bytes& text(const char* s) {
        data.insert(data.end(), s, s + std::strlen(s));
        return *this;
    }
    Bytes& bits(std::uint64_t v, int size) {
        for (int i = 0; i < size; ++i) data.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
        return *this;
    }
    Bytes& i32(int v) { return bits(static_cast<std::uint32_t>(v), 4); }
    Bytes& item(std::uint32_t id, double v) {
        std::uint64_t u = 0;
        std::memcpy(&u, &v, sizeof u);
        return bits(id, 4).bits(u, 8);
    }
    static Bytes header(int version, int count) { return Bytes().text("RPBS").i32(version).i32(count); }
};

tresult load(rpb::Plugin& plugin, std::vector<char> bytes) {
    MemoryStream stream(bytes.data(), static_cast<TSize>(bytes.size()));
    return plugin.setState(&stream);
}
tresult load(rpb::Plugin& plugin, const Bytes& b) { return load(plugin, b.data); }

std::vector<char> save(rpb::Plugin& plugin) {
    MemoryStream stream;
    REQUIRE(plugin.getState(&stream) == kResultOk);
    return {stream.getData(), stream.getData() + stream.getSize()};
}

double plainOf(rpb::Plugin& plugin, ParamId id) {
    return rpb::normalizedToPlain(id, plugin.getParamNormalized(tag(id)));
}

std::string display(rpb::Plugin& plugin, ParamId id, double plain) {
    String128 text{};
    REQUIRE(plugin.getParamStringByValue(tag(id), norm(id, plain), text) == kResultTrue);
    return StringConvert::convert(text);
}

}  // namespace

TEST_CASE("プラグイン ID は変えない") {
    CHECK(rpb::kPluginUid == FUID(0x1B19D3D2, 0x7348433A, 0xA1A86825, 0xCF8EE8CC));
}

TEST_CASE("登録: パラメータは中核の表のとおり") {
    Host h;
    REQUIRE(h.plugin->getParameterCount() == rpb::kParamCount);
    for (int32 i = 0; i < rpb::kParamCount; ++i) {
        const rpb::ParamInfo& p = rpb::paramTable()[static_cast<std::size_t>(i)];
        CAPTURE(p.name);
        ParameterInfo info{};
        REQUIRE(h.plugin->getParameterInfo(i, info) == kResultTrue);
        CHECK(info.id == tag(p.id));
        CHECK(StringConvert::convert(info.title) == p.name);
        CHECK(info.stepCount == p.stepCount);
        CHECK(info.defaultNormalizedValue == norm(p.id, p.defaultPlain));
        CHECK(info.flags == (ParameterInfo::kCanAutomate | (p.isList ? ParameterInfo::kIsList : 0)));
        CHECK(h.plugin->getParamNormalized(info.id) == info.defaultNormalizedValue);
        for (double n : {0.0, 0.3, 1.0}) {
            const double plain = rpb::normalizedToPlain(p.id, n);
            CHECK(h.plugin->normalizedParamToPlain(info.id, n) == plain);
            CHECK(h.plugin->plainParamToNormalized(info.id, plain) == norm(p.id, plain));
        }
    }
}

TEST_CASE("登録: 値の表示と入力") {
    Host h;
    rpb::Plugin& p = *h.plugin;
    CHECK(display(p, ParamId::IntervalMode, 1) == "Sync");
    CHECK(display(p, ParamId::IntervalTime, 20) == "20.0 ms");
    CHECK(display(p, ParamId::IntervalSync, 3) == "1/64T");
    CHECK(display(p, ParamId::BendRange, 2) == "\xC2\xB1" "2 st");
    CHECK(display(p, ParamId::PitchBend, 0) == "-1.00");

    ParamValue v = -1.0;
    std::u16string text = u"1/128T";
    CHECK(p.getParamValueByString(tag(ParamId::IntervalSync), text.data(), v) == kResultTrue);
    CHECK(v == norm(ParamId::IntervalSync, 5));
    text = u"\u00B1" u"12 st";
    CHECK(p.getParamValueByString(tag(ParamId::BendRange), text.data(), v) == kResultTrue);
    CHECK(v == norm(ParamId::BendRange, 12));
    v = 0.25;
    text = u"abc";
    CHECK(p.getParamValueByString(tag(ParamId::FadeIn), text.data(), v) != kResultTrue);
    CHECK(v == 0.25);
}

TEST_CASE("登録: DAW 側の文字入力は、画面の数値入力と同じ読み方") {
    Host h;
    rpb::Plugin& p = *h.plugin;
    // DESIGN §4.6 の表の抜き出し
    const struct { ParamId id; std::u16string text; double plain; } readable[] = {
        {ParamId::IntervalTime, u"20", 20},
        {ParamId::IntervalTime, u"２０ｍｓ", 20},
        {ParamId::IntervalTime, u" 2 0 ", 20},
        {ParamId::IntervalTime, u"12.5 MS", 12.5},
        {ParamId::IntervalTime, u"ー５", 1},
        {ParamId::IntervalTime, u"999", 200},
        {ParamId::FadeIn, u"12.34", 12.34},
        {ParamId::FadeIn, u"\u22123", 0},
        {ParamId::FadeOut, u"250ms", 200},
        {ParamId::BendRange, u"± 7 ST", 7},
        {ParamId::BendRange, u"５ｓｔ", 5},
        {ParamId::BendRange, u"2.5", 3},
        {ParamId::BendRange, u"2.4", 2},
        {ParamId::BendRange, u"99", 24},
        {ParamId::BendRange, u"-4", 0},
        {ParamId::PitchBend, u"-0.5", 0.25},
    };
    for (const auto& c : readable) {
        CAPTURE(tag(c.id));
        CAPTURE(StringConvert::convert(c.text));
        const ParamValue before = p.getParamNormalized(tag(c.id));
        std::u16string typed = c.text;
        ParamValue v = -1.0;
        CHECK(p.getParamValueByString(tag(c.id), typed.data(), v) == kResultTrue);
        CHECK(v == norm(c.id, c.plain));
        // 読むだけで、パラメータは変えない
        CHECK(p.getParamNormalized(tag(c.id)) == before);
    }
    const std::pair<ParamId, std::u16string> unreadable[] = {
        {ParamId::IntervalTime, u""},      {ParamId::IntervalTime, u"1e1"},
        {ParamId::IntervalTime, u"20 st"}, {ParamId::IntervalTime, u"1,5"},
        {ParamId::IntervalTime, u"±20"},   {ParamId::FadeIn, u"abc"},
        {ParamId::FadeOut, u"１ｅ１"},     {ParamId::BendRange, u"±"},
        {ParamId::BendRange, u"12ms"},     {ParamId::BendRange, u"1e1"},
    };
    for (const auto& [id, text] : unreadable) {
        CAPTURE(tag(id));
        CAPTURE(StringConvert::convert(text));
        std::u16string typed = text;
        ParamValue v = 0.25;
        CHECK(p.getParamValueByString(tag(id), typed.data(), v) != kResultTrue);
        CHECK(v == 0.25);
    }
}

TEST_CASE("登録: DAW 側の文字入力に、対になっていないサロゲートが来ても例外を漏らさず、値を変えない") {
    Host h;
    rpb::Plugin& p = *h.plugin;
    const std::u16string broken[] = {
        {char16_t(0xD800)},
        {char16_t(0xDC00), u'1'},
        {u'1', char16_t(0xD800)},
        {char16_t(0xD800), u'1'},
        {u'1', char16_t(0xDC00), u'2'},
    };
    for (const rpb::ParamInfo& info : rpb::paramTable()) {  // 数のものも、選択肢のものも
        for (std::u16string typed : broken) {
            CAPTURE(tag(info.id));
            CAPTURE(typed.size());
            CAPTURE(static_cast<int>(typed[0]));
            const ParamValue before = p.getParamNormalized(tag(info.id));
            ParamValue v = 0.25;
            tresult result = kResultTrue;
            CHECK_NOTHROW(result = p.getParamValueByString(tag(info.id), typed.data(), v));
            CHECK(result != kResultTrue);
            CHECK(v == 0.25);
            CHECK(p.getParamNormalized(tag(info.id)) == before);
        }
    }
}

TEST_CASE("バス: モノラル 1 本だけ、イベント入力は 16 チャンネル") {
    Host h;
    SpeakerArrangement mono = SpeakerArr::kMono, stereo = SpeakerArr::kStereo;
    CHECK(h.plugin->setBusArrangements(nullptr, 0, &mono, 1) == kResultTrue);
    CHECK(h.plugin->setBusArrangements(nullptr, 0, &stereo, 1) != kResultTrue);
    CHECK(h.plugin->setBusArrangements(&mono, 1, &mono, 1) != kResultTrue);
    CHECK(h.plugin->getBusCount(kAudio, kOutput) == 1);
    CHECK(h.plugin->getBusCount(kAudio, kInput) == 0);
    REQUIRE(h.plugin->getBusCount(kEvent, kInput) == 1);
    BusInfo info{};
    REQUIRE(h.plugin->getBusInfo(kEvent, kInput, 0, info) == kResultTrue);
    CHECK(info.channelCount == 16);
    CHECK(h.plugin->canProcessSampleSize(kSample32) == kResultTrue);
    CHECK(h.plugin->canProcessSampleSize(kSample64) != kResultTrue);
}

TEST_CASE("報告する余韻は、最も長い鳴り終わりより長い") {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        Host h(rate);
        h.param(0, ParamId::FadeOut, 200.0);
        h.param(0, ParamId::RealSpeaker, 1.0);
        h.on(0, 24);
        h.process(4096);
        h.off(0, 24);
        const auto tail = static_cast<int32>(h.plugin->getTailSamples());
        REQUIRE(tail > 0);
        REQUIRE(tail < static_cast<int32>(rate));
        int32 last = 0;
        for (int32 done = 0; done < static_cast<int32>(rate); done += 4096) {
            const auto out = h.process(4096);
            for (int32 i = 0; i < 4096; ++i)
                if (out[static_cast<std::size_t>(i)] != 0.0f) last = done + i;
        }
        CHECK(last > static_cast<int32>(rate * 0.2));
        CHECK(last < tail);
    }
}

TEST_CASE("遅れは 16 サンプル、テンポをホストに求める") {
    Host h;
    CHECK(h.plugin->getLatencySamples() == 16);
    CHECK((h.plugin->getProcessContextRequirements() & IProcessContextRequirements::kNeedTempo) != 0);
}

TEST_CASE("MIDI: 全チャンネルのベンドと CC64 を同じパラメータに割り当てる") {
    Host h;
    IMidiMapping* mapping = nullptr;
    REQUIRE(h.plugin->queryInterface(IMidiMapping::iid, reinterpret_cast<void**>(&mapping)) == kResultOk);
    for (int16 channel = 0; channel < 16; ++channel) {
        ParamID id = 0;
        CHECK(mapping->getMidiControllerAssignment(0, channel, kPitchBend, id) == kResultTrue);
        CHECK(id == 200);
        CHECK(mapping->getMidiControllerAssignment(0, channel, kCtrlSustainOnOff, id) == kResultTrue);
        CHECK(id == 201);
    }
    ParamID id = 7;
    CHECK(mapping->getMidiControllerAssignment(0, 0, kCtrlModWheel, id) != kResultTrue);
    CHECK(mapping->getMidiControllerAssignment(1, 0, kPitchBend, id) != kResultTrue);
    CHECK(id == 7);
    mapping->release();
}

TEST_CASE("process: ノートとパラメータはサンプル位置で効く") {
    Host h;
    Reference r;
    h.on(37, 60);
    h.on(100, 64);
    h.param(0, ParamId::IntervalTime, 3);
    h.param(200, ParamId::PitchBend, 0.75);
    h.param(300, ParamId::BendRange, 12);
    h.param(300, ParamId::RealSpeaker, 1);
    h.off(400, 60);
    r.param(ParamId::IntervalTime, 3);
    r.render(37);
    r.beeper.noteOn(60);
    r.render(63);
    r.beeper.noteOn(64);
    r.render(100);
    r.param(ParamId::PitchBend, 0.75);
    r.render(100);
    r.param(ParamId::BendRange, 12);
    r.param(ParamId::RealSpeaker, 1);
    r.render(100);
    r.beeper.noteOff(60);
    r.render(112);
    const auto out = h.process(512);
    CHECK_FALSE(isAllZero(out));
    CHECK(same(out, r.take()));
    r.render(512);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("process: 1 つのパラメータの点を順に適用し、間は補間しない") {
    Host h;
    Reference r;
    h.on(0, 69);
    r.beeper.noteOn(69);
    for (int i = 0; i < 8; ++i) {
        h.param(i * 64, ParamId::PitchBend, i / 8.0);
        r.param(ParamId::PitchBend, i / 8.0);
        r.render(64);
    }
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("process: 同じ位置ではパラメータがノートより先") {
    Host h;
    Reference r;
    h.on(0, 60);
    h.off(100, 60);
    h.param(100, ParamId::Sustain, 1);
    r.beeper.noteOn(60);
    r.render(100);
    r.beeper.setPedal(true);
    r.beeper.noteOff(60);
    r.render(412);
    CHECK(same(h.process(512), r.take()));
    CHECK_FALSE(isAllZero(h.process(512)));

    h.param(10, ParamId::Sustain, 0);
    h.process(512);
    CHECK(isAllZero(h.process(512)));
}

TEST_CASE("process: 同じ位置のノートは届いた順") {
    // 先に押して離せば残らず、逆なら残る
    Host h;
    h.on(5, 60);
    h.off(5, 60);
    CHECK(isAllZero(h.process(64)));
    h.off(5, 60);
    h.on(5, 60);
    CHECK_FALSE(isAllZero(h.process(64)));
}

TEST_CASE("process: ブロックの外や逆順の位置でも落ちず、順番を保つ") {
    Host h;
    Reference r;
    h.on(-5, 60);
    h.on(200, 64);
    h.off(100, 60);  // 200 で適用
    h.on(9999, 67);  // 最後に適用
    h.param(150, ParamId::IntervalTime, 1);
    h.param(5000, ParamId::PitchBend, 1);
    r.beeper.noteOn(60);
    r.render(150);
    r.param(ParamId::IntervalTime, 1);
    r.render(50);
    r.beeper.noteOn(64);
    r.beeper.noteOff(60);
    r.render(312);
    r.param(ParamId::PitchBend, 1);
    r.beeper.noteOn(67);
    CHECK(same(h.process(512), r.take()));
    r.render(512);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("process: 点が逆順、ID の重なり、未知の ID、中身の無い列、非数") {
    Host h;
    Reference r;
    RawChanges raw;
    raw.hasNull = true;
    raw.queues.emplace_back(999u, std::vector<std::pair<int32, ParamValue>>{{0, 1.0}});
    raw.queues.emplace_back(tag(ParamId::PitchBend),
                            std::vector<std::pair<int32, ParamValue>>{{200, 1.0}, {100, 0.0}});
    raw.queues.emplace_back(tag(ParamId::PitchBend),
                            std::vector<std::pair<int32, ParamValue>>{{50, 0.75}, {300, 0.25}});
    raw.queues.emplace_back(
        tag(ParamId::BendRange),
        std::vector<std::pair<int32, ParamValue>>{{400, std::numeric_limits<double>::quiet_NaN()}});
    h.changesOverride = &raw;
    h.on(0, 60);
    r.beeper.noteOn(60);
    r.render(50);
    r.param(ParamId::PitchBend, 0.75);
    r.render(150);
    r.param(ParamId::PitchBend, 0.0);  // 200 の点の直後に、過去の位置の点
    r.render(100);
    r.param(ParamId::PitchBend, 0.25);
    r.render(212);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("process: 出力が無い・0 サンプルの呼び出しでも変更は効く") {
    Host h;
    Reference r;
    h.on(0, 60);
    h.param(0, ParamId::IntervalTime, 2);
    h.process(0);
    h.on(0, 72);
    h.process(0, false);
    h.on(30, 76);
    h.process(64, false);  // 音は進めない
    r.param(ParamId::IntervalTime, 2);
    for (int p : {60, 72, 76}) r.beeper.noteOn(p);
    r.render(512);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("process: 出力が無くても、変更は位置の順に適用する") {
    Host h;
    h.on(0, 60);
    h.off(50, 60);
    h.param(100, ParamId::Sustain, 1);  // 離した後に踏むので、音は残らない
    h.process(512, false);
    CHECK(isAllZero(h.process(512)));
}

TEST_CASE("process: ベロシティ 0 はノートオフ、強弱とチャンネルは区別しない、他の種類は無視") {
    Host h;
    Reference r;
    Event other = noteEvent(0, true, 40);
    other.type = Event::kPolyPressureEvent;
    h.events.addEvent(other);
    h.on(0, 60, 0.01f, 3);
    h.on(256, 60, 0.0f, 9);
    r.beeper.noteOn(60);
    r.render(256);
    r.beeper.noteOff(60);
    r.render(256);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("process: テンポ。無効なら最後の値、最初は 120") {
    Host h;
    Reference r;
    h.param(0, ParamId::IntervalMode, 1);
    r.param(ParamId::IntervalMode, 1);
    for (int16 p : {int16{60}, int16{64}, int16{67}}) {
        h.on(0, p);
        r.beeper.noteOn(p);
    }
    r.render(4096);
    CHECK(same(h.process(4096), r.take()));

    h.hasContext = true;
    h.context.state = ProcessContext::kTempoValid;
    h.context.tempo = 200.0;
    r.beeper.setTempo(200.0);
    r.render(4096);
    CHECK(same(h.process(4096), r.take()));

    h.context.state = 0;
    h.context.tempo = 60.0;
    r.render(4096);
    CHECK(same(h.process(4096), r.take()));
}

TEST_CASE("process: 無音フラグはブロック全体が 0 のときだけ立つ") {
    Host h;
    CHECK(isAllZero(h.process(64)));
    CHECK(h.silenceFlags == 1);
    h.on(63, 60);
    h.process(64);
    CHECK(h.silenceFlags == 0);
    h.process(64);
    CHECK(h.silenceFlags == 0);
    h.off(0, 60);
    CHECK_FALSE(isAllZero(h.process(64)));  // 途中で鳴り終わる。終わりには無音でも立てない
    CHECK(h.silenceFlags == 0);
    CHECK(isAllZero(h.process(64)));
    CHECK(h.silenceFlags == 1);
    h.on(64, 60);  // ブロックの終わりに適用。このブロックは 0 のまま
    CHECK(isAllZero(h.process(64)));
    CHECK(h.silenceFlags == 1);
    h.process(64);
    CHECK(h.silenceFlags == 0);
}

TEST_CASE("process: ブロックの区切りで結果が変わらない") {
    struct Change {
        int32 at;
        int kind;  // 0 = オフ、1 = オン、2 = ベンド
        int16 pitch;
        double bend;
    };
    std::vector<Change> changes;
    for (int i = 0; i < 40; ++i) {
        const auto pitch = static_cast<int16>(48 + (i / 2 * 7) % 24);
        changes.push_back({i * 197, (i + 1) % 2, pitch, 0.0});
        changes.push_back({i * 197 + 50, 2, 0, (i % 9) / 8.0});
    }
    std::vector<float> first;
    for (int32 block : {1, 64, 511, 4096}) {
        CAPTURE(block);
        Host h;
        std::vector<float> all;
        for (int32 start = 0; start < 8192; start += block) {
            const int32 n = block < 8192 - start ? block : 8192 - start;
            for (const Change& c : changes) {
                if (c.at < start || c.at >= start + n) continue;
                if (c.kind == 2) h.param(c.at - start, ParamId::PitchBend, c.bend);
                else if (c.kind == 1) h.on(c.at - start, c.pitch);
                else h.off(c.at - start, c.pitch);
            }
            const auto out = h.process(n);
            all.insert(all.end(), out.begin(), out.end());
        }
        if (first.empty()) first = all;
        CHECK_FALSE(isAllZero(all));
        CHECK(same(all, first));
    }
}

TEST_CASE("setActive: サンプルレートを反映し、演奏を消して設定を残す") {
    Host h(96000.0);
    Reference r(96000.0);
    h.param(0, ParamId::IntervalTime, 2);
    h.on(0, 60);
    h.on(0, 64);
    h.process(512);
    h.plugin->setActive(false);
    h.plugin->setActive(true);
    CHECK(isAllZero(h.process(512)));
    CHECK(h.silenceFlags == 1);

    r.param(ParamId::IntervalTime, 2);
    r.beeper.noteOn(60);
    r.beeper.noteOn(64);
    r.render(2048);
    h.on(0, 60);
    h.on(0, 64);
    CHECK(same(h.process(2048), r.take()));
}

TEST_CASE("状態: 書き出しの形式") {
    Host h;
    rpb::Plugin& p = *h.plugin;
    // 正規化値から戻しても端数が出ない値を選ぶ
    const std::pair<ParamId, double> values[] = {
        {ParamId::IntervalMode, 1}, {ParamId::IntervalTime, 1}, {ParamId::IntervalSync, 7},
        {ParamId::Order, 1},        {ParamId::FadeIn, 50},      {ParamId::FadeOut, 200},
        {ParamId::BendRange, 24},   {ParamId::RealPitch, 1},    {ParamId::RealSpeaker, 0}};
    Bytes expected = Bytes::header(1, 9);
    for (const auto& [id, plain] : values) {
        p.setParamNormalized(tag(id), norm(id, plain));
        expected.item(tag(id), plain);
    }
    p.setParamNormalized(200, 1.0);
    p.setParamNormalized(201, 1.0);
    CHECK(save(p) == expected.data);
}

TEST_CASE("状態: 書き出して別のものに読み込むと一致し、音にも効く") {
    Host a, b;
    Reference r;
    const std::pair<ParamId, double> values[] = {
        {ParamId::IntervalTime, 7.3}, {ParamId::Order, 1},     {ParamId::FadeIn, 12.5},
        {ParamId::FadeOut, 33.3},     {ParamId::BendRange, 7}, {ParamId::RealSpeaker, 1}};
    for (const auto& [id, plain] : values) a.plugin->setParamNormalized(tag(id), norm(id, plain));
    REQUIRE(load(*b.plugin, save(*a.plugin)) == kResultOk);
    for (const auto& [id, plain] : values) {
        CAPTURE(tag(id));
        CHECK(plainOf(*b.plugin, id) == doctest::Approx(plain).epsilon(1e-12));
        r.param(id, plain);
    }
    for (int16 p : {int16{67}, int16{60}}) {
        b.on(0, p);
        r.beeper.noteOn(p);
    }
    r.render(4096);
    const auto out = b.process(4096);
    const auto expected = r.take();
    CHECK_FALSE(isAllZero(out));
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (std::fabs(out[i] - expected[i]) > 1e-6f) {
            FAIL_CHECK("差がある位置 " << i);
            break;
        }
    }
}

TEST_CASE("状態: 知らない ID は飛ばし、無い ID は初期値、範囲外は丸める") {
    Host h;
    rpb::Plugin& p = *h.plugin;
    p.setParamNormalized(tag(ParamId::FadeIn), 1.0);
    p.setParamNormalized(200, 0.75);
    p.setParamNormalized(201, 1.0);
    const Bytes b = Bytes::header(1, 6)
                        .item(12345, 3.0)
                        .item(101, 1e9)
                        .item(111, -4.0)
                        .item(120, std::numeric_limits<double>::quiet_NaN())
                        .item(200, 0.0)
                        .item(201, 0.0);
    REQUIRE(load(p, b) == kResultOk);
    CHECK(plainOf(p, ParamId::IntervalTime) == doctest::Approx(200.0));
    CHECK(plainOf(p, ParamId::FadeOut) == 0.0);
    CHECK(plainOf(p, ParamId::FadeIn) == 0.0);
    CHECK(plainOf(p, ParamId::BendRange) == 2.0);
    // 演奏情報は、入っていても読まない
    CHECK(p.getParamNormalized(200) == 0.75);
    CHECK(p.getParamNormalized(201) == 1.0);
}

TEST_CASE("状態: 読み込みはベンドとペダルを変えない") {
    Host h;
    Reference r;
    h.param(0, ParamId::PitchBend, 1);
    h.param(0, ParamId::Sustain, 1);
    h.process(64);
    REQUIRE(load(*h.plugin, Bytes::header(1, 1).item(120, 12.0)) == kResultOk);
    r.beeper.setBend(1.0);
    r.beeper.setPedal(true);
    r.param(ParamId::BendRange, 12);
    h.on(0, 60);
    h.off(100, 60);
    r.beeper.noteOn(60);
    r.render(100);
    r.beeper.noteOff(60);
    r.render(412);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("状態: 同じブロックのパラメータ変更は、読み込んだ値より後に効く") {
    Host h;
    Reference r;
    REQUIRE(load(*h.plugin, Bytes::header(1, 1).item(131, 1.0)) == kResultOk);
    h.param(0, ParamId::RealSpeaker, 0);
    h.on(0, 60);
    r.beeper.noteOn(60);
    r.render(512);
    CHECK(same(h.process(512), r.take()));
}

TEST_CASE("状態: 版が新しくても読む") {
    Host h;
    CHECK(load(*h.plugin, Bytes::header(2, 1).item(110, 25.0).text("extra")) == kResultOk);
    CHECK(plainOf(*h.plugin, ParamId::FadeIn) == 25.0);
}

TEST_CASE("状態: 壊れていれば失敗を返し、何も変えない") {
    Host h;
    rpb::Plugin& p = *h.plugin;
    p.setParamNormalized(tag(ParamId::FadeIn), 0.5);
    const auto before = save(p);
    Bytes truncated = Bytes::header(1, 2).item(110, 1.0).item(111, 1.0);
    truncated.data.pop_back();
    const std::vector<char> broken[] = {
        {},
        Bytes().text("RPB").data,
        Bytes().text("XPBS").i32(1).i32(1).item(110, 1.0).data,
        Bytes().text("RPBS").i32(1).data,
        Bytes::header(0, 1).item(110, 1.0).data,
        Bytes::header(1, -1).item(110, 1.0).data,
        Bytes::header(1, 2000000000).item(110, 1.0).data,
        truncated.data,
    };
    for (const auto& bytes : broken) {
        CAPTURE(bytes.size());
        CHECK(load(p, bytes) != kResultOk);
        CHECK(save(p) == before);
    }
    CHECK(p.setState(nullptr) != kResultOk);
    CHECK(p.getState(nullptr) != kResultOk);

    Reference r;
    h.on(0, 60);
    r.beeper.noteOn(60);
    r.render(512);
    CHECK(same(h.process(512), r.take()));  // 中核にも何も渡っていない
}

TEST_CASE("状態: 鳴らしながら別スレッドで読み込んでも、最後の値に落ち着く") {
    Host h;
    const Bytes a = Bytes::header(1, 3).item(101, 1.0).item(103, 1.0).item(131, 1.0);
    const Bytes b = Bytes::header(1, 2).item(101, 200.0).item(130, 1.0);
    std::atomic<bool> done{false};
    bool ok = true;
    std::thread loader([&] {
        for (int i = 0; i < 2000; ++i) {
            ok = load(*h.plugin, a) == kResultOk && ok;
            ok = load(*h.plugin, b) == kResultOk && ok;
        }
        done = true;
    });
    h.on(0, 60);
    h.on(0, 64);
    while (!done) h.process(64);
    loader.join();
    CHECK(ok);
    h.process(64);
    h.plugin->setActive(false);
    h.plugin->setActive(true);

    Reference r;
    r.param(ParamId::IntervalTime, 200);
    r.param(ParamId::RealPitch, 1);
    for (int16 p : {int16{60}, int16{64}}) {
        h.on(0, p);
        r.beeper.noteOn(p);
    }
    r.render(4096);
    CHECK(same(h.process(4096), r.take()));
}
