#include "plugin.h"

#include <cmath>

#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "gui/editor.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "process_block.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "state.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace rpb {

namespace {

// 変換と表示を中核の表に任せる。
class CoreParameter : public Parameter {
public:
    explicit CoreParameter(const ParamInfo& p) : id_(p.id) {
        info.id = static_cast<ParamID>(p.id);
        StringConvert::convert(p.name, info.title);
        // 単位は表示の文字列に含める。units にも入れると二重に出すホストがありうる。
        info.stepCount = p.stepCount;
        info.defaultNormalizedValue = valueNormalized = plainToNormalized(p.id, p.defaultPlain);
        info.unitId = kRootUnitId;
        info.flags = ParameterInfo::kCanAutomate | (p.isList ? ParameterInfo::kIsList : 0);
    }

    void toString(ParamValue normalized, String128 string) const override {
        StringConvert::convert(plainToText(id_, toPlain(normalized)), string);
    }
    bool fromString(const TChar* string, ParamValue& normalized) const override {
        std::string text;
        try {
            text = StringConvert::convert(string);
        } catch (const std::range_error&) {
            return false;  // UTF-8 にできない文字。例外をホストへ漏らさない
        }
        double plain = 0.0;
        if (!textToPlain(id_, text, plain)) return false;
        normalized = toNormalized(plain);
        return true;
    }
    ParamValue toPlain(ParamValue normalized) const override {
        return normalizedToPlain(id_, normalized);
    }
    ParamValue toNormalized(ParamValue plain) const override { return plainToNormalized(id_, plain); }

private:
    ParamId id_;
};

}  // namespace

Plugin::Plugin() { processContextRequirements.needTempo(); }

FUnknown* Plugin::create(void*) { return static_cast<IAudioProcessor*>(new Plugin); }

tresult PLUGIN_API Plugin::initialize(FUnknown* context) {
    const tresult result = SingleComponentEffect::initialize(context);
    if (result != kResultOk) return result;
    addEventInput(STR16("MIDI In"), 16);
    addAudioOutput(STR16("Mono Out"), SpeakerArr::kMono);
    for (const ParamInfo& p : paramTable()) parameters.addParameter(new CoreParameter(p));
    return kResultOk;
}

tresult PLUGIN_API Plugin::setBusArrangements(SpeakerArrangement*, int32 numIns,
                                              SpeakerArrangement* outputs, int32 numOuts) {
    return numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kMono ? kResultTrue
                                                                          : kResultFalse;
}

tresult PLUGIN_API Plugin::setActive(TBool state) {
    if (state) {
        beeper_.prepare(processSetup.sampleRate);
        beeper_.reset();
    }
    return SingleComponentEffect::setActive(state);
}

uint32 PLUGIN_API Plugin::getLatencySamples() { return Beeper::kLatencySamples; }

uint32 PLUGIN_API Plugin::getTailSamples() {
    // 設定によらない上限(DESIGN §4.3)。20 ms はスピーカーの余韻と余裕。
    const double fadeMs = findParam(ParamId::FadeOut)->maxPlain;
    return static_cast<uint32>(std::ceil(processSetup.sampleRate * (fadeMs + 20.0) / 1000.0)) + 32;
}

tresult PLUGIN_API Plugin::process(ProcessData& data) {
    applyLoadedState();
    processBlock(beeper_, data);
    return kResultOk;
}

void Plugin::applyLoadedState() noexcept {
    if (!hasLoaded_.exchange(false, std::memory_order_acquire)) return;
    for (std::size_t i = 0; i < loaded_.size(); ++i) {
        const ParamInfo& p = paramTable()[i];
        if (p.isSaved) beeper_.setParam(p.id, loaded_[i].load(std::memory_order_relaxed));
    }
}

tresult PLUGIN_API Plugin::setState(IBStream* state) {
    PlainValues values{};
    if (!readState(state, values)) return kResultFalse;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const ParamInfo& p = paramTable()[i];
        if (!p.isSaved) continue;
        loaded_[i].store(values[i], std::memory_order_relaxed);
        setParamNormalized(static_cast<ParamID>(p.id), plainToNormalized(p.id, values[i]));
    }
    hasLoaded_.store(true, std::memory_order_release);
    return kResultOk;
}

tresult PLUGIN_API Plugin::getState(IBStream* state) {
    PlainValues values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const ParamInfo& p = paramTable()[i];
        values[i] = normalizedToPlain(p.id, getParamNormalized(static_cast<ParamID>(p.id)));
    }
    return writeState(state, values) ? kResultOk : kResultFalse;
}

IPlugView* PLUGIN_API Plugin::createView(FIDString name) {
    return name && std::strcmp(name, ViewType::kEditor) == 0 ? gui::createEditor(*this) : nullptr;
}

tresult PLUGIN_API Plugin::getMidiControllerAssignment(int32 busIndex, int16 /*channel*/,
                                                       CtrlNumber midiControllerNumber,
                                                       ParamID& id) {
    if (busIndex != 0) return kResultFalse;
    switch (midiControllerNumber) {
        case kPitchBend: id = static_cast<ParamID>(ParamId::PitchBend); return kResultTrue;
        case kCtrlSustainOnOff: id = static_cast<ParamID>(ParamId::Sustain); return kResultTrue;
        default: return kResultFalse;
    }
}

}  // namespace rpb
