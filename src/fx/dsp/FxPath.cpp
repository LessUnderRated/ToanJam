#include "fx/dsp/FxPath.h"

namespace toanjam::fx
{

namespace
{
constexpr double kSilence = 1.0e-5;
constexpr double kQuietSec = Delay::kLongestSec + 0.1; // silence between two echoes can last this long
constexpr double kLongestRingSec = 12.0;
} // namespace

void FxPath::prepare(const Clock& clock)
{
    clock_ = clock;
    for (int i = 0; i < kFxModuleCount; ++i)
        unitFor(static_cast<FxModule>(i)).prepare(clock);
    impulse_ = nullptr;
    state_ = State::idle;
}

Unit& FxPath::unitFor(FxModule module)
{
    switch (module)
    {
        case FxModule::input: return input_;
        case FxModule::compressor: return compressor_;
        case FxModule::drive: return drive_;
        case FxModule::amp: return amp_;
        case FxModule::cabinet: return cabinet_;
        case FxModule::equaliser: return equaliser_;
        case FxModule::modulation: return modulation_;
        case FxModule::delay: return delay_;
        case FxModule::reverb: return reverb_;
        case FxModule::output: break;
    }
    return output_;
}

void FxPath::start(const FxValues& values, const Impulse* impulse)
{
    values_ = values;
    impulse_ = impulse;
    cabinet_.setImpulse(impulse);

    unitCount_ = 0;
    auto tail = -1;
    for (const auto module : values.order)
        if (values.isOn(module))
        {
            if (tail < 0 && (module == FxModule::delay || module == FxModule::reverb))
                tail = unitCount_;
            auto& unit = unitFor(module);
            unit.reset();
            unit.control(values, true);
            units_[static_cast<std::size_t>(unitCount_++)] = &unit;
        }
    fadeAt_ = tail < 0 ? unitCount_ : tail;
    go(State::warming, kWarmSec);
}

void FxPath::go(State state, double seconds)
{
    state_ = state;
    left_ = length_ = juce::jmax(1, static_cast<int>(seconds * clock_.sampleRate));
}

void FxPath::finishState()
{
    switch (state_)
    {
        case State::entering:
            state_ = State::playing;
            break;
        case State::leaving:
            state_ = fadeAt_ < unitCount_ ? State::ringing : State::idle;
            ringing_ = quiet_ = 0;
            break;
        case State::stopping:
            state_ = State::idle;
            break;
        case State::idle:
        case State::warming:
        case State::playing:
        case State::ringing:
            break;
    }
}

void FxPath::control(double bpm)
{
    if (state_ == State::idle)
        return;
    if (left_ <= 0)
        finishState();
    if (state_ == State::ringing
        && (quiet_ > static_cast<int>(kQuietSec * clock_.sampleRate) || ringing_ > static_cast<int>(kLongestRingSec * clock_.sampleRate)))
        stop();
    delay_.setTempo(bpm);
    for (int i = 0; i < unitCount_; ++i)
        units_[static_cast<std::size_t>(i)]->control(values_, false);
}

void FxPath::run(int first, int last, Pair* samples, int count)
{
    for (int i = first; i < last; ++i)
        units_[static_cast<std::size_t>(i)]->process(samples, count);
}

void FxPath::fade(Pair* samples, int count, bool in)
{
    for (int i = 0; i < count; ++i)
    {
        const auto t = juce::jmax(0.0, static_cast<double>(left_ - i) / length_);
        const auto gain = t * t * (3.0 - 2.0 * t);
        samples[i] *= in ? 1.0 - gain : gain;
    }
}

void FxPath::process(const Pair* input, Pair* output, int count)
{
    if (state_ == State::idle)
        return;

    std::array<Pair, Clock::kMaxFrames> samples;
    const auto hears = state_ != State::ringing && state_ != State::stopping;
    if (hears)
    {
        std::copy_n(input, count, samples.begin());
        run(0, fadeAt_, samples.data(), count);
    }
    if (state_ == State::entering || state_ == State::leaving)
        fade(samples.data(), count, state_ == State::entering);

    if (state_ != State::warming)
    {
        run(fadeAt_, unitCount_, samples.data(), count);
        if (state_ == State::stopping)
            fade(samples.data(), count, false);

        auto peak = 0.0;
        for (int i = 0; i < count; ++i)
        {
            output[i] += samples[static_cast<std::size_t>(i)];
            peak = juce::jmax(peak, samples[static_cast<std::size_t>(i)].peak());
        }
        ringing_ += count;
        quiet_ = peak > kSilence ? 0 : quiet_ + count;
    }
    left_ = juce::jmax(0, left_ - count);
}

} // namespace toanjam::fx
