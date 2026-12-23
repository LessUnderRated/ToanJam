#pragma once

#include <array>
#include <atomic>

#include <JuceHeader.h>

namespace toanjam
{

// Carries MIDI from device threads to the audio thread, which never waits for them. Events keep
// their spacing within a block. System exclusive messages are left out.
class MidiInbox
{
public:
    // Any thread but the audio thread.
    void push(const juce::MidiMessage& message)
    {
        const auto size = message.getRawDataSize();
        if (size < 1 || size > 3)
            return;
        Event event;
        event.timeMs = message.getTimeStamp() * 1000.0;
        event.size = size;
        std::copy_n(message.getRawData(), size, event.bytes.begin());

        const juce::SpinLock::ScopedLockType lock(writers_);
        fifo_.write(1).forEach([&](int index) { events_[static_cast<std::size_t>(index)] = event; });
        active_.store(true, std::memory_order_relaxed);
    }

    // Audio thread. nowMs is the time at the end of the block being rendered.
    void drain(juce::MidiBuffer& block, int frames, double sampleRate, double nowMs)
    {
        fifo_.read(juce::jmin(kMostPerBlock, fifo_.getNumReady())).forEach([&](int index)
        {
            const auto& event = events_[static_cast<std::size_t>(index)];
            const auto age = juce::jlimit(0.0, static_cast<double>(frames), (nowMs - event.timeMs) * 0.001 * sampleRate);
            block.addEvent(event.bytes.data(), event.size, juce::jlimit(0, frames - 1, frames - static_cast<int>(age)));
        });
    }

    // While the audio thread is not running.
    void clear() { fifo_.reset(); }

    // True if anything came in since the last call.
    bool consumeActivity() { return active_.exchange(false, std::memory_order_relaxed); }

private:
    static constexpr int kMostPerBlock = 200; // 1800 bytes in a juce::MidiBuffer
    static constexpr int kCapacity = 1024;

    struct Event
    {
        double timeMs = 0.0;
        int size = 0;
        std::array<juce::uint8, 3> bytes {};
    };

    std::array<Event, kCapacity> events_ {};
    juce::AbstractFifo fifo_ { kCapacity };
    juce::SpinLock writers_;
    std::atomic<bool> active_ { false };
};

} // namespace toanjam
