#pragma once

namespace rpb {

// 1 サンプルあたりのゲインの変化量。1 なら瞬時(DESIGN §2.3)。
// 1 サンプルに満たない長さも瞬時とし、段差として帯域制限されるようにする。
double fadeStep(double ms, double sampleRate) noexcept;

// 鳴り始めと終わりのゲイン(0〜1)。いつ向きが変わっても今の値から直線で動く。
class Fade {
public:
    void reset() noexcept { value_ = target_ = 0.0; }
    void rise() noexcept { target_ = 1.0; }
    void fall() noexcept { target_ = 0.0; }
    double advance(double step) noexcept;  // 1 サンプル進めた値を返す
    double value() const noexcept { return value_; }

private:
    double value_ = 0.0;
    double target_ = 0.0;
};

}  // namespace rpb
