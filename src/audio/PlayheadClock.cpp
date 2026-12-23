#include "audio/PlayheadClock.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr double kLoopHz = 0.6;       // how quickly the clock follows drift between callbacks
constexpr double kRelockSec = 0.08;   // a gap this long means the stream restarted
constexpr double kMaxDrift = 0.003;
constexpr double kTwoPi = 6.283185307179586;
} // namespace

void PlayheadClock::prepare(double sampleRate, double latencySec, bool followHostTime)
{
    nominalSecPerFrame_ = 1.0 / sampleRate;
    state_.secPerFrame = nominalSecPerFrame_;
    state_.latencyFrames = latencySec * sampleRate;
    state_.followHostTime = followHostTime ? 1 : 0;
    locked_ = false;
}

void PlayheadClock::add(const Stretch& stretch)
{
    ++state_.newest;
    state_.stretches[static_cast<std::size_t>(state_.newest % kStretches)] = stretch;
}

void PlayheadClock::beginStretch(double songSec, double secPerFrame, double rate, bool jumped)
{
    add({ frame_, songSec, secPerFrame, rate, 0.0, 0.0, jumped ? 1 : 0 });
}

void PlayheadClock::beginCountIn(double songSec, double rate, double framesPerBeat, double totalFrames, bool jumped)
{
    add({ frame_, songSec, 0.0, rate, framesPerBeat, totalFrames, jumped ? 1 : 0 });
}

void PlayheadClock::publish(double blockStartHostSec, int blockFrames)
{
    const auto blockStart = static_cast<double>(frame_ - blockFrames);
    const auto elapsed = blockStart - state_.hostFrame;
    const auto expected = state_.hostSec + elapsed * state_.secPerFrame;
    const auto error = blockStartHostSec - expected;

    if (!locked_ || std::abs(error) > kRelockSec || elapsed <= 0.0)
    {
        locked_ = true;
        state_.hostSec = blockStartHostSec;
        state_.secPerFrame = nominalSecPerFrame_;
    }
    else
    {
        const auto omega = std::min(0.5, kTwoPi * kLoopHz * elapsed * nominalSecPerFrame_);
        state_.hostSec = expected + std::sqrt(2.0) * omega * error;
        state_.secPerFrame = std::clamp(state_.secPerFrame + omega * omega * error / elapsed,
                                        nominalSecPerFrame_ * (1.0 - kMaxDrift), nominalSecPerFrame_ * (1.0 + kMaxDrift));
    }
    state_.hostFrame = blockStart;
    state_.renderedFrame = static_cast<double>(frame_);
    shared_.write(state_);
}

PlayheadClock::Reading PlayheadClock::read(double hostSec) const
{
    const auto state = shared_.read();
    auto heard = state.renderedFrame;
    if (state.followHostTime != 0)
    {
        heard = state.hostFrame + (hostSec - state.hostSec) / state.secPerFrame - state.latencyFrames;
        heard = std::min(heard, state.renderedFrame);

        auto latest = latestHeard_.load(std::memory_order_relaxed);
        while (heard > latest && !latestHeard_.compare_exchange_weak(latest, heard, std::memory_order_relaxed)) {}
        heard = std::max(heard, latest);
    }

    Reading reading;
    reading.seekSerial = state.seekSerial;
    reading.endedSerial = state.endedSerial;
    if (state.newest == 0)
        return reading;

    const auto oldest = std::max<std::int64_t>(1, state.newest - kStretches + 1);
    const auto at = [&state](std::int64_t index) -> const Stretch&
    {
        return state.stretches[static_cast<std::size_t>(index % kStretches)];
    };
    auto index = state.newest;
    while (index > oldest && at(index).jumped == 0 && static_cast<double>(at(index).startFrame) > heard)
        --index;

    const auto& stretch = at(index);
    auto since = std::max(0.0, heard - static_cast<double>(stretch.startFrame));
    if (index < state.newest)
        since = std::min(since, static_cast<double>(at(index + 1).startFrame - stretch.startFrame));
    reading.songSec = stretch.songSec + since * stretch.secPerFrame;
    reading.rate = stretch.rate;
    if (stretch.framesPerBeat > 0.0)
        reading.countInBeats = static_cast<int>(
            std::ceil(std::max(0.0, stretch.countInFrames - since) / stretch.framesPerBeat - 1.0e-6));
    return reading;
}

} // namespace toanjam
