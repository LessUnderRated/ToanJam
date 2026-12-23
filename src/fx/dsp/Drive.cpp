#include "fx/dsp/Drive.h"

#include "fx/dsp/Clipping.h"

namespace toanjam::fx
{

namespace
{
struct Pedal
{
    double lowCutHz;  // before the clipping
    double highCutHz; // before the clipping, and between two stages of it
    int stages;
    double quietDb;   // gain with the drive knob down
    double loudDb;    // and all the way up
};

constexpr Pedal pedalFor(DriveType type)
{
    switch (type)
    {
        case DriveType::overdrive: return { 620.0, 9000.0, 1, 8.0, 42.0 };
        case DriveType::distortion: return { 110.0, 6500.0, 2, 16.0, 58.0 };
        case DriveType::fuzz: break;
    }
    return { 45.0, 4200.0, 2, 28.0, 62.0 };
}

// Tone knob 0-10 to the corner of a gentle low pass.
double toneHz(double tone) { return 650.0 * std::pow(2.0, tone * 0.4); }
} // namespace

void Drive::prepare(const Clock& clock)
{
    oversampler_.prepare(clock);
    const Clock high { oversampler_.highRate(), clock.frames * oversampler_.factor() };
    gain_.prepare(high);
    toneMix_.prepare(high);
    tone_.prepare(clock);
    level_.prepare(clock);
    dcBlock_.set(clock.sampleRate, 12.0);
    reset();
}

void Drive::reset()
{
    oversampler_.reset();
    for (auto* filter : { &lowCut_, &highCut_, &edge_, &coupling_, &toneLow_, &toneHigh_, &dcBlock_ })
        filter->reset();
}

void Drive::control(const FxValues& values, bool jump)
{
    const auto rate = oversampler_.highRate();
    if (jump)
    {
        type_ = values.choice<DriveType>(FxParam::driveType);
        const auto pedal = pedalFor(type_);
        lowCut_.set(rate, pedal.lowCutHz);
        highCut_.set(rate, pedal.highCutHz);
        edge_.set(rate, pedal.highCutHz);
        coupling_.set(rate, 60.0);
        toneHigh_.set(rate, 1100.0);
        if (type_ == DriveType::fuzz)
            toneLow_.set(rate, 480.0);
    }
    const auto pedal = pedalFor(type_);
    // Sharing the gain between two stages with a filter between them keeps the edges they make
    // slow enough for the oversampling.
    gain_.step(fromDb((pedal.quietDb + (pedal.loudDb - pedal.quietDb) * values[FxParam::driveAmount] * 0.1) / pedal.stages), jump);
    level_.step(fromDb(values[FxParam::driveLevel]), jump);
    toneMix_.step(values[FxParam::driveTone] * 0.1, jump);
    if (tone_.step(values[FxParam::driveTone], jump) && type_ != DriveType::fuzz)
        toneLow_.set(rate, toneHz(tone_.value()));
}

// Clips the upper strings and lets the low end of the plain signal through beside it.
void Drive::overdrive(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        const auto clipped = softClip(gain_.next() * highCut_.lowPass(lowCut_.highPass(x)));
        samples[i] = toneLow_.lowPass(0.6 * x + 0.24 * clipped);
    }
}

void Drive::distortion(Pair* samples, int count)
{
    const BiasedClip first(0.12);
    const BiasedClip second(-0.2);
    for (int i = 0; i < count; ++i)
    {
        const auto gain = gain_.next();
        const auto driven = first(gain * highCut_.lowPass(lowCut_.highPass(samples[i])));
        const auto hard = second(gain * edge_.lowPass(coupling_.highPass(driven)));
        samples[i] = toneLow_.lowPass(0.2 * hard);
    }
}

// Two lopsided stages, then a tone knob that pans between the bottom and the top.
void Drive::fuzz(Pair* samples, int count)
{
    const BiasedClip first(0.6);
    const BiasedClip second(-0.35);
    for (int i = 0; i < count; ++i)
    {
        const auto gain = gain_.next();
        const auto driven = first(gain * highCut_.lowPass(lowCut_.highPass(samples[i])));
        const auto squared = second(gain * edge_.lowPass(coupling_.highPass(driven)));
        const auto mix = toneMix_.next();
        samples[i] = 0.26 * ((1.0 - mix) * 1.5 * toneLow_.lowPass(squared) + mix * toneHigh_.highPass(squared));
    }
}

void Drive::process(Pair* samples, int count)
{
    oversampler_.run(samples, count, [this](Pair* high, int highCount)
    {
        switch (type_)
        {
            case DriveType::overdrive: overdrive(high, highCount); break;
            case DriveType::distortion: distortion(high, highCount); break;
            case DriveType::fuzz: fuzz(high, highCount); break;
        }
    });
    for (int i = 0; i < count; ++i)
        samples[i] = level_.next() * dcBlock_.highPass(samples[i]);
}

} // namespace toanjam::fx
