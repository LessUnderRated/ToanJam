#include "fx/dsp/Amp.h"

#include "fx/dsp/Clipping.h"

namespace toanjam::fx
{

namespace
{
constexpr double kKnobDb = 2.4; // per step of a tone knob
constexpr double kBassHz = 120.0;
constexpr double kMidQ = 0.6;
constexpr double kPresenceHz = 4200.0;
constexpr double kPresenceDb = 1.6;
} // namespace

const AmpDesign& ampDesign(AmpVoicing voicing)
{
    //    lowCut  push        stages gain        couple edge     bias  bass  mid          treble       power sag   out   even
    static constexpr AmpDesign clean { 45.0, 2400.0, 2.0, 1, 2.0, 24.0, 20.0, 14000.0, 0.12, 2.0, 480.0, -4.5, 2600.0, 2.5, 0.9, 0.10, -4.5, 0.40 };
    static constexpr AmpDesign crunch { 90.0, 1100.0, 4.0, 2, 12.0, 50.0, 30.0, 10000.0, 0.22, 1.0, 650.0, 1.5, 2400.0, 2.0, 1.1, 0.22, -14.5, 0.12 };
    static constexpr AmpDesign highGain { 140.0, 1200.0, 5.0, 4, 34.0, 80.0, 50.0, 7000.0, 0.25, 5.0, 700.0, -2.0, 2500.0, 0.5, 1.0, 0.18, -15.5, 0.0 };
    static constexpr AmpDesign bass { 25.0, 800.0, 2.5, 2, 2.0, 36.0, 12.0, 7000.0, 0.15, 2.0, 550.0, -1.5, 2200.0, 2.5, 0.9, 0.15, -11.0, 0.25 };
    switch (voicing)
    {
        case AmpVoicing::clean: return clean;
        case AmpVoicing::crunch: return crunch;
        case AmpVoicing::highGain: return highGain;
        case AmpVoicing::bass: break;
    }
    return bass;
}

double Amp::toneDbAt(const FxValues& values, double hz)
{
    const auto& design = ampDesign(values.choice<AmpVoicing>(FxParam::ampVoicing));
    return lowShelfDbAt(hz, kBassHz, design.bassDb + (values[FxParam::ampBass] - 5.0) * kKnobDb)
           + bellDbAt(hz, design.midHz, kMidQ, design.midDb + (values[FxParam::ampMid] - 5.0) * kKnobDb)
           + highShelfDbAt(hz, design.trebleHz, design.trebleDb + (values[FxParam::ampTreble] - 5.0) * kKnobDb)
           + highShelfDbAt(hz, kPresenceHz, (values[FxParam::ampPresence] - 5.0) * kPresenceDb);
}

void Amp::prepare(const Clock& clock)
{
    clock_ = clock;
    oversampler_.prepare(clock);
    const Clock high { oversampler_.highRate(), clock.frames * oversampler_.factor() };
    stageGain_.prepare(high);
    for (auto* knob : { &bassKnob_, &midKnob_, &trebleKnob_, &presenceKnob_ })
        knob->prepare(clock);
    volume_.prepare(clock);
    loadAttack_ = 1.0 - std::exp(-1.0 / (0.008 * high.sampleRate));
    loadRelease_ = 1.0 - std::exp(-1.0 / (0.12 * high.sampleRate));
    dcBlock_.set(clock.sampleRate, 12.0);
    design_ = &ampDesign(AmpVoicing::clean);
    reset();
}

void Amp::reset()
{
    oversampler_.reset();
    for (auto* filter : { &lowCut_, &dcBlock_ })
        filter->reset();
    for (auto* filters : { &coupling_, &edge_ })
        for (auto& filter : *filters)
            filter.reset();
    for (auto* filter : { &push_, &bass_, &mid_, &treble_, &presence_ })
        filter->reset();
    load_ = 0.0;
}

void Amp::control(const FxValues& values, bool jump)
{
    const auto rate = oversampler_.highRate();
    if (jump)
    {
        design_ = &ampDesign(values.choice<AmpVoicing>(FxParam::ampVoicing));
        lowCut_.set(clock_.sampleRate, design_->lowCutHz);
        push_.bell(clock_.sampleRate, design_->pushHz, 0.5, design_->pushDb);
        for (auto& filter : coupling_)
            filter.set(rate, design_->couplingHz);
        for (auto& filter : edge_)
            filter.set(rate, design_->edgeHz);
    }

    const auto gainDb = design_->cleanDb + (design_->fullDb - design_->cleanDb) * values[FxParam::ampGain] * 0.1;
    stageGain_.step(fromDb(gainDb / design_->stages), jump);
    const auto evened = design_->evenOut * (gainDb - 0.5 * (design_->cleanDb + design_->fullDb));
    volume_.step(fromDb(values[FxParam::ampVolume] + design_->outputDb - evened), jump);

    const auto frames = jump ? 0 : clock_.frames;
    const auto highFrames = frames * oversampler_.factor();
    if (bassKnob_.step(values[FxParam::ampBass], jump) || jump)
        bass_.lowShelf(rate, kBassHz, design_->bassDb + (bassKnob_.value() - 5.0) * kKnobDb, highFrames);
    if (midKnob_.step(values[FxParam::ampMid], jump) || jump)
        mid_.bell(rate, design_->midHz, kMidQ, design_->midDb + (midKnob_.value() - 5.0) * kKnobDb, highFrames);
    if (trebleKnob_.step(values[FxParam::ampTreble], jump) || jump)
        treble_.highShelf(rate, design_->trebleHz, design_->trebleDb + (trebleKnob_.value() - 5.0) * kKnobDb, highFrames);
    if (presenceKnob_.step(values[FxParam::ampPresence], jump) || jump)
        presence_.highShelf(clock_.sampleRate, kPresenceHz, (presenceKnob_.value() - 5.0) * kPresenceDb, frames);
}

void Amp::distort(Pair* samples, int count)
{
    std::array<Pair, Clock::kMaxFrames * 8> gains;
    for (int i = 0; i < count; ++i)
        gains[static_cast<std::size_t>(i)] = stageGain_.next();

    // Each stage is a loop of its own: the filters wait on their last sample, the rest does not.
    for (int stage = 0; stage < design_->stages; ++stage)
    {
        const BiasedClip clip(stage % 2 == 0 ? design_->bias : -design_->bias);
        auto& coupling = coupling_[static_cast<std::size_t>(stage)];
        auto& edge = edge_[static_cast<std::size_t>(stage)];
        for (int i = 0; i < count; ++i)
            samples[i] = edge.lowPass(coupling.highPass(clip(gains[static_cast<std::size_t>(i)] * samples[i])));
    }

    bass_.process(samples, count);
    mid_.process(samples, count);
    treble_.process(samples, count);

    for (int i = 0; i < count; ++i)
    {
        const auto driven = design_->power * samples[i];
        const auto peak = driven.peak();
        load_ += (peak - load_) * (peak > load_ ? loadAttack_ : loadRelease_);
        samples[i] = softClip(driven * (1.0 / (1.0 + design_->sag * load_)));
    }
}

void Amp::process(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
        samples[i] = lowCut_.highPass(samples[i]);
    push_.process(samples, count);
    oversampler_.run(samples, count, [this](Pair* high, int highCount) { distort(high, highCount); });
    presence_.process(samples, count);
    for (int i = 0; i < count; ++i)
        samples[i] = volume_.next() * dcBlock_.highPass(samples[i]);
}

} // namespace toanjam::fx
