#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace toanjam
{

// The newest stretch of dry input, written by the audio thread and copied out by any
// number of readers (tuner, note detection) without either side waiting.
class InputTap
{
public:
    static constexpr int capacity = 1 << 15;

    void push(const float* samples, int count)
    {
        auto at = written_.load(std::memory_order_relaxed);
        for (int i = 0; i < count; ++i)
            ring_[static_cast<std::size_t>(at++ & kMask)].store(samples[i], std::memory_order_relaxed);
        written_.store(at, std::memory_order_release);
    }

    // Copies the latest samples, oldest first. Returns how many samples were ever written, so
    // a reader can tell whether anything is new.
    std::int64_t copyLatest(float* destination, int count) const
    {
        const auto end = written_.load(std::memory_order_acquire);
        for (int i = 0; i < count; ++i)
        {
            const auto at = end - count + i;
            destination[i] = at < 0 ? 0.0f : ring_[static_cast<std::size_t>(at & kMask)].load(std::memory_order_relaxed);
        }
        return end;
    }

private:
    static constexpr std::int64_t kMask = capacity - 1;

    std::array<std::atomic<float>, capacity> ring_ {};
    std::atomic<std::int64_t> written_ { 0 };
};

} // namespace toanjam
