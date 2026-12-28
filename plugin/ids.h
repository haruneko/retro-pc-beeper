#pragma once
#include "pluginterfaces/base/funknown.h"

namespace rpb {

// 公開後は変えない。変えると既存の曲が開けなくなる(REQUIREMENTS「配布」)。
static const Steinberg::FUID kPluginUid(0x1B19D3D2, 0x7348433A, 0xA1A86825, 0xCF8EE8CC);

}  // namespace rpb
