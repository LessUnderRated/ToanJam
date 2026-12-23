#pragma once

namespace toanjam
{

constexpr int kChunkFrames = 256; // the engine works in chunks no longer than this

// A stretch of output over which song time runs evenly: no seek, loop or rate change inside.
struct PlaySpan
{
    int offset = 0; // first frame within the chunk
    int frames = 0;
    bool rolling = false; // false while stopped or counting in
    double startSec = 0.0;
    double secPerFrame = 0.0;
    double endSec = 1.0e12; // events from here on belong to the next round of the loop

    int frameOf(double timeSec) const
    {
        const auto frame = (timeSec - startSec) / secPerFrame + 0.5;
        return frame <= 0.0 ? 0 : frame >= frames ? frames : static_cast<int>(frame);
    }
};

// Authored notes can sit a few milliseconds off the beat a loop or seek was snapped to.
constexpr double kSnapToleranceSec = 0.010;

} // namespace toanjam
