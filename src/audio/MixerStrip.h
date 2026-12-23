#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

#include "audio/AudioTypes.h"

namespace toanjam
{

// Highest level since the last look, written by one thread and read by another.
class PeakMeter
{
public:
    void push(float peak)
    {
        if (peak > peak_.load(std::memory_order_relaxed))
            peak_.store(peak, std::memory_order_relaxed);
    }
    float consume() { return peak_.exchange(0.0f, std::memory_order_relaxed); }

private:
    std::atomic<float> peak_ { 0.0f };
};

// Gain, balance and meter of one mixer channel. Centre and unity pass samples unchanged.
class MixerStrip
{
public:
    void setTarget(const ChannelState& state, bool anySolo)
    {
        const auto heard = !state.muted && (!anySolo || state.solo);
        const auto gain = heard ? std::max(0.0f, state.gain) : 0.0f;
        left_.target = gain * std::min(1.0f, 1.0f - state.pan);
        right_.target = gain * std::min(1.0f, 1.0f + state.pan);
    }

    void snapToTarget()
    {
        left_.current = left_.target;
        right_.current = right_.target;
    }

    bool isSilent() const { return left_.current == 0.0f && right_.current == 0.0f && left_.target == 0.0f && right_.target == 0.0f; }
    bool opens() const { return left_.target > 0.0f || right_.target > 0.0f; }

    // Scales in place. step is how far a gain may move per sample.
    void process(float* left, float* right, int frames, float step)
    {
        left_.apply(left, frames, step);
        right_.apply(right, frames, step);
        auto peak = 0.0f;
        for (int i = 0; i < frames; ++i)
            peak = std::max(peak, std::max(std::abs(left[i]), std::abs(right[i])));
        meter_.push(peak);
    }

    PeakMeter& meter() { return meter_; }

private:
    struct Ramp
    {
        float current = 0.0f;
        float target = 0.0f;

        void apply(float* samples, int frames, float step)
        {
            int i = 0;
            for (; i < frames && current != target; ++i)
            {
                current = current < target ? std::min(target, current + step) : std::max(target, current - step);
                samples[i] *= current;
            }
            if (current != 1.0f)
                for (; i < frames; ++i)
                    samples[i] *= current;
        }
    };

    Ramp left_;
    Ramp right_;
    PeakMeter meter_;
};

using StripArray = std::array<MixerStrip, kNumStrips>;

} // namespace toanjam
