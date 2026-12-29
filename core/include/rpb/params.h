#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace rpb {

// ID・範囲・カーブ・段階は公開後に変えない(既存の曲が開けなくなる)。
enum class ParamId : std::uint32_t {
    IntervalMode = 100,
    IntervalTime = 101,
    IntervalSync = 102,
    Order = 103,
    FadeIn = 110,
    FadeOut = 111,
    BendRange = 120,
    RealPitch = 130,
    RealSpeaker = 131,
    PitchBend = 200,
    Sustain = 201,
};

// 選択肢の番号。実値としてそのまま保存される。
enum class IntervalMode { Time = 0, Sync = 1 };
enum class Order { LowFirst = 0, PressOrder = 1 };

enum class ParamCurve { Linear, Exponential };

struct ParamInfo {
    ParamId id;
    const char* name;
    const char* unit;  // 無ければ空文字列
    double minPlain;
    double maxPlain;
    double defaultPlain;
    int stepCount;     // VST3 と同じ数え方: 0 = 連続、n = n + 1 個の値
    ParamCurve curve;
    bool isList;       // 値に名前が付いた選択肢か
    bool isSaved;      // 状態に保存するか(演奏情報は保存しない)
};

inline constexpr int kParamCount = 11;

const std::array<ParamInfo, kParamCount>& paramTable() noexcept;

// 未知の ID なら nullptr。ホストや保存データの生の値をそのまま渡せる。
const ParamInfo* findParam(std::uint32_t id) noexcept;
inline const ParamInfo* findParam(ParamId id) noexcept {
    return findParam(static_cast<std::uint32_t>(id));
}

// ここから 3 つはオーディオスレッドから呼べる。未知の ID には 0 を返す。
// 範囲外は丸め、段階のあるものは最も近い段にする。非数は初期値にする。
double clampPlain(ParamId id, double plain) noexcept;
double normalizedToPlain(ParamId id, double normalized) noexcept;
double plainToNormalized(ParamId id, double plain) noexcept;

// PitchBend の実値(0〜1)を Beeper::setBend の値(-1〜+1)にする。
double pitchBendToBipolar(double plain) noexcept;

// Interval Sync の番号 → 四分音符を 1 とした長さ。範囲外の番号は丸める。
double intervalSyncQuarters(int index) noexcept;

// 以下はメモリを確保しうるので、オーディオスレッドから呼ばない。
// 文字列は UTF-8(Bend Range の表示に ± を含む)。
// withUnit = false は、数値の入力欄に最初に入れる文字(Bend Range の ± も付けない)。
std::string plainToText(ParamId id, double plain, bool withUnit = true);
// 読み方は DESIGN §4.6。範囲外は丸める。読めなければ false を返し plain を変えない。
bool textToPlain(ParamId id, std::string_view utf8, double& plain);

}  // namespace rpb
