#include "process_block.h"

#include <algorithm>
#include <array>
#include <cstddef>

#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "rpb/beeper.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace rpb {

namespace {

// 規格ではパラメータ 1 つに列 1 本。MIDI のチャンネルごとに同じ ID の列を分けて渡す
// ホストがあっても足りるよう、余裕を持たせる(ベンドとペダルが 16 本ずつで 41 本)。
constexpr std::size_t kMaxQueues = 64;

// 1 つのパラメータの、まだ適用していない先頭の点。
struct Queue {
    IParamValueQueue* source = nullptr;
    ParamId id{};
    int32 next = 0;
    int32 count = 0;
    int32 offset = 0;
    ParamValue value = 0.0;

    // 次の読める点へ進む。無ければ false。
    bool advance() noexcept {
        while (next < count) {
            if (source->getPoint(next++, offset, value) == kResultTrue) return true;
        }
        return false;
    }
};

class ParamPoints {
public:
    explicit ParamPoints(IParameterChanges* changes) noexcept {
        const int32 total = changes ? changes->getParameterCount() : 0;
        for (int32 i = 0; i < total && size_ < queues_.size(); ++i) {
            IParamValueQueue* source = changes->getParameterData(i);
            if (!source) continue;
            const ParamInfo* info = findParam(source->getParameterId());
            if (!info) continue;
            Queue& q = queues_[size_];
            q = Queue{};
            q.source = source;
            q.id = info->id;
            q.count = source->getPointCount();
            if (q.advance()) ++size_;
        }
    }

    // 最も早く適用する点を持つ列。過去の位置は now とみなす。同じ位置なら先に渡された列。
    Queue* earliest(int32 now) noexcept {
        Queue* best = nullptr;
        for (std::size_t i = 0; i < size_; ++i) {
            Queue& q = queues_[i];
            if (!best || std::max(q.offset, now) < std::max(best->offset, now)) best = &q;
        }
        return best;
    }

    void pop(Queue* q) noexcept {
        if (q->advance()) return;
        std::move(q + 1, queues_.data() + size_, q);  // 列の順を保つ
        --size_;
    }

private:
    std::array<Queue, kMaxQueues> queues_;
    std::size_t size_ = 0;
};

class NoteEvents {
public:
    explicit NoteEvents(IEventList* events) noexcept
        : source_(events), count_(events ? events->getEventCount() : 0) {
        pop();
    }

    const Event* head() const noexcept { return hasHead_ ? &event_ : nullptr; }

    void pop() noexcept {
        hasHead_ = false;
        while (!hasHead_ && next_ < count_) {
            hasHead_ = source_->getEvent(next_++, event_) == kResultTrue &&
                       (event_.type == Event::kNoteOnEvent || event_.type == Event::kNoteOffEvent);
        }
    }

private:
    IEventList* source_;
    int32 count_;
    int32 next_ = 0;
    Event event_{};
    bool hasHead_ = false;
};

void applyNote(Beeper& beeper, const Event& e) noexcept {
    if (e.type == Event::kNoteOffEvent) beeper.noteOff(e.noteOff.pitch);
    else if (e.noteOn.velocity <= 0.0f) beeper.noteOff(e.noteOn.pitch);
    else beeper.noteOn(e.noteOn.pitch);
}

float* monoOutput(const ProcessData& data) noexcept {
    if (data.numSamples <= 0 || data.numOutputs < 1 || !data.outputs) return nullptr;
    const AudioBusBuffers& bus = data.outputs[0];
    return bus.numChannels >= 1 && bus.channelBuffers32 ? bus.channelBuffers32[0] : nullptr;
}

}  // namespace

void processBlock(Beeper& beeper, ProcessData& data) noexcept {
    const ProcessContext* context = data.processContext;
    if (context && (context->state & ProcessContext::kTempoValid)) beeper.setTempo(context->tempo);

    float* const out = monoOutput(data);
    const int32 end = std::max<int32>(data.numSamples, 0);
    int32 now = 0;
    bool isAllSilent = true;
    const auto renderTo = [&](int32 offset) {
        const int32 to = std::min(offset, end);
        if (to <= now) return;
        if (out) {
            // 書いた後に調べると、途中で鳴り終わったブロックまで無音と報告してしまう。
            isAllSilent = beeper.isSilent() && isAllSilent;
            beeper.render(out + now, to - now);
        }
        now = to;
    };

    ParamPoints points(data.inputParameterChanges);
    NoteEvents notes(data.inputEvents);
    for (;;) {
        Queue* const q = points.earliest(now);
        const Event* const e = notes.head();
        if (!q && !e) break;
        // どちらも終わり以降なら同じ位置として扱い、パラメータを先にする。
        const auto position = [&](int32 offset) { return std::clamp(offset, now, end); };
        if (q && (!e || position(q->offset) <= position(e->sampleOffset))) {
            renderTo(q->offset);
            beeper.setParam(q->id, normalizedToPlain(q->id, q->value));
            points.pop(q);
        } else {
            renderTo(e->sampleOffset);
            applyNote(beeper, *e);
            notes.pop();
        }
    }
    renderTo(end);

    if (out) data.outputs[0].silenceFlags = isAllSilent ? 1 : 0;
}

}  // namespace rpb
