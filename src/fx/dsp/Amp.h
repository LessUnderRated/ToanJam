#pragma once

#include <array>

#include "fx/dsp/Filters.h"
#include "fx/dsp/Oversampler.h"

namespace toanjam::fx
{

// How one kind of amplifier is built.
struct AmpDesign
{
    double lowCutHz;     // tightens the low end before it distorts
    double pushHz;       // a band pushed into the preamp harder than the rest
    double pushDb;
    int stages;
    double cleanDb;      // preamp gain with the gain knob down
    double fullDb;       // and all the way up
    double couplingHz;   // high pass between stages
    double edgeHz;       // low pass between stages
    double bias;         // how lopsided the stages clip
    double bassDb;       // the voicing's own balance, with every tone knob at 5
    double midHz;
    double midDb;
    double trebleHz;
    double trebleDb;
    double power;        // drive into the power stage
    double sag;          // how far it gives way under load
    double outputDb;     // makes the voicings equally loud at medium gain
    double evenOut;      // share of the gain knob's loudness that is taken back, 0-1
};

const AmpDesign& ampDesign(AmpVoicing voicing);

// Input filter, up to four gain stages with filters between them, tone controls and a power
// stage that sags. What distorts, and the filters between, run oversampled.
class Amp final : public Unit
{
public:
    // The tone controls together with the voicing's own balance, for drawing.
    static double toneDbAt(const FxValues& values, double hz);

    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

    double delay() const { return oversampler_.delay(); }

private:
    static constexpr int kMaxStages = 4;

    void distort(Pair* samples, int count); // at the high rate

    Clock clock_;
    Oversampler oversampler_;
    const AmpDesign* design_ = nullptr;

    OnePole lowCut_;
    Svf push_;
    GainGlide stageGain_;
    std::array<OnePole, kMaxStages> coupling_;
    std::array<OnePole, kMaxStages> edge_;

    Glide bassKnob_, midKnob_, trebleKnob_, presenceKnob_;
    Svf bass_, mid_, treble_, presence_;

    double load_ = 0.0;
    double loadAttack_ = 0.0;
    double loadRelease_ = 0.0;

    GainGlide volume_;
    OnePole dcBlock_;
};

} // namespace toanjam::fx
