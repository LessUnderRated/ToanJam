#include "audio/SilentDevice.h"

namespace toanjam
{

SilentDevice::SilentDevice(Render render)
    : juce::Thread("Silent audio device"), render_(std::move(render))
{
}

SilentDevice::~SilentDevice()
{
    stop();
}

void SilentDevice::start(double sampleRate)
{
    stop();
    sampleRate_ = sampleRate;
    startThread(Priority::high);
}

void SilentDevice::stop()
{
    stopThread(-1);
}

void SilentDevice::run()
{
    const auto frames = static_cast<int>(sampleRate_ * 0.01);
    juce::AudioBuffer<float> unheard(2, frames);
    auto due = hostSeconds();
    while (!threadShouldExit())
    {
        const auto now = hostSeconds();
        if (now - due > 0.25)
            due = now; // the machine slept; do not race to catch up
        for (; due <= now; due += frames / sampleRate_)
            render_(unheard.getArrayOfWritePointers(), 2, frames, due);
        wait(5);
    }
}

} // namespace toanjam
