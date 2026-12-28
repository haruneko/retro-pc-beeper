#include "rpb/params.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>

namespace rpb {

namespace {

constexpr ParamCurve kLin = ParamCurve::Linear;
constexpr ParamCurve kExp = ParamCurve::Exponential;

constexpr std::array<ParamInfo, kParamCount> kTable{{
    // ID, 名前, 単位, 最小, 最大, 初期値, 段階, カーブ, 選択肢, 保存
    {ParamId::IntervalMode, "Interval Mode", "", 0, 1, 0, 1, kLin, true, true},
    {ParamId::IntervalTime, "Interval Time", "ms", 1, 200, 20, 0, kExp, false, true},
    {ParamId::IntervalSync, "Interval Sync", "", 0, 7, 2, 7, kLin, true, true},
    {ParamId::Order, "Order", "", 0, 1, 0, 1, kLin, true, true},
    {ParamId::FadeIn, "Fade In", "ms", 0, 200, 0, 0, kLin, false, true},
    {ParamId::FadeOut, "Fade Out", "ms", 0, 200, 0, 0, kLin, false, true},
    {ParamId::BendRange, "Bend Range", "st", 0, 24, 2, 24, kLin, false, true},
    {ParamId::RealPitch, "Real Pitch", "", 0, 1, 0, 1, kLin, true, true},
    {ParamId::RealSpeaker, "Real Speaker", "", 0, 1, 0, 1, kLin, true, true},
    {ParamId::PitchBend, "Pitch Bend", "", 0, 1, 0.5, 0, kLin, false, false},
    {ParamId::Sustain, "Sustain", "", 0, 1, 0, 1, kLin, true, false},
}};

struct SyncValue {
    const char* name;
    double quarters;
};

constexpr std::array<SyncValue, 8> kSync{{
    {"1/32", 1.0 / 8},
    {"1/32T", 1.0 / 12},
    {"1/64", 1.0 / 16},
    {"1/64T", 1.0 / 24},
    {"1/128", 1.0 / 32},
    {"1/128T", 1.0 / 48},
    {"1/256", 1.0 / 64},
    {"1/256T", 1.0 / 96},
}};

constexpr std::string_view kPlusMinus = "\xC2\xB1";  // UTF-8 の ±

const char* choiceName(ParamId id, int index) noexcept {
    switch (id) {
        case ParamId::IntervalMode: return index == 0 ? "Time" : "Sync";
        case ParamId::IntervalSync: return kSync[static_cast<std::size_t>(index)].name;
        case ParamId::Order: return index == 0 ? "Low First" : "Press Order";
        default: return index == 0 ? "Off" : "On";
    }
}

double clampTo(const ParamInfo& p, double plain) noexcept {
    if (std::isnan(plain)) return p.defaultPlain;
    const double v = std::clamp(plain, p.minPlain, p.maxPlain);
    return p.stepCount > 0 ? std::floor(v + 0.5) : v;
}

// ホストのロケールで小数点が変わらないよう、printf と strtod は使わない。
std::string formatFixed(double value, int decimals) {
    std::array<char, 32> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                      std::chars_format::fixed, decimals);
    return std::string(buffer.data(), result.ptr);
}

char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return lower(x) == lower(y); });
}

std::string_view trim(std::string_view s) noexcept {
    const std::size_t first = s.find_first_not_of(" \t");
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

bool parseNumber(std::string_view text, std::string_view unit, double& value) noexcept {
    // from_chars は先頭の + を受け付けない。
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
        if (!text.empty() && text.front() == '-') return false;
    }
    double v = 0.0;
    const char* const end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, v);
    if (result.ec != std::errc{} || !std::isfinite(v)) return false;
    const std::string_view rest =
        trim(text.substr(static_cast<std::size_t>(result.ptr - text.data())));
    if (!rest.empty() && !equalsIgnoreCase(rest, unit)) return false;
    value = v;
    return true;
}

}  // namespace

const std::array<ParamInfo, kParamCount>& paramTable() noexcept { return kTable; }

const ParamInfo* findParam(std::uint32_t id) noexcept {
    for (const ParamInfo& p : kTable) {
        if (static_cast<std::uint32_t>(p.id) == id) return &p;
    }
    return nullptr;
}

double clampPlain(ParamId id, double plain) noexcept {
    const ParamInfo* p = findParam(id);
    return p ? clampTo(*p, plain) : 0.0;
}

double normalizedToPlain(ParamId id, double normalized) noexcept {
    const ParamInfo* p = findParam(id);
    if (!p) return 0.0;
    if (std::isnan(normalized)) return p->defaultPlain;
    const double n = std::clamp(normalized, 0.0, 1.0);
    if (p->stepCount > 0) {
        return p->minPlain + std::min<double>(p->stepCount, std::floor(n * (p->stepCount + 1)));
    }
    if (p->curve == ParamCurve::Exponential) {
        return clampTo(*p, p->minPlain * std::pow(p->maxPlain / p->minPlain, n));
    }
    return p->minPlain + n * (p->maxPlain - p->minPlain);
}

double plainToNormalized(ParamId id, double plain) noexcept {
    const ParamInfo* p = findParam(id);
    if (!p) return 0.0;
    const double v = clampTo(*p, plain);
    if (p->curve == ParamCurve::Exponential) {
        return std::log(v / p->minPlain) / std::log(p->maxPlain / p->minPlain);
    }
    return (v - p->minPlain) / (p->maxPlain - p->minPlain);
}

double pitchBendToBipolar(double plain) noexcept {
    return (clampPlain(ParamId::PitchBend, plain) - 0.5) * 2.0;
}

double intervalSyncQuarters(int index) noexcept {
    const int last = static_cast<int>(kSync.size()) - 1;
    return kSync[static_cast<std::size_t>(std::clamp(index, 0, last))].quarters;
}

std::string plainToText(ParamId id, double plain) {
    const ParamInfo* p = findParam(id);
    if (!p) return {};
    const double v = clampTo(*p, plain);
    if (p->isList) return choiceName(id, static_cast<int>(v));
    if (id == ParamId::BendRange) return std::string(kPlusMinus) + formatFixed(v, 0) + " st";
    if (id == ParamId::PitchBend) {
        const double bend = pitchBendToBipolar(v);
        // 丸めて 0 になる負の値を -0.00 と出さない。
        const std::string magnitude = formatFixed(std::fabs(bend), 2);
        return (bend < 0.0 && magnitude != "0.00" ? "-" : "+") + magnitude;
    }
    return formatFixed(std::fabs(v), 1) + " " + p->unit;
}

bool textToPlain(ParamId id, std::string_view text, double& plain) {
    const ParamInfo* p = findParam(id);
    if (!p) return false;
    text = trim(text);
    if (p->isList) {
        for (int i = 0; i <= p->stepCount; ++i) {
            if (equalsIgnoreCase(text, choiceName(id, i))) {
                plain = i;
                return true;
            }
        }
        return false;
    }
    if (id == ParamId::BendRange && text.substr(0, kPlusMinus.size()) == kPlusMinus) {
        text = trim(text.substr(kPlusMinus.size()));
    }
    double value = 0.0;
    if (!parseNumber(text, p->unit, value)) return false;
    if (id == ParamId::PitchBend) value = value / 2.0 + 0.5;
    plain = clampTo(*p, value);
    return true;
}

}  // namespace rpb
