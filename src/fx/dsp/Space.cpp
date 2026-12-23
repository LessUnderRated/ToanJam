#include "fx/dsp/Space.h"

#include <numbers>

namespace toanjam::fx
{

namespace
{
// Up to the middle the effect is added to the guitar; from there on the guitar is faded out.
double dryGain(double percent) { return std::min(1.0, 2.0 - percent * 0.02); }
double wetGain(double percent) { return std::min(1.0, percent * 0.02); }

struct Size
{
    double scale;
    double diffusion;
};

constexpr Size sizeFor(ReverbType type)
{
    switch (type)
    {
        case ReverbType::room: return { 0.5, 0.55 };
        case ReverbType::plate: return { 0.8, 0.7 };
        case ReverbType::hall: break;
    }
    return { 1.45, 0.62 };
}

constexpr std::array kLineMs { 23.11, 25.73, 28.37, 29.71, 33.13, 35.89, 37.39, 40.07, 41.93, 45.31, 47.17, 50.53, 52.73, 56.09, 58.91, 65.37 };
constexpr std::array kDiffuserMs { 4.77, 3.59, 12.73, 9.31 };
constexpr double kLargest = 1.45;
constexpr double kDriftMs = 0.6;
constexpr double kDriftHz = 0.6;
constexpr double kLongestPreDelayMs = 150.0;
} // namespace

// ---------------------------------------------------------------- Delay

void Delay::prepare(const Clock& clock)
{
    clock_ = clock;
    line_.prepare(static_cast<int>(kLongestSec * clock.sampleRate) + 1);
    tap_.prepare(clock);
    tone_.prepare(clock);
    low_.set(clock.sampleRate, 90.0);
    for (auto* gain : { &feedback_, &dry_, &wet_ })
        gain->prepare(clock);
    reset();
}

void Delay::reset()
{
    line_.clear();
    high_.reset();
    low_.reset();
}

void Delay::control(const FxValues& values, bool jump)
{
    if (jump)
        pingPong_ = values[FxParam::delayPingPong] > 0.5f;
    auto seconds = syncedDelaySec(values[FxParam::delaySync], bpm_).value_or(values[FxParam::delayTime] * 0.001);
    while (seconds > kLongestSec)
        seconds *= 0.5;
    tap_.aim(juce::jmax(1, juce::roundToInt(seconds * clock_.sampleRate)), jump);

    if (tone_.step(values[FxParam::delayTone], jump) || jump)
        high_.set(clock_.sampleRate, 900.0 * std::pow(2.0, tone_.value() * 0.38));
    feedback_.step(values[FxParam::delayFeedback] * 0.01, jump);
    dry_.step(dryGain(values[FxParam::delayMix]), jump);
    wet_.step(wetGain(values[FxParam::delayMix]), jump);
}

void Delay::process(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        const auto echo = tap_.read(line_);
        const auto again = feedback_.next() * echo;
        const auto in = pingPong_ ? Pair(x.mean() + again.right(), again.left()) : x + again;
        line_.push(low_.highPass(high_.lowPass(in)));
        samples[i] = dry_.next() * x + wet_.next() * echo;
    }
}

// ---------------------------------------------------------------- Reverb

void Reverb::prepare(const Clock& clock)
{
    clock_ = clock;
    const auto frames = [&](double ms) { return static_cast<int>(ms * 0.001 * clock.sampleRate) + 1; };
    preDelay_.prepare(frames(kLongestPreDelayMs));
    preTap_.prepare(clock);
    for (std::size_t i = 0; i < diffusers_.size(); ++i)
        diffusers_[i].line.prepare(frames(kDiffuserMs[i]));
    lineSize_ = juce::nextPowerOfTwo(frames(kLineMs.back() * kLargest + kDriftMs) + 4);
    memory_.assign(static_cast<std::size_t>(lineSize_ * kLines), 0.0f);
    decay_.prepare(clock);
    tone_.prepare(clock);
    dry_.prepare(clock);
    wet_.prepare(clock);
    rumble_.set(clock.sampleRate, 130.0);
    setSize(ReverbType::room);
    reset();
}

void Reverb::reset()
{
    preDelay_.clear();
    for (auto& diffuser : diffusers_)
        diffuser.line.clear();
    known_ = 0;
    dull_ = {};
    rumble_.reset();
}

void Reverb::setSize(ReverbType type)
{
    const auto size = sizeFor(type);
    diffusion_ = size.diffusion;
    for (std::size_t i = 0; i < kLineMs.size(); ++i)
        length_[i] = static_cast<float>(kLineMs[i] * size.scale * 0.001 * clock_.sampleRate);
    for (std::size_t i = 0; i < diffusers_.size(); ++i)
        diffusers_[i].length = juce::jmax(1, static_cast<int>(kDiffuserMs[i] * std::min(1.0, size.scale) * 0.001 * clock_.sampleRate));
}

void Reverb::control(const FxValues& values, bool jump)
{
    if (jump)
        setSize(values.choice<ReverbType>(FxParam::reverbType));

    if (decay_.step(values[FxParam::reverbDecay], jump) || jump)
    {
        auto power = 0.0;
        for (std::size_t i = 0; i < loss_.size(); ++i)
        {
            const auto loss = std::pow(10.0, -3.0 * length_[i] / (decay_.value() * clock_.sampleRate));
            loss_[i] = static_cast<float>(loss);
            power += 1.0 / (1.0 - loss * loss);
        }
        scale_ = std::sqrt(8.0 / power);
    }
    if (tone_.step(values[FxParam::reverbTone], jump) || jump)
    {
        const auto hz = 1400.0 * std::pow(2.0, tone_.value() * 0.36);
        damping_ = static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * std::min(0.45, hz / clock_.sampleRate)));
    }
    preTap_.aim(1 + juce::roundToInt(values[FxParam::reverbPreDelay] * 0.001 * clock_.sampleRate), jump);
    dry_.step(dryGain(values[FxParam::reverbMix]), jump);
    wet_.step(wetGain(values[FxParam::reverbMix]) * scale_, jump);

    phase_ += kDriftHz * clock_.frames / clock_.sampleRate;
    phase_ -= std::floor(phase_);
    for (std::size_t i = 0; i < drift_.size(); ++i)
    {
        const auto wobble = std::sin(2.0 * std::numbers::pi * (phase_ + static_cast<double>(i) / kLines));
        const auto target = static_cast<float>(kDriftMs * 0.001 * clock_.sampleRate * (0.5 + 0.5 * wobble));
        driftStep_[i] = jump ? 0.0f : (target - drift_[i]) / static_cast<float>(clock_.frames);
        if (jump)
            drift_[i] = target;
    }
}

float Reverb::readLine(std::size_t line, float ago) const
{
    const auto whole = static_cast<int>(ago);
    if (whole + 1 > known_)
        return 0.0f;
    const auto* samples = memory_.data() + line * static_cast<std::size_t>(lineSize_);
    const auto t = ago - static_cast<float>(whole);
    const auto a = samples[(at_ - whole) & (lineSize_ - 1)];
    const auto b = samples[(at_ - whole - 1) & (lineSize_ - 1)];
    return a + t * (b - a);
}

void Reverb::process(Pair* samples, int count)
{
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        preDelay_.push(rumble_.highPass(x));
        auto in = preTap_.read(preDelay_);
        for (auto& diffuser : diffusers_)
        {
            const auto late = diffuser.line.read(diffuser.length);
            const auto fresh = in - diffusion_ * late;
            diffuser.line.push(fresh);
            in = late + diffusion_ * fresh;
        }

        std::array<float, kLines> v;
        for (std::size_t line = 0; line < v.size(); ++line)
        {
            drift_[line] += driftStep_[line];
            dull_[line] += damping_ * (readLine(line, length_[line] + drift_[line]) * loss_[line] - dull_[line]);
            v[line] = dull_[line];
        }
        // Even lines to the left and odd ones to the right, with alternating signs.
        std::array<float, 2> sides {};
        for (std::size_t line = 0; line < v.size(); ++line)
            sides[line % 2] += line % 4 < 2 ? v[line] : -v[line];
        const Pair wet(sides[0], sides[1]);

        for (std::size_t span = 1; span < v.size(); span *= 2)
            for (std::size_t a = 0; a < v.size(); a += 2 * span)
                for (std::size_t b = a; b < a + span; ++b)
                {
                    const auto sum = v[b] + v[b + span];
                    v[b + span] = v[b] - v[b + span];
                    v[b] = sum;
                }

        at_ = (at_ + 1) & (lineSize_ - 1);
        known_ = juce::jmin(known_ + 1, lineSize_ - 1);
        const std::array<float, 2> feed { static_cast<float>(in.left()), static_cast<float>(in.right()) };
        for (std::size_t line = 0; line < v.size(); ++line)
            memory_[line * static_cast<std::size_t>(lineSize_) + static_cast<std::size_t>(at_)] = feed[line % 2] + 0.25f * v[line]; // 1 / sqrt(kLines) keeps the matrix lossless

        samples[i] = dry_.next() * x + wet_.next() * wet;
    }
}

} // namespace toanjam::fx
