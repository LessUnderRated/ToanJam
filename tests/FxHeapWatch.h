#pragma once

#include <atomic>
#include <functional>
#include <thread>

#include <JuceHeader.h>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #undef small
#endif

namespace toanjam::fxtest
{

// Finds out whether some work uses the heap, malloc and new alike. The work runs on a thread
// of its own while the calling thread holds the heap's lock: if it wants memory it gets stuck.
class HeapWatch
{
public:
    HeapWatch() : thread_([this] { run(); }) {}
    ~HeapWatch()
    {
        quit_ = true;
        thread_.join();
    }

    bool usesHeap(const std::function<void()>& work)
    {
        work_ = &work;
#if JUCE_WINDOWS
        const auto heap = GetProcessHeap();
        HeapLock(heap);
#endif
        busy_ = true;
        const auto start = juce::Time::getMillisecondCounter();
        while (busy_ && juce::Time::getMillisecondCounter() - start < 1500)
            std::this_thread::yield();
        const auto stuck = busy_.load();
#if JUCE_WINDOWS
        HeapUnlock(heap);
#endif
        while (busy_)
            std::this_thread::yield();
        return stuck;
    }

private:
    void run()
    {
        while (!quit_)
        {
            if (busy_)
            {
                (*work_)();
                busy_ = false;
            }
            std::this_thread::yield();
        }
    }

    const std::function<void()>* work_ = nullptr;
    std::atomic<bool> busy_ { false };
    std::atomic<bool> quit_ { false };
    std::thread thread_;
};

} // namespace toanjam::fxtest
