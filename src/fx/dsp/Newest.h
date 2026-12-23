#pragma once

#include <array>
#include <atomic>

namespace toanjam::fx
{

// Hands the newest value from one thread to another. Neither waits, and values the reader was
// too slow for are skipped.
template <typename T>
class Newest
{
public:
    void write(const T& value)
    {
        slots_[back_] = value;
        back_ = middle_.exchange(back_ | kFresh, std::memory_order_acq_rel) & kIndex;
    }

    const T& read()
    {
        if ((middle_.load(std::memory_order_relaxed) & kFresh) != 0)
            front_ = middle_.exchange(front_, std::memory_order_acq_rel) & kIndex;
        return slots_[front_];
    }

private:
    static constexpr unsigned kIndex = 3;
    static constexpr unsigned kFresh = 4;

    std::array<T, 3> slots_ {};
    std::atomic<unsigned> middle_ { 1 };
    unsigned back_ = 0;
    unsigned front_ = 2;
};

} // namespace toanjam::fx
