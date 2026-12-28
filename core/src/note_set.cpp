#include "note_set.h"

#include <cstddef>
#include <limits>

namespace rpb {

namespace {

constexpr bool valid(int pitch) noexcept { return pitch >= 0 && pitch < NoteSet::kNumPitches; }

}  // namespace

void NoteSet::noteOn(int pitch) noexcept {
    if (!valid(pitch)) return;
    const auto p = static_cast<std::size_t>(pitch);
    if (count_[p] == std::numeric_limits<std::uint16_t>::max()) return;
    if (count_[p] == carried_[p]) freshSeq_[p] = nextSeq_++;
    if (!contains(pitch)) {
        seq_[p] = freshSeq_[p];
        ++size_;
    }
    ++count_[p];
    changed_ = true;
}

void NoteSet::noteOff(int pitch) noexcept {
    if (!valid(pitch)) return;
    const auto p = static_cast<std::size_t>(pitch);
    if (count_[p] == 0) return;
    const bool wasCarried = isCarried(p);
    --count_[p];
    if (pedal_) latched_[p] = true;
    if (carried_[p] > 0) {
        --carried_[p];
        if (pedal_) carriedLatch_[p] = true;
    }
    changed_ = true;
    release(p, wasCarried);
}

void NoteSet::setPedal(bool down) noexcept {
    pedal_ = down;
    if (down) return;
    for (std::size_t p = 0; p < latched_.size(); ++p) {
        if (!latched_[p]) continue;
        const bool wasCarried = isCarried(p);
        latched_[p] = false;
        carriedLatch_[p] = false;
        changed_ = true;
        release(p, wasCarried);
    }
}

void NoteSet::release(std::size_t p, bool wasCarried) noexcept {
    if (count_[p] == 0 && !latched_[p]) --size_;
    // 前からの分が全部離れ、新しい分だけが残った。オフが先に届いた場合と同じ順番にする。
    else if (wasCarried && !isCarried(p)) seq_[p] = freshSeq_[p];
}

void NoteSet::clear() noexcept {
    count_.fill(0);
    latched_.fill(false);
    carried_.fill(0);
    carriedLatch_.fill(false);
    size_ = 0;
    changed_ = false;
}

bool NoteSet::contains(int pitch) const noexcept {
    if (!valid(pitch)) return false;
    const auto p = static_cast<std::size_t>(pitch);
    return count_[p] > 0 || latched_[p];
}

std::uint64_t NoteSet::seq(int pitch) const noexcept {
    return valid(pitch) ? seq_[static_cast<std::size_t>(pitch)] : 0;
}

bool NoteSet::isAllNew() const noexcept {
    // 毎サンプル呼ばれるので、変化が無い普段は走査しない。
    if (empty() || !changed_) return false;
    for (std::size_t p = 0; p < count_.size(); ++p) {
        if (isCarried(p)) return false;
    }
    return true;
}

void NoteSet::markHeard() noexcept {
    if (!changed_) return;
    carried_ = count_;
    carriedLatch_ = latched_;
    changed_ = false;
}

}  // namespace rpb
