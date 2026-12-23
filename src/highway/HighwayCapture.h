#pragma once

#include <memory>

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "highway/HighwaySettings.h"
#include "song/SongTypes.h"

namespace toanjam
{

// Draws the highway into images without a window, for tests, previews and video export.
// Currently Windows only: elsewhere isReady() is false. Use it from one thread.
class HighwayCapture
{
public:
    struct Moment
    {
        double timeSec = 0.0;
        LoopRegion loop;
        int countInBeats = 0;
    };

    struct FrameTimes
    {
        double buildMs = 0.0;  // working out the scene
        double submitMs = 0.0; // handing it to OpenGL
        double gpuMs = 0.0;    // waiting for the card to finish it
    };

    HighwayCapture();
    ~HighwayCapture();

    bool isReady() const;
    void setSong(const Song& song, std::size_t trackIndex);
    // Null when the capture is not ready.
    juce::Image render(const Moment& moment, int width, int height, const HighwaySettings& settings);
    const FrameTimes& lastTimes() const { return times_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    FrameTimes times_;
};

// One frame as a PNG file, replacing it if it exists.
bool renderHighwayToFile(const Song& song, std::size_t trackIndex, double timeSec, int width, int height,
                         const HighwaySettings& settings, const juce::File& file);

} // namespace toanjam
