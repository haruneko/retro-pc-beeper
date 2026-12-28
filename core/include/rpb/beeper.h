#pragma once

#include <memory>

#include "rpb/params.h"

namespace rpb {

// 音と鳴らし方の中核。VST3 も Windows も知らない(DESIGN §1.3)。
class Beeper {
public:
    static constexpr int kLatencySamples = 16;

    Beeper();
    ~Beeper();
    Beeper(const Beeper&) = delete;
    Beeper& operator=(const Beeper&) = delete;

    // オーディオスレッド以外から呼ぶ。
    void prepare(double sampleRate);
    // 演奏状態を初期化する。設定値・ベンド値・ペダル値・テンポは残す。
    void reset();

    // 以下はオーディオスレッドから呼ぶ。次に render するサンプルから効く。
    void setParam(ParamId id, double plain);  // 範囲外は丸める。未知の ID は無視
    void setTempo(double bpm);                // 0 以下や非数は無視(初期値 120)
    void noteOn(int pitch);                   // 0〜127 以外は無視
    void noteOff(int pitch);
    void setBend(double value);  // -1〜+1。範囲外は丸め、非数は無視
    void setPedal(bool down);

    void render(float* out, int numSamples);  // モノラル。out を必ず全部書く
    // 以後の出力が、入力なしでは 0 だけになる状態か。
    bool isSilent() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace rpb
