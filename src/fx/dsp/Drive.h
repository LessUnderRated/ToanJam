#pragma once

#include "fx/dsp/Filters.h"
#include "fx/dsp/Oversampler.h"

namespace toanjam::fx
{

// Three pedals in one box. Level 0 dB comes out about as loud as a firmly played guitar.
class Drive final : public Unit
{
public:
    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

    double delay() const { return oversampler_.delay(); }

private:
    void overdrive(Pair* samples, int count);
    void distortion(Pair* samples, int count);
    void fuzz(Pair* samples, int count);

    Oversampler oversampler_;
    DriveType type_ = DriveType::overdrive;
    GainGlide gain_;
    GainGlide level_;
    Glide tone_;
    OnePole lowCut_;
    OnePole highCut_;
    OnePole coupling_;
    OnePole edge_;
    OnePole toneLow_;
    OnePole toneHigh_;
    GainGlide toneMix_;
    OnePole dcBlock_;
};

} // namespace toanjam::fx
