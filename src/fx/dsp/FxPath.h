#pragma once

#include <array>

#include "fx/dsp/Amp.h"
#include "fx/dsp/Drive.h"
#include "fx/dsp/Dynamics.h"
#include "fx/dsp/Modulation.h"
#include "fx/dsp/Space.h"
#include "fx/dsp/Tone.h"

namespace toanjam::fx
{

class OutputStage final : public Unit
{
public:
    void prepare(const Clock& clock) override { gain_.prepare(clock); }
    void reset() override {}
    void control(const FxValues& values, bool jump) override { gain_.step(std::pow(10.0, values[FxParam::outputLevel] * 0.05), jump); }
    void process(Pair* samples, int count) override
    {
        for (int i = 0; i < count; ++i)
            samples[i] *= gain_.next();
    }

private:
    GainGlide gain_;
};

// One complete set of effects in a fixed order. Everything that cannot be changed smoothly,
// such as a module switched on, another amp or another preset, is done by starting a second
// path and fading over to it.
//
// The fade sits in front of the first module that has a tail. So the echoes and reverb of the
// old sound ring out while the new one plays, nothing is heard twice, and the distortion in
// front of it can stop at once.
class FxPath
{
public:
    enum class State
    {
        idle,
        warming, // hears the guitar but is not heard, so filters and levels settle first
        entering,
        playing,
        leaving,
        ringing, // only the tail of what was played before
        stopping
    };

    static constexpr double kWarmSec = 0.045;
    static constexpr double kFadeSec = 0.025;

    void prepare(const Clock& clock);

    void start(const FxValues& values, const Impulse* impulse);
    void enter() { go(State::entering, kFadeSec); }
    void leave() { go(State::leaving, kFadeSec); }
    void stop() { go(State::stopping, 0.01); }
    void silence() { state_ = State::idle; }

    void aim(const FxValues& values) { values_ = values; } // same modules, order and choices only
    void control(double bpm); // before every control step

    // Adds this path's sound to the output.
    void process(const Pair* input, Pair* output, int count);

    State state() const { return state_; }
    bool isWarm() const { return state_ == State::warming && left_ <= 0; }
    int ringingFrames() const { return ringing_; }
    const Impulse* impulse() const { return impulse_; }
    const FxValues& values() const { return values_; }

    double delayOf(FxModule module) const { return module == FxModule::drive ? drive_.delay() : amp_.delay(); } // in samples
    const InputStage& input() const { return input_; }
    const Compressor& compressor() const { return compressor_; }

private:
    void go(State state, double seconds);
    void finishState();
    Unit& unitFor(FxModule module);
    void run(int first, int last, Pair* samples, int count);
    void fade(Pair* samples, int count, bool in);

    Clock clock_;
    InputStage input_;
    Compressor compressor_;
    Drive drive_;
    Amp amp_;
    Cabinet cabinet_;
    Equaliser equaliser_;
    Modulation modulation_;
    Delay delay_;
    Reverb reverb_;
    OutputStage output_;

    std::array<Unit*, kFxModuleCount> units_ {}; // that are on, in order
    int unitCount_ = 0;
    int fadeAt_ = 0; // the first unit with a tail, or the end

    FxValues values_;
    const Impulse* impulse_ = nullptr;
    State state_ = State::idle;
    int left_ = 0;   // frames until the state is over
    int length_ = 1;
    int ringing_ = 0;
    int quiet_ = 0;
};

} // namespace toanjam::fx
