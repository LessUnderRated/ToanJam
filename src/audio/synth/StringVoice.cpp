#include "audio/synth/StringVoice.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr float kPi = 3.14159265358979f;
constexpr float kLowestHz = 22.0f;
constexpr float kBrightHz = 4000.0f;
constexpr float kMaxDelaySlew = 0.12f; // samples per sample, keeps a hammer-on from clicking
constexpr float kSilence = 2.0e-5f;

float smoothStep(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float onePolePhaseDelay(float pole, float w)
{
    return std::atan2(pole * std::sin(w), 1.0f - pole * std::cos(w)) / w;
}

float allpassPhaseDelay(float a, float w)
{
    return 1.0f - 2.0f / w * std::atan2(a * std::sin(w), 1.0f + a * std::cos(w));
}

// Allpass coefficient whose delay falls off by the asked amount between two partials.
float solveDispersion(float delayDrop, float w1, float w10)
{
    if (delayDrop < 0.005f)
        return 0.0f;
    auto low = -0.95f, high = 0.0f;
    for (int i = 0; i < 14; ++i)
    {
        const auto middle = 0.5f * (low + high);
        const auto drop = allpassPhaseDelay(middle, w1) - allpassPhaseDelay(middle, w10);
        (drop > delayDrop ? low : high) = middle;
    }
    return high;
}
} // namespace

void StringVoice::prepare(double sampleRate, std::uint32_t seed)
{
    sampleRate_ = sampleRate;
    const auto longest = static_cast<int>(sampleRate / kLowestHz) + 8;
    auto size = 1;
    while (size < longest)
        size *= 2;
    line_.assign(static_cast<std::size_t>(size), 0.0f);
    mask_ = size - 1;
    excitation_.assign(static_cast<std::size_t>(longest), 0.0f);
    seed_ = seed;
    silence();
}

void StringVoice::silence()
{
    std::fill(line_.begin(), line_.end(), 0.0f);
    dispersionIn_.fill(0.0f);
    dispersionOut_.fill(0.0f);
    loopState_ = 0.0f;
    peak_ = 0.0f;
    excitationLength_ = excitationIndex_ = 0;
    active_ = false;
}

float StringVoice::readDelay(float delay) const
{
    // Third order Lagrange around the two nearest samples.
    const auto whole = static_cast<int>(delay);
    const auto f = delay - static_cast<float>(whole);
    const auto at = [this, whole](int offset)
    {
        return line_[static_cast<std::size_t>((writeIndex_ - whole + offset) & mask_)];
    };
    const auto a = at(1), b = at(0), c = at(-1), d = at(-2);
    const auto fp = f + 1.0f, fm = f - 1.0f, f2 = f - 2.0f;
    return -a * f * fm * f2 * (1.0f / 6.0f) + b * fp * fm * f2 * 0.5f - c * fp * f * f2 * 0.5f
         + d * fp * f * fm * (1.0f / 6.0f);
}

void StringVoice::updateLoop(float pitch)
{
    const auto rate = static_cast<float>(sampleRate_);
    frequency_ = std::clamp(midiToHz(pitch), kLowestHz, rate / 10.0f);
    period_ = rate / frequency_;
    const auto w = 2.0f * kPi / period_;

    const auto has = [this](Technique technique) { return hasTechnique(techniques_, technique); };
    auto sustain = patch_.sustainSec * std::pow(110.0f / frequency_, 0.2f);
    auto bright = patch_.brightSustainSec;
    if (has(Technique::mute))
    {
        sustain = 0.09f;
        bright = 0.035f;
    }
    else if (released_)
    {
        sustain = std::min(sustain, 0.16f);
        bright = std::min(bright, 0.05f);
    }
    else if (has(Technique::palmMute))
    {
        sustain = std::min(sustain, 0.55f);
        bright = std::min(bright, 0.07f);
    }

    const auto lossPerPeriod = [this](float t60) { return std::pow(10.0f, -3.0f / (frequency_ * t60)); };
    const auto low = lossPerPeriod(sustain);
    const auto brightW = std::max(2.0f * kPi * kBrightHz / rate, w * 2.0f);
    const auto ratio = std::min(0.99999f, lossPerPeriod(std::min(bright, sustain)) / low);
    const auto r2 = ratio * ratio;
    const auto q = (1.0f - r2 * std::cos(brightW)) / (1.0f - r2);
    loopPole_ = std::clamp(q - std::sqrt(std::max(0.0f, q * q - 1.0f)), 0.0f, 0.95f);

    const auto c = std::cos(w);
    const auto filterGain = (1.0f - loopPole_) / std::sqrt(1.0f - 2.0f * loopPole_ * c + loopPole_ * loopPole_);
    loopGain_ = std::min(0.99995f, low / filterGain);

    targetDelay_ = std::max(3.0f, period_ - onePolePhaseDelay(loopPole_, w)
                                      - static_cast<float>(kDispersionStages) * allpassPhaseDelay(dispersion_, w));
}

void StringVoice::setPitch(float pitch)
{
    const auto rate = static_cast<float>(sampleRate_);
    const auto w = 2.0f * kPi * std::clamp(midiToHz(pitch), kLowestHz, rate / 10.0f) / rate;
    const auto drop = patch_.stiffness * 49.5f * (2.0f * kPi / w) / static_cast<float>(kDispersionStages);
    dispersion_ = solveDispersion(drop, w, std::min(10.0f * w, 2.8f));
    updateLoop(pitch);
    delay_ = targetDelay_;
}

void StringVoice::start(const NoteEvent& note, const PitchPoint* curve, const StringPatch& patch)
{
    const auto ringing = active_ && !released_ && peak_ > 1.0e-3f;
    patch_ = patch;
    techniques_ = note.techniques;
    harmonic_ = std::max(1, note.harmonic);
    velocity_ = note.velocity;
    lengthSec_ = note.lengthSec;
    repickSec_ = nextRepickSec_ = note.repickSec;
    released_ = false;
    active_ = true;
    upstroke_ = false;
    level_ = levelTarget_ = hasTechnique(techniques_, Technique::fadeIn) ? 0.0f : 1.0f;
    pitch_.start(note, curve, 0.0f);

    if (ringing && note.attack != Attack::pick)
    {
        updateLoop(pitch_.pitch());
        if (note.attack == Attack::hammer)
            pluck(velocity_ * 0.3f, false);
        return;
    }
    setPitch(pitch_.pitch());
    damping_ = 1.0f;
    dampingStep_ = -0.85f / std::min(period_, 0.002f * static_cast<float>(sampleRate_));
    pluck(note.attack == Attack::hammer ? velocity_ * 0.6f : velocity_, false);
}

// Leaves one period of the wave a plucked string carries: a rectangle as wide as the
// distance to the bridge, its corners rounded by the plectrum. Repeating it h times per
// period leaves only every h-th partial, which is what touching a node does.
void StringVoice::pluck(float velocity, bool upstroke)
{
    const auto has = [this](Technique technique) { return hasTechnique(techniques_, technique); };
    // Thin, high strings leave the pick with a sharper corner.
    auto softness = patch_.pluckSoftnessMs * (1.7f - 0.8f * velocity) * std::pow(110.0f / frequency_, 0.35f);
    auto position = patch_.pluckPosition * (0.94f + 0.12f * random());
    auto scrape = patch_.scrape;
    if (has(Technique::palmMute))
        softness *= 1.6f;
    if (has(Technique::mute))
        scrape += 0.25f;
    if (has(Technique::slap) || has(Technique::pop))
    {
        softness *= 0.35f;
        position *= 0.5f;
        scrape += 0.3f;
    }
    if (upstroke)
    {
        softness *= 0.8f;
        position *= 0.85f;
    }

    const auto length = std::min(static_cast<int>(period_), static_cast<int>(excitation_.size()));
    const auto edge = std::max(2.0f, softness * 0.001f * static_cast<float>(sampleRate_));
    const auto shape = [&](float x, float period)
    {
        const auto width = std::max(position * period, 1.0f);
        const auto e = std::min(edge, period * 0.45f);
        return smoothStep(x / e) - smoothStep((x - width) / e) - position;
    };

    const auto pure = has(Technique::pinchHarmonic) ? 0.75f : 1.0f;
    const auto nodePeriod = period_ / static_cast<float>(harmonic_);
    const auto noiseDecay = std::exp(-1.0f / (0.003f * static_cast<float>(sampleRate_)));
    auto noise = velocity * scrape;
    auto previousNoise = 0.0f;
    for (int i = 0; i < length; ++i)
    {
        const auto x = static_cast<float>(i);
        auto value = shape(x, period_);
        if (harmonic_ > 1)
            value = pure * shape(std::fmod(x, nodePeriod), nodePeriod) + (1.0f - pure) * value;
        const auto white = random() - 0.5f;
        excitation_[static_cast<std::size_t>(i)] = velocity * value + noise * (white - previousNoise);
        previousNoise = white;
        noise *= noiseDecay;
    }
    excitationLength_ = length;
    excitationIndex_ = 0;
    peak_ = std::max(peak_, velocity);
}

void StringVoice::release()
{
    released_ = true;
}

void StringVoice::updateControls()
{
    const auto age = static_cast<float>(pitch_.songAge());
    if (age >= lengthSec_)
        released_ = true;

    if (repickSec_ > 0.0f && !released_ && age >= nextRepickSec_)
    {
        nextRepickSec_ += repickSec_;
        upstroke_ = !upstroke_;
        damping_ = 1.0f;
        dampingStep_ = -0.7f / std::min(period_, 0.002f * static_cast<float>(sampleRate_));
        pluck(velocity_ * (upstroke_ ? 0.85f : 0.95f), upstroke_);
    }

    updateLoop(pitch_.pitch());

    const auto progress = std::clamp(age / std::max(lengthSec_, 0.01f), 0.0f, 1.0f);
    levelTarget_ = 1.0f;
    if (hasTechnique(techniques_, Technique::fadeIn))
        levelTarget_ = progress;
    if (hasTechnique(techniques_, Technique::fadeOut))
        levelTarget_ = 1.0f - progress;
    if (hasTechnique(techniques_, Technique::unpitchedSlide))
        levelTarget_ *= std::clamp((1.0f - progress) * 3.0f, 0.0f, 1.0f);
}

void StringVoice::render(float* output, int numSamples, double songSecPerSample)
{
    while (active_ && numSamples > 0)
    {
        const auto count = std::min(numSamples, kControlInterval);
        updateControls();


        const auto delayStep = std::clamp((targetDelay_ - delay_) / static_cast<float>(count), -kMaxDelaySlew, kMaxDelaySlew);
        const auto levelStep = (levelTarget_ - level_) / static_cast<float>(count);
        const auto pickupDelay = patch_.pickupPosition * period_;
        const auto pickupWhole = static_cast<int>(pickupDelay);
        const auto pickupPart = pickupDelay - static_cast<float>(pickupWhole);
        const auto hasPickup = patch_.pickupPosition > 0.0f;
        auto blockPeak = 0.0f;

        for (int i = 0; i < count; ++i)
        {
            loopState_ += (readDelay(delay_) - loopState_) * (1.0f - loopPole_);
            auto y = loopState_ * loopGain_;
            if (dispersion_ < 0.0f)
            {
                for (std::size_t s = 0; s < kDispersionStages; ++s)
                {
                    const auto next = dispersion_ * (y - dispersionOut_[s]) + dispersionIn_[s];
                    dispersionIn_[s] = y;
                    dispersionOut_[s] = next;
                    y = next;
                }
            }
            else
            {
                // Four plain delays stand in for the allpasses so the tuning sum holds.
                for (std::size_t s = 0; s < kDispersionStages; ++s)
                    std::swap(y, dispersionIn_[s]);
            }

            if (dampingStep_ != 0.0f)
            {
                y *= damping_;
                damping_ += dampingStep_;
                if (damping_ < 0.15f)
                    damping_ = 0.15f;
            }
            if (excitationIndex_ < excitationLength_)
            {
                y += excitation_[static_cast<std::size_t>(excitationIndex_++)];
                if (excitationIndex_ == excitationLength_)
                {
                    damping_ = 1.0f;
                    dampingStep_ = 0.0f;
                }
            }

            line_[static_cast<std::size_t>(writeIndex_)] = y;
            auto sound = y;
            if (hasPickup)
            {
                const auto near = line_[static_cast<std::size_t>((writeIndex_ - pickupWhole) & mask_)];
                const auto far = line_[static_cast<std::size_t>((writeIndex_ - pickupWhole - 1) & mask_)];
                sound -= near + pickupPart * (far - near);
            }
            writeIndex_ = (writeIndex_ + 1) & mask_;
            level_ += levelStep;
            delay_ += delayStep;
            output[i] += sound * level_;
            blockPeak = std::max(blockPeak, std::abs(y));
        }

        peak_ = std::max(blockPeak, peak_ * 0.98f);
        if (peak_ < kSilence && excitationIndex_ >= excitationLength_)
            silence();

        pitch_.advance(songSecPerSample * count, count / sampleRate_);
        output += count;
        numSamples -= count;
    }
}

} // namespace toanjam
