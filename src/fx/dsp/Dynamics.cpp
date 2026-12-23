#include "fx/dsp/Dynamics.h"

#include "fx/dsp/Filters.h"

namespace toanjam::fx
{

namespace
{
constexpr double kHysteresis = 0.5;     // closes 6 dB below where it opens
constexpr double kHoldSec = 0.05;       // longer than one swing of a low B string
constexpr double kFollowSec = 0.02;
constexpr double kGateAttackSec = 0.0008;
constexpr double kClosedDb = 80.0;      // the release time is the time to fall this far
constexpr double kKneeDb = 8.0;

double pace(double seconds, double sampleRate) { return 1.0 - std::exp(-1.0 / (seconds * sampleRate)); }
} // namespace

void InputStage::prepare(const Clock& clock)
{
    clock_ = clock;
    gain_.prepare(clock);
    fall_ = 1.0 - pace(kFollowSec, clock.sampleRate);
    attack_ = pace(kGateAttackSec, clock.sampleRate);
    holdFrames_ = static_cast<int>(kHoldSec * clock.sampleRate);
    reset();
}

void InputStage::reset()
{
    level_ = gate_ = 0.0;
    held_ = 0;
    open_ = false;
}

void InputStage::control(const FxValues& values, bool jump)
{
    gain_.step(fromDb(values[FxParam::inputGain]), jump);
    const auto threshold = values[FxParam::gateThreshold];
    openAt_ = threshold > infoFor(FxParam::gateThreshold).low ? fromDb(threshold) : 0.0;
    closeAt_ = openAt_ * kHysteresis;
    release_ = fromDb(-kClosedDb / (values[FxParam::gateRelease] * 0.001 * clock_.sampleRate));
}

void InputStage::process(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        level_ = std::max(samples[i].peak(), level_ * fall_);
        if (level_ >= (open_ ? closeAt_ : openAt_))
        {
            open_ = true;
            held_ = holdFrames_;
        }
        else if (held_ > 0)
        {
            --held_;
        }
        else
        {
            open_ = false;
        }

        if (open_)
            gate_ += (1.0 - gate_) * attack_;
        else
            gate_ = gate_ > 1.0e-6 ? gate_ * release_ : 0.0;
        samples[i] *= gain_.next() * gate_;
    }
}

void Compressor::prepare(const Clock& clock)
{
    clock_ = clock;
    threshold_.prepare(clock);
    slope_.prepare(clock);
    level_.prepare(clock);
    reset();
}

void Compressor::control(const FxValues& values, bool jump)
{
    threshold_.step(values[FxParam::compThreshold], jump);
    slope_.step(1.0 - 1.0 / values[FxParam::compRatio], jump);
    level_.step(fromDb(values[FxParam::compLevel]), jump);
    attack_ = pace(values[FxParam::compAttack] * 0.001, clock_.sampleRate);
    release_ = pace(values[FxParam::compRelease] * 0.001, clock_.sampleRate);
}

double Compressor::wantedDb(double levelDb) const
{
    const auto over = levelDb - threshold_.value();
    if (over <= -0.5 * kKneeDb)
        return 0.0;
    if (over >= 0.5 * kKneeDb)
        return over * slope_.value();
    const auto into = over + 0.5 * kKneeDb;
    return slope_.value() * into * into / (2.0 * kKneeDb);
}

void Compressor::process(Pair* samples, int count)
{
    constexpr auto dbPerNeper = 8.685889638065035;
    for (int i = 0; i < count; ++i)
    {
        const auto wanted = wantedDb(dbPerNeper * std::log(samples[i].peak() + 1.0e-9));
        // The release is followed first so a waveform's own swings do not modulate the gain.
        held_ = std::max(wanted, held_ + (wanted - held_) * release_);
        reductionDb_ += (held_ - reductionDb_) * attack_;
        samples[i] *= level_.next() * std::exp(-reductionDb_ / dbPerNeper);
    }
}

} // namespace toanjam::fx
