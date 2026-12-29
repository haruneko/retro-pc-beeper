// 音符表を中核で鳴らして WAV にする。使い方: render <音符表> <出力 WAV> <切り替え ms>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "rpb/beeper.h"
#include "rpb/params.h"

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    constexpr int kRate = 44100;
    rpb::Beeper beeper;
    beeper.prepare(kRate);
    beeper.reset();
    beeper.setParam(rpb::ParamId::IntervalTime, std::atof(argv[3]));

    std::vector<float> out;
    const auto renderTo = [&](double seconds) {
        const auto end = static_cast<std::size_t>(std::llround(seconds * kRate));
        if (end <= out.size()) return;
        const std::size_t at = out.size();
        out.resize(end);
        beeper.render(out.data() + at, static_cast<int>(end - at));
    };
    std::ifstream table(argv[1]);
    double time = 0;
    std::string kind;
    int pitch = 0;
    while (table >> time >> kind >> pitch) {
        renderTo(time + 0.2);  // 頭に少し間を置く
        kind == "on" ? beeper.noteOn(pitch) : beeper.noteOff(pitch);
    }
    renderTo(time + 1.2);

    std::ofstream wav(argv[2], std::ios::binary);
    const auto put = [&](std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) wav.put(static_cast<char>(v >> (8 * i)));
    };
    const auto size = static_cast<std::uint32_t>(out.size() * 2);
    wav << "RIFF"; put(36 + size, 4); wav << "WAVEfmt "; put(16, 4); put(1, 2); put(1, 2);
    put(kRate, 4); put(kRate * 2, 4); put(2, 2); put(16, 2); wav << "data"; put(size, 4);
    float peak = 0;
    for (float x : out) {
        peak = std::max(peak, std::fabs(x));
        put(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lrint(x * 32767.0f))), 2);
    }
    std::cout << out.size() / static_cast<double>(kRate) << " 秒、最大 " << 20 * std::log10(peak) << " dBFS\n";
}
