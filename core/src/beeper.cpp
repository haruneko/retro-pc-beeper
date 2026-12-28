#include "rpb/beeper.h"

#include <algorithm>
#include <cmath>

#include "fade.h"
#include "note_set.h"
#include "pitch.h"
#include "speaker_filter.h"
#include "square_osc.h"
#include "stepper.h"

namespace rpb {

namespace {

constexpr double kLevel = 0.2512;  // -12 dBFS

enum class State { Idle, Sounding, Releasing };

}  // namespace

static_assert(Beeper::kLatencySamples == SquareOsc::kLatencySamples);

struct Beeper::Impl {
    // 設定と、最後に届いた値。reset では消さない。
    double sampleRate = 44100.0;
    bool sync = false;
    double intervalMs = 0.0;
    double syncQuarters = 0.0;
    double bpm = 120.0;
    Order order = Order::LowFirst;
    double fadeInMs = 0.0;
    double fadeOutMs = 0.0;
    double bendRange = 0.0;
    double bend = 0.0;
    bool realPitch = false;
    bool realSpeaker = false;

    // 演奏状態。
    State state = State::Idle;
    NoteSet notes;
    Stepper stepper;
    Fade fade;
    SquareOsc osc;
    SpeakerFilter speaker;
    bool speakerRinging = false;

    // 上の値から決まるもの。
    double riseStep = 1.0;
    double fallStep = 1.0;
    double phaseInc = 0.0;
    int phaseIncPitch = -1;  // phaseInc を計算した音程。-1 なら計算し直す

    void setParam(ParamId id, double plain);
    void updateFadeSteps();
    double interval() const;
    void startFromHead();
    void updateState();
    double nextSample();
    bool isSilent() const;
};

void Beeper::Impl::setParam(ParamId id, double plain) {
    const double v = clampPlain(id, plain);
    const bool isOn = v >= 0.5;
    switch (id) {
        case ParamId::IntervalMode: sync = isOn; break;
        case ParamId::IntervalTime: intervalMs = v; break;
        case ParamId::IntervalSync: syncQuarters = intervalSyncQuarters(static_cast<int>(v)); break;
        case ParamId::Order: order = isOn ? Order::PressOrder : Order::LowFirst; break;
        case ParamId::FadeIn: fadeInMs = v; updateFadeSteps(); break;
        case ParamId::FadeOut: fadeOutMs = v; updateFadeSteps(); break;
        case ParamId::BendRange: bendRange = v; phaseIncPitch = -1; break;
        case ParamId::RealPitch: realPitch = isOn; phaseIncPitch = -1; break;
        case ParamId::RealSpeaker:
            if (isOn && !realSpeaker) {
                speaker.reset();
                speakerRinging = false;
            }
            realSpeaker = isOn;
            break;
        case ParamId::PitchBend: bend = pitchBendToBipolar(v); phaseIncPitch = -1; break;
        case ParamId::Sustain: notes.setPedal(isOn); break;
    }
}

void Beeper::Impl::updateFadeSteps() {
    riseStep = fadeStep(fadeInMs, sampleRate);
    fallStep = fadeStep(fadeOutMs, sampleRate);
}

double Beeper::Impl::interval() const {
    return sync ? intervalFromTempo(syncQuarters, bpm, sampleRate) : intervalFromMs(intervalMs, sampleRate);
}

void Beeper::Impl::startFromHead() {
    stepper.start(notes, order, interval());
    fade.rise();
    state = State::Sounding;
}

// DESIGN §3.4 の表と、区間の切り替え。
void Beeper::Impl::updateState() {
    if (notes.empty()) {
        if (state == State::Sounding) {
            fade.fall();
            state = State::Releasing;
        }
        return;
    }
    if (state == State::Idle) osc.restartPhase();
    if (state != State::Sounding || notes.isAllNew()) {
        startFromHead();
    } else if (stepper.due()) {
        stepper.advance(notes, order, interval());
    }
}

double Beeper::Impl::nextSample() {
    updateState();
    notes.markHeard();

    if (stepper.pitch() != phaseIncPitch) {
        phaseIncPitch = stepper.pitch();
        phaseInc = beepFrequency(phaseIncPitch, bend * bendRange, realPitch, sampleRate) / sampleRate;
    }

    if (state != State::Idle) {
        const double step = state == State::Sounding ? riseStep : fallStep;
        const double gain = fade.advance(step) * kLevel;
        if (step >= 1.0) osc.jumpGain(gain);
        else osc.slideGain(gain);
        if (state == State::Releasing && gain == 0.0) state = State::Idle;
    }

    double y = osc.next(phaseInc);
    stepper.tick();
    if (realSpeaker) {
        y = speaker.process(y);
        // 鳴っている間に呼ぶと、波形の途中で状態を消しうる。
        speakerRinging = !(state == State::Idle && osc.isDrained() && speaker.settle());
    }
    return y;
}

bool Beeper::Impl::isSilent() const {
    return state == State::Idle && notes.empty() && osc.isDrained() && !(realSpeaker && speakerRinging);
}

Beeper::Beeper() : impl_(std::make_unique<Impl>()) {
    for (const ParamInfo& p : paramTable()) impl_->setParam(p.id, p.defaultPlain);
}

Beeper::~Beeper() = default;

void Beeper::prepare(double sampleRate) {
    impl_->sampleRate = sampleRate;
    impl_->osc.prepare();
    impl_->speaker.prepare(sampleRate);
    impl_->updateFadeSteps();
    impl_->phaseIncPitch = -1;
}

void Beeper::reset() {
    impl_->state = State::Idle;
    impl_->notes.clear();
    impl_->fade.reset();
    impl_->osc.reset();
    impl_->speaker.reset();
    impl_->speakerRinging = false;
}

void Beeper::setParam(ParamId id, double plain) { impl_->setParam(id, plain); }

void Beeper::setTempo(double bpm) {
    if (std::isfinite(bpm) && bpm > 0.0) impl_->bpm = bpm;
}

void Beeper::noteOn(int pitch) { impl_->notes.noteOn(pitch); }

void Beeper::noteOff(int pitch) { impl_->notes.noteOff(pitch); }

void Beeper::setBend(double value) {
    if (std::isnan(value)) return;
    impl_->bend = std::clamp(value, -1.0, 1.0);
    impl_->phaseIncPitch = -1;
}

void Beeper::setPedal(bool down) { impl_->notes.setPedal(down); }

void Beeper::render(float* out, int numSamples) {
    for (int i = 0; i < numSamples; ++i) {
        if (impl_->isSilent()) {
            std::fill(out + i, out + numSamples, 0.0f);
            return;
        }
        out[i] = static_cast<float>(impl_->nextSample());
    }
}

bool Beeper::isSilent() const { return impl_->isSilent(); }

}  // namespace rpb
