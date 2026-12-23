#pragma once

#include <cmath>

#include "fx/FxSettings.h"
#include "fx/dsp/Pair.h"

namespace toanjam::fx
{

// How often controls are looked at. Longer blocks are cut to this, so a sound does not depend
// on the block size of the sound card.
struct Clock
{
    double sampleRate = 48000.0;
    int frames = 32; // per control step

    static Clock at(double sampleRate) { return { sampleRate, sampleRate < 60000.0 ? 32 : sampleRate < 120000.0 ? 64 : 128 }; }
    static constexpr int kMaxFrames = 128;
};

// A control on its way to a new setting, one control step at a time.
class Glide
{
public:
    void prepare(const Clock& clock, double seconds = 0.012) { pace_ = 1.0 - std::exp(-clock.frames / (seconds * clock.sampleRate)); }

    // Returns true when the value moved.
    bool step(double target, bool jump)
    {
        if (value_ == target)
            return false;
        value_ += (target - value_) * pace_;
        if (jump || std::abs(target - value_) < 1.0e-4 * std::abs(target) + 1.0e-7)
            value_ = target;
        return true;
    }

    double value() const { return value_; }

private:
    double pace_ = 1.0;
    double value_ = 0.0;
};

// A gain that is moved sample by sample.
class GainGlide
{
public:
    void prepare(const Clock& clock)
    {
        glide_.prepare(clock);
        perFrame_ = 1.0 / clock.frames;
    }

    void step(double target, bool jump)
    {
        now_ = glide_.value();
        glide_.step(target, jump);
        if (jump)
            now_ = glide_.value();
        slope_ = (glide_.value() - now_) * perFrame_;
    }

    double next() { return now_ += slope_; }

private:
    Glide glide_;
    double perFrame_ = 1.0;
    double now_ = 0.0;
    double slope_ = 0.0;
};

// One effect. All of it runs on the audio thread, except prepare().
class Unit
{
public:
    virtual ~Unit() = default;

    virtual void prepare(const Clock& clock) = 0;
    // Forgets all sound. Cheap enough for the audio thread.
    virtual void reset() = 0;
    // Once before every control step. jump = take the settings over at once.
    virtual void control(const FxValues& values, bool jump) = 0;
    virtual void process(Pair* samples, int count) = 0;
};

} // namespace toanjam::fx
