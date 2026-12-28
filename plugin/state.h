#pragma once

#include <array>

#include "pluginterfaces/base/ibstream.h"
#include "rpb/params.h"

namespace rpb {

// paramTable() の並びの実値。
using PlainValues = std::array<double, kParamCount>;

// 状態の形式は DESIGN §4.4。オーディオスレッドからは呼ばない。
bool writeState(Steinberg::IBStream* stream, const PlainValues& values);
// 無い ID は初期値にする。保存しないパラメータの値は、呼ぶ側で使わない。
// 読めなければ false を返し、values を変えない。
bool readState(Steinberg::IBStream* stream, PlainValues& values);

}  // namespace rpb
