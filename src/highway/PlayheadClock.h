#pragma once

namespace toanjam::highway
{

// Turns the transport position, which moves in audio-block sized steps, into one that
// moves evenly on every frame. It runs on the display's clock and leans gently towards
// each new reading, so it can neither jitter nor drift.
class PlayheadClock
{
public:
    // Call once per frame. running is false while paused or counting in.
    double advance(double clockSec, double transportSec, bool running, double rate);

private:
    double shown_ = 0.0;
    double lastClock_ = 0.0;
    double lastReading_ = 0.0;
    double lastReadingClock_ = 0.0;
    bool moving_ = false;
};

} // namespace toanjam::highway
