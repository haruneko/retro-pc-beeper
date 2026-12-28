#include "ids.h"
#include "plugin.h"
#include "public.sdk/source/main/pluginfactory.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

BEGIN_FACTORY_DEF("Hal@shurabaP", "https://github.com/haruneko/retro-pc-beeper", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(rpb::kPluginUid), PClassInfo::kManyInstances, kVstAudioEffectClass,
           "Retro-PC-Beeper", 0, PlugType::kInstrumentSynth, RPB_VERSION, kVstVersionString,
           rpb::Plugin::create)
END_FACTORY
