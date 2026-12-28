#pragma once
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "rpb/beeper.h"

namespace rpb {

// VST3 の呼び出しを中核の呼び出しに変えるだけ。音の計算はしない(DESIGN §1.1)。
class Plugin : public Steinberg::Vst::SingleComponentEffect {
public:
    static Steinberg::FUnknown* create(void*);

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(
        Steinberg::Vst::SpeakerArrangement* inputs, Steinberg::int32 numIns,
        Steinberg::Vst::SpeakerArrangement* outputs, Steinberg::int32 numOuts) override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;

private:
    Beeper beeper_;
};

}  // namespace rpb
