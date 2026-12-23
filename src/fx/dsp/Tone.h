#pragma once

#include <array>

#include "fx/dsp/Convolver.h"
#include "fx/dsp/Filters.h"

namespace toanjam::fx
{

// Speaker cabinet, then the microphone's place in front of it and two cuts.
class Cabinet final : public Unit
{
public:
    // What the microphone and the cuts add to the impulse response, for drawing.
    static double shapeDbAt(const FxValues& values, double hz);

    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

    void setImpulse(const Impulse* impulse) { convolver_.setImpulse(impulse); } // follow with reset()

private:
    Clock clock_;
    Convolver convolver_;
    Glide mic_, lowCut_, highCut_;
    Svf micShelf_, lowCutFilter_, highCutFilter_;
};

class Equaliser final : public Unit
{
public:
    static constexpr int kBands = 5;
    // Gain of the whole equaliser at a frequency, for drawing its curve.
    static double gainDbAt(const FxValues& values, double hz);

    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

private:
    Clock clock_;
    std::array<Glide, kBands> gains_;
    std::array<Svf, kBands> filters_;
};

} // namespace toanjam::fx
