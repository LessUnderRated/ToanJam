#pragma once

#include <array>

#include "fx/dsp/DelayLine.h"

namespace toanjam::fx
{

class Modulation final : public Unit
{
public:
    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

private:
    // Moves in a straight line between two control steps.
    struct Ramp
    {
        double now = 0.0, slope = 0.0;
        void aim(double target, int frames, bool jump)
        {
            if (jump)
                now = target;
            slope = (target - now) / frames;
        }
        double next() { return now += slope; }
    };

    static constexpr int kPhaserStages = 6;

    void aimChorus(bool jump);
    void aimFlanger(bool jump);
    void aimPhaser(bool jump);
    void chorus(Pair* samples, int count);
    void flanger(Pair* samples, int count);
    void phaser(Pair* samples, int count);
    void tremolo(Pair* samples, int count);

    Clock clock_;
    ModType type_ = ModType::chorus;
    double phase_ = 0.0;
    Glide depth_;
    GainGlide feedback_, dry_, wet_;
    std::array<Ramp, 4> ramps_; // delay times, allpass coefficients or a gain
    DelayLine line_;
    Pair fedBack_;
    std::array<Pair, kPhaserStages> memory_;
};

} // namespace toanjam::fx
