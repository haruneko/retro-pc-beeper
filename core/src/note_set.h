#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace rpb {

// 押さえている音の集合(DESIGN §3.1)。範囲外の音程は無視する。
class NoteSet {
public:
    static constexpr int kNumPitches = 128;

    void noteOn(int pitch) noexcept;
    void noteOff(int pitch) noexcept;
    void setPedal(bool down) noexcept;
    // 集合を空にする。ペダルの値は残す(§6)。
    void clear() noexcept;

    bool empty() const noexcept { return size_ == 0; }
    bool contains(int pitch) const noexcept;
    // 集合に入った順番。集合に無い音程では意味を持たない。
    std::uint64_t seq(int pitch) const noexcept;

    // 鳴らし直しの判定(§3.4)。サンプルを作るたびに markHeard() を呼び、次のサンプルの直前に
    // isAllNew() を見る。前のサンプルから残る音が 1 つも無ければ真。空の集合では偽。
    bool isAllNew() const noexcept;
    void markHeard() noexcept;

private:
    bool isCarried(std::size_t p) const noexcept { return carried_[p] > 0 || carriedLatch_[p]; }
    void release(std::size_t p, bool wasCarried) noexcept;

    std::array<std::uint16_t, kNumPitches> count_{};
    std::array<bool, kNumPitches> latched_{};
    std::array<std::uint64_t, kNumPitches> seq_{};
    // 前のサンプルから続いている分。オフは古い方のオンから消す。
    std::array<std::uint16_t, kNumPitches> carried_{};
    std::array<bool, kNumPitches> carriedLatch_{};
    std::array<std::uint64_t, kNumPitches> freshSeq_{};
    bool changed_ = false;
    std::uint64_t nextSeq_ = 0;
    int size_ = 0;
    bool pedal_ = false;
};

}  // namespace rpb
