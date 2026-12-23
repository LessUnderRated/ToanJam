#include "fx/dsp/Modulation.h"

#include <numbers>

namespace toanjam::fx
{

namespace
{
constexpr double kLongestMs = 40.0;

double wave(double phase) { return std::sin(2.0 * std::numbers::pi * phase); }
} // namespace

void Modulation::prepare(const Clock& clock)
{
    clock_ = clock;
    line_.prepare(static_cast<int>(kLongestMs * 0.001 * clock.sampleRate));
    depth_.prepare(clock, 0.03);
    for (auto* gain : { &feedback_, &dry_, &wet_ })
        gain->prepare(clock);
    phase_ = 0.0;
    reset();
}

void Modulation::reset()
{
    line_.clear();
    fedBack_ = {};
    memory_ = {};
}

void Modulation::control(const FxValues& values, bool jump)
{
    if (jump)
        type_ = values.choice<ModType>(FxParam::modType);
    phase_ += values[FxParam::modRate] * clock_.frames / clock_.sampleRate;
    phase_ -= std::floor(phase_);
    depth_.step(values[FxParam::modDepth] * 0.01, jump);
    feedback_.step(values[FxParam::modFeedback] * 0.01, jump);

    const auto turn = values[FxParam::modMix] * 0.01 * std::numbers::pi * 0.5;
    dry_.step(std::cos(turn), jump);
    wet_.step(std::sin(turn), jump);

    switch (type_)
    {
        case ModType::chorus: aimChorus(jump); break;
        case ModType::flanger: aimFlanger(jump); break;
        case ModType::phaser: aimPhaser(jump); break;
        case ModType::tremolo:
            ramps_[0].aim(1.0 - depth_.value() * (0.5 + 0.5 * wave(phase_)), clock_.frames, jump);
            break;
    }
}

// Two voices a side, spread evenly over the turn of the wave.
void Modulation::aimChorus(bool jump)
{
    constexpr std::array centreMs { 9.0, 11.0, 17.0, 14.5 };
    constexpr std::array offset { 0.0, 0.25, 0.5, 0.75 };
    for (std::size_t i = 0; i < ramps_.size(); ++i)
        ramps_[i].aim((centreMs[i] + 4.5 * depth_.value() * wave(phase_ + offset[i])) * 0.001 * clock_.sampleRate, clock_.frames, jump);
}

void Modulation::aimFlanger(bool jump)
{
    for (std::size_t side = 0; side < 2; ++side)
    {
        const auto sweep = 0.5 + 0.5 * wave(phase_ + 0.2 * static_cast<double>(side));
        ramps_[side].aim((0.35 + 5.5 * depth_.value() * sweep * sweep) * 0.001 * clock_.sampleRate, clock_.frames, jump);
    }
}

void Modulation::aimPhaser(bool jump)
{
    for (std::size_t side = 0; side < 2; ++side)
    {
        const auto hz = 650.0 * std::pow(2.0, 1.9 * depth_.value() * wave(phase_ + 0.15 * static_cast<double>(side)));
        const auto t = std::tan(std::numbers::pi * hz / clock_.sampleRate);
        ramps_[side].aim((t - 1.0) / (t + 1.0), clock_.frames, jump);
    }
}

void Modulation::chorus(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        line_.push(x);
        const auto first = line_.read(ramps_[0].next(), ramps_[1].next());
        const auto second = line_.read(ramps_[2].next(), ramps_[3].next());
        samples[i] = dry_.next() * x + wet_.next() * 0.72 * (first + second);
    }
}

void Modulation::flanger(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        line_.push(x + feedback_.next() * fedBack_);
        fedBack_ = line_.read(ramps_[0].next() + 1.0, ramps_[1].next() + 1.0);
        samples[i] = dry_.next() * x + wet_.next() * fedBack_;
    }
}

void Modulation::phaser(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        const Pair a(ramps_[0].next(), ramps_[1].next());
        auto y = x + feedback_.next() * fedBack_;
        for (auto& memory : memory_)
        {
            const auto out = a * y + memory;
            memory = y - a * out;
            y = out;
        }
        fedBack_ = y;
        samples[i] = dry_.next() * x + wet_.next() * y;
    }
}

void Modulation::tremolo(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
        samples[i] *= ramps_[0].next();
}

void Modulation::process(Pair* samples, int count)
{
    switch (type_)
    {
        case ModType::chorus: chorus(samples, count); break;
        case ModType::flanger: flanger(samples, count); break;
        case ModType::phaser: phaser(samples, count); break;
        case ModType::tremolo: tremolo(samples, count); break;
    }
}

} // namespace toanjam::fx
