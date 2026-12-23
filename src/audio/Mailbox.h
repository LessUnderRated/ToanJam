#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace toanjam
{

// Newest-value mailbox for one writer and one reader. Neither side ever waits, and
// values the reader was too slow for are skipped.
template <typename T>
class Mailbox
{
public:
    void write(const T& value)
    {
        slots_[back_] = value;
        back_ = middle_.exchange(back_ | kFresh, std::memory_order_acq_rel) & kIndexMask;
    }

    // The reference stays valid until the next read().
    const T& read()
    {
        if ((middle_.load(std::memory_order_relaxed) & kFresh) != 0)
            front_ = middle_.exchange(front_, std::memory_order_acq_rel) & kIndexMask;
        return slots_[front_];
    }

private:
    static constexpr unsigned kIndexMask = 3;
    static constexpr unsigned kFresh = 4;

    std::array<T, 3> slots_ {};
    std::atomic<unsigned> middle_ { 1 };
    unsigned back_ = 0;
    unsigned front_ = 2;
};

// One writer that never waits, any number of readers that retry if they catch it mid-write.
template <typename T>
class SeqLock
{
    static_assert(std::is_trivially_copyable_v<T>);

public:
    SeqLock() { write(T {}); }

    void write(const T& value)
    {
        std::array<std::uint64_t, kWords> words {};
        std::memcpy(words.data(), &value, sizeof(T));

        const auto version = version_.load(std::memory_order_relaxed);
        version_.store(version + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (std::size_t i = 0; i < kWords; ++i)
            words_[i].store(words[i], std::memory_order_relaxed);
        version_.store(version + 2, std::memory_order_release);
    }

    T read() const
    {
        std::array<std::uint64_t, kWords> words {};
        for (;;)
        {
            const auto before = version_.load(std::memory_order_acquire);
            for (std::size_t i = 0; i < kWords; ++i)
                words[i] = words_[i].load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if ((before & 1) == 0 && before == version_.load(std::memory_order_relaxed))
                break;
        }
        T value;
        std::memcpy(&value, words.data(), sizeof(T));
        return value;
    }

private:
    static constexpr std::size_t kWords = (sizeof(T) + 7) / 8;

    std::atomic<std::uint32_t> version_ { 0 };
    std::array<std::atomic<std::uint64_t>, kWords> words_ {};
};

} // namespace toanjam
