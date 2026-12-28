#pragma once

namespace rpb {

// 音と鳴らし方の中核。VST3 も Windows も知らない(DESIGN §1.3)。
// インターフェースは実装の段階ごとに足していく。
class Beeper {
public:
    // out を必ず全部書く。
    void render(float* out, int numSamples);
};

}  // namespace rpb
