#pragma once

#include "pluginterfaces/vst/ivstaudioprocessor.h"

namespace rpb {

class Beeper;

// 1 ブロックの変更をサンプル位置の順に中核へ渡しながら render する(DESIGN §4.3)。
// オーディオスレッドで呼ぶ。確保・ロック・例外なし。
void processBlock(Beeper& beeper, Steinberg::Vst::ProcessData& data) noexcept;

}  // namespace rpb
