#pragma once

#include <array>
#include <vector>

#include "fx/dsp/DelayLine.h"
#include "fx/dsp/Filters.h"

namespace toanjam::fx
{

// Echoes, straight or from side to side. The tone filters sit in the loop, so every echo is
// a little duller than the one before.
class Delay final : public Unit
{
public:
    static constexpr double kLongestSec = 2.0;

    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

    void setTempo(double bpm) { bpm_ = bpm; }

private:
    Clock clock_;
    double bpm_ = 120.0;
    bool pingPong_ = false;
    DelayLine line_;
    FadingTap tap_;
    Glide tone_;
    OnePole high_, low_;
    GainGlide feedback_, dry_, wet_;
};

// Feedback delay network of sixteen lines with a Hadamard matrix (Jot), fed through allpass
// diffusers. Every line loses exactly what it takes to reach -60 dB at the decay time.
class Reverb final : public Unit
{
public:
    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

private:
    static constexpr int kLines = 16;
    static constexpr int kDiffusers = 4;

    struct Diffuser
    {
        DelayLine line;
        int length = 1;
    };

    void setSize(ReverbType type);
    float readLine(std::size_t line, float ago) const;

    Clock clock_;
    DelayLine preDelay_;
    FadingTap preTap_;
    std::array<Diffuser, kDiffusers> diffusers_;
    double diffusion_ = 0.6;

    std::vector<float> memory_; // all lines, one after the other
    int lineSize_ = 0;
    int at_ = 0;
    int known_ = 0;
    std::array<float, kLines> length_ {};
    std::array<float, kLines> loss_ {};
    std::array<float, kLines> dull_ {};
    std::array<float, kLines> drift_ {}; // a slow wobble that keeps the tail from ringing
    std::array<float, kLines> driftStep_ {};
    float damping_ = 0.0f;
    double phase_ = 0.0;
    double scale_ = 1.0; // evens out loudness over size and decay

    Glide decay_, tone_;
    OnePole rumble_;
    GainGlide dry_, wet_;
};

} // namespace toanjam::fx
