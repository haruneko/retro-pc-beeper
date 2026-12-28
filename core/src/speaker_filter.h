#pragma once

namespace rpb {

// 実機風の小さいスピーカー(DESIGN §5.2)。
class SpeakerFilter {
public:
    void prepare(double sampleRate);  // 係数の計算と reset
    void reset();
    double process(double x);

    // 入力が 0 になった後に毎サンプル呼ぶ。余韻が十分小さければ内部状態を 0 にして true を返す。
    bool settle();

private:
    struct Biquad {
        double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        double process(double x);
    };
    Biquad highPass_;
    Biquad lowPass_;
};

}  // namespace rpb
