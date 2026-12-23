#pragma once

#include <functional>

#include <JuceHeader.h>

namespace toanjam
{

// Stands in for a sound card when there is none: asks for blocks at the pace a device would,
// so the song still runs and everything that follows the playhead keeps working.
class SilentDevice final : private juce::Thread
{
public:
    using Render = std::function<void(float* const* outputs, int outputCount, int frames, double hostSec)>;

    explicit SilentDevice(Render render);
    ~SilentDevice() override;

    static constexpr double latencySec = 0.04; // more than a block plus the worst wake-up delay

    void start(double sampleRate);
    void stop();
    bool isRunning() const { return isThreadRunning(); }

private:
    void run() override;

    Render render_;
    double sampleRate_ = 48000.0;
};

inline double hostSeconds() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

} // namespace toanjam
