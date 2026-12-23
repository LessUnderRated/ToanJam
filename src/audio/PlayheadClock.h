#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "audio/Mailbox.h"

namespace toanjam
{

// Says where in the song the listener is right now. The audio thread logs each stretch of
// even playback against a running count of output frames and stamps every block with the
// host time; a delay-locked loop smooths out callback jitter. Any thread can then ask for
// the frame leaving the speakers at this instant and the song position it belongs to.
class PlayheadClock
{
public:
    struct Reading
    {
        double songSec = 0.0;
        double rate = 1.0;
        int countInBeats = 0;
        std::uint32_t seekSerial = 0;
        std::uint32_t endedSerial = 0; // the play command that ran out of song
    };

    // Audio thread.
    void prepare(double sampleRate, double latencySec, bool followHostTime);
    // jumped: the listener asked for this place, so it shows at once instead of when it is heard.
    void beginStretch(double songSec, double secPerFrame, double rate, bool jumped);
    void beginCountIn(double songSec, double rate, double framesPerBeat, double totalFrames, bool jumped);
    void setSeekSerial(std::uint32_t serial) { state_.seekSerial = serial; }
    void setEndedSerial(std::uint32_t serial) { state_.endedSerial = serial; }
    void advance(int frames) { frame_ += frames; }
    void publish(double blockStartHostSec, int blockFrames);

    // Any thread.
    Reading read(double hostSec) const;

private:
    struct Stretch
    {
        std::int64_t startFrame;
        double songSec;
        double secPerFrame;
        double rate;
        double framesPerBeat; // above 0 while counting in
        double countInFrames;
        std::int64_t jumped;
    };
    static constexpr int kStretches = 16;

    struct State
    {
        double hostSec;       // when the device asked for hostFrame
        double hostFrame;
        double secPerFrame;   // of the device, as measured
        double latencyFrames;
        double renderedFrame;
        std::int64_t followHostTime;
        std::int64_t newest;  // index of the last stretch, counting from the first ever
        std::uint32_t seekSerial;
        std::uint32_t endedSerial;
        std::array<Stretch, kStretches> stretches;
    };

    void add(const Stretch& stretch);

    std::int64_t frame_ = 0; // frames rendered since the engine was made, never goes back
    double nominalSecPerFrame_ = 1.0 / 48000.0;
    bool locked_ = false;
    State state_ {};
    SeqLock<State> shared_;
    mutable std::atomic<double> latestHeard_ { 0.0 }; // keeps the playhead from ever stepping back
};

} // namespace toanjam
