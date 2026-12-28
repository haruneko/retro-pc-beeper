#include "plugin.h"

#include "pluginterfaces/base/ustring.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace rpb {

FUnknown* Plugin::create(void*) { return static_cast<IAudioProcessor*>(new Plugin); }

tresult PLUGIN_API Plugin::initialize(FUnknown* context) {
    const tresult result = SingleComponentEffect::initialize(context);
    if (result != kResultOk) return result;
    addEventInput(STR16("MIDI In"), 16);
    addAudioOutput(STR16("Mono Out"), SpeakerArr::kMono);
    return kResultOk;
}

tresult PLUGIN_API Plugin::setBusArrangements(SpeakerArrangement*, int32 numIns,
                                              SpeakerArrangement* outputs, int32 numOuts) {
    return numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kMono ? kResultTrue
                                                                          : kResultFalse;
}

tresult PLUGIN_API Plugin::process(ProcessData& data) {
    if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 1)
        return kResultOk;
    beeper_.render(data.outputs[0].channelBuffers32[0], data.numSamples);
    return kResultOk;
}

}  // namespace rpb
