#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include <JuceHeader.h>

#include "audio/AudioTypes.h"
#include "audio/BackingEqualizer.h"
#include "audio/BackingPlayer.h"
#include "audio/InputTap.h"
#include "audio/Limiter.h"
#include "audio/Mailbox.h"
#include "audio/Metronome.h"
#include "audio/MixerStrip.h"
#include "audio/PlayheadClock.h"
#include "audio/PlaySpan.h"
#include "audio/Recorder.h"
#include "audio/synth/ScoreSynth.h"

namespace toanjam
{

// Everything the controlling thread wants from the audio thread, sent as one value. The
// pointers belong to the sender, who keeps them alive until appliedSerial() has passed the
// state that dropped them.
struct EngineControl
{
    std::uint64_t serial = 0;

    bool playing = false;
    std::uint32_t playSerial = 0; // changes with every play, pause and stop
    double seekSec = 0.0;
    std::uint32_t seekSerial = 0;
    double rate = 1.0;
    LoopRegion loop;
    SpeedTrainer trainer;
    std::uint32_t trainerSerial = 0; // a change starts the trainer over
    double durationSec = 0.0;
    bool metronome = false;
    int countInMeasures = 0;
    bool countInOnLoop = false;

    std::array<ChannelState, kNumStrips> strips {};
    BackingEq eq;
    bool monitoring = false;
    InputSide inputSide = InputSide::left;

    const SongPlan* plan = nullptr;
    ScoreSynth* synth = nullptr;
    const BackingReader* backing = nullptr;
    juce::AudioProcessor* playAlongInsert = nullptr;
    juce::AudioProcessor* pluginHostInsert = nullptr;
    Recording* recording = nullptr;
};

// The whole engine as seen from the audio thread: one sample-accurate transport that the
// backing track, the score synth and the click all follow, and the mixer behind them. It
// knows nothing about devices, so tests and the mixdown run it by calling process().
//
// Rules while playing:
// - The loop turns when the playhead reaches its end. Switching a loop on, or moving it,
//   while the playhead is already past the end jumps to its start; seeking past the end on
//   purpose plays on outside it. Starting playback past the end starts at the loop start.
// - The speed trainer sets the rate while it is enabled and a loop is active. It starts over
//   when it is switched on or edited, when the loop is switched on, and on stop; moving the
//   loop edges keeps the rate reached so far. The normal rate waits underneath meanwhile.
// - Solo silences the other song strips (backing and score); the click and the player's own
//   input stay audible.
class EngineCore
{
public:
    // Not while process() may run. latencySec is what the device adds after process().
    void prepare(double sampleRate, double latencySec, bool followHostTime);

    void send(const EngineControl& control) { mailbox_.write(control); } // one thread at a time
    std::uint64_t appliedSerial() const { return appliedSerial_.load(std::memory_order_acquire); }

    // Null inputs read as silence.
    void process(const float* inputLeft, const float* inputRight, float* const* outputs, int outputCount,
                 int frames, double hostSec);

    const PlayheadClock& clock() const { return clock_; }
    PeakMeter& meter(int strip) { return strips_[static_cast<std::size_t>(strip)].meter(); }
    PeakMeter& inputMeter(int side) { return inputMeters_[static_cast<std::size_t>(side)]; }
    PeakMeter& outputMeter() { return outputMeter_; } // what leaves for the speakers
    const InputTap& inputTap() const { return inputTap_; }
    int latencyFrames() const { return limiter_.latencyFrames(); }

private:
    enum class Mode { stopped, countingIn, rolling };
    using Buffer = std::array<float, kChunkFrames>;
    struct Bus
    {
        Buffer left {}, right {};
        void clear() { left.fill(0.0f); right.fill(0.0f); }
        RecordBuses::Stereo view() const { return { left.data(), right.data() }; }
    };

    void applyControl();
    void applyStrips();
    void applyTransport(const EngineControl& before);
    void updateRate();
    bool trainerActive() const { return control_.trainer.enabled && control_.loop.isActive(); }
    double wantedRate() const { return trainerActive() ? trainerRate_ : control_.rate; }
    double rateAfterLoop() const;

    double positionSec() const { return stretchSec_ + static_cast<double>(stretchFrames_) * secPerFrame_; }
    double loopEndSec() const { return std::min(control_.loop.endSec, control_.durationSec); }
    bool loopAhead() const { return control_.loop.isActive() && !outsideLoop_ && loopEndSec() > control_.loop.startSec + 0.02; }
    void beginStretch(double songSec, bool jumped);
    void start(double songSec);
    void countIn(double songSec, bool jumped);
    void roll(double songSec, bool jumped);
    void halt(double songSec, bool jumped);
    void turnLoop();

    void renderChunk(const float* inputLeft, const float* inputRight, float* left, float* right, int frames);
    void renderSources(int frames);
    int framesUntil(double songSec) const;
    void renderInput(const float* left, const float* right, int frames);
    void runInsert(juce::AudioProcessor& processor, Bus& bus, int frames);

    double sampleRate_ = 48000.0;
    float gainStep_ = 0.001f;
    Mailbox<EngineControl> mailbox_;
    EngineControl control_;
    std::atomic<std::uint64_t> appliedSerial_ { 0 };

    Mode mode_ = Mode::stopped;
    Mode modeBeforePrepare_ = Mode::stopped;
    double stretchSec_ = 0.0;
    std::int64_t stretchFrames_ = 0;
    double secPerFrame_ = 1.0 / 48000.0;
    double rate_ = 1.0;
    double trainerRate_ = 1.0;
    int repeats_ = 0;
    bool outsideLoop_ = false;
    bool snapStrips_ = true;
    std::int64_t countInFrames_ = 0;

    PlayheadClock clock_;
    BackingPlayer backing_;
    BackingEqualizer equalizer_;
    Metronome metronome_;
    Limiter limiter_;
    StripArray strips_;
    std::array<PeakMeter, 2> inputMeters_;
    PeakMeter outputMeter_;
    InputTap inputTap_;
    juce::MidiBuffer noMidi_;

    Bus backingBus_, scoreBus_, clickBus_, inputBus_, processedBus_;
};

} // namespace toanjam
