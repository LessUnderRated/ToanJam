#include "tools/PitchDetector.h"

#include <cmath>

namespace toanjam
{

namespace
{
constexpr double kWindowSec = 0.13; // four periods of a five-string bass's low B
// High partials make the peaks needle thin; rounding them off keeps the interpolation exact.
constexpr double kSmoothingHz = 1800.0;
constexpr float kSilence = 0.0006f; // about -64 dB
constexpr float kMinClarity = 0.75f;
// The first peak within this share of the highest is the period; later ones repeat it.
constexpr float kPeakShare = 0.9f;

int fftOrder(int size)
{
    auto order = 1;
    while ((1 << order) < size)
        ++order;
    return order;
}
} // namespace

PitchDetector::PitchDetector(double sampleRate)
    : sampleRate_(sampleRate),
      windowSize_(juce::roundToInt(sampleRate * kWindowSec)),
      fft_(fftOrder(windowSize_ * 2)),
      lowPass_(juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, kSmoothingHz)),
      filtered_(static_cast<std::size_t>(windowSize_)),
      spectrum_(static_cast<std::size_t>(fft_.getSize()) * 2),
      correlation_(static_cast<std::size_t>(windowSize_ / 2 + 2))
{
}

void PitchDetector::computeCorrelation(const float* samples)
{
    auto mean = 0.0f;
    for (int i = 0; i < windowSize_; ++i)
        mean += samples[i];
    mean /= static_cast<float>(windowSize_);
    lowPass_.reset();
    for (std::size_t i = 0; i < filtered_.size(); ++i)
        filtered_[i] = lowPass_.processSample(samples[i] - mean);

    std::fill(spectrum_.begin(), spectrum_.end(), 0.0f);
    std::copy(filtered_.begin(), filtered_.end(), spectrum_.begin());
    fft_.performRealOnlyForwardTransform(spectrum_.data());
    for (std::size_t bin = 0; bin < spectrum_.size() / 2; ++bin)
    {
        const auto re = spectrum_[bin * 2];
        const auto im = spectrum_[bin * 2 + 1];
        spectrum_[bin * 2] = re * re + im * im;
        spectrum_[bin * 2 + 1] = 0.0f;
    }
    fft_.performRealOnlyInverseTransform(spectrum_.data());

    // Divide by the energy of the samples that overlap at each lag, so a steady tone
    // scores 1 at every multiple of its period.
    auto energy = 0.0;
    for (const auto sample : filtered_)
        energy += 2.0 * sample * sample;
    for (std::size_t lag = 0; lag < correlation_.size(); ++lag)
    {
        correlation_[lag] = energy > 1.0e-12 ? static_cast<float>(2.0 * spectrum_[lag] / energy) : 0.0f;
        const auto first = filtered_[lag];
        const auto last = filtered_[filtered_.size() - 1 - lag];
        energy -= first * first + last * last;
    }
}

double PitchDetector::peakNear(int lag, int reach) const
{
    const auto from = juce::jmax(1, lag - reach);
    const auto to = juce::jmin(static_cast<int>(correlation_.size()) - 2, lag + reach);
    auto best = 0;
    for (int i = from; i <= to; ++i)
        if (correlation_[static_cast<std::size_t>(i)] > correlation_[static_cast<std::size_t>(i - 1)]
            && correlation_[static_cast<std::size_t>(i)] >= correlation_[static_cast<std::size_t>(i + 1)]
            && (best == 0 || correlation_[static_cast<std::size_t>(i)] > correlation_[static_cast<std::size_t>(best)]))
            best = i;
    if (best == 0)
        return 0.0;

    const auto left = correlation_[static_cast<std::size_t>(best - 1)];
    const auto centre = correlation_[static_cast<std::size_t>(best)];
    const auto right = correlation_[static_cast<std::size_t>(best + 1)];
    const auto curve = left - 2.0f * centre + right;
    return best + (curve < 0.0f ? 0.5 * (left - right) / curve : 0.0);
}

PitchEstimate PitchDetector::detect(const float* samples)
{
    PitchEstimate estimate;
    auto sum = 0.0;
    for (int i = 0; i < windowSize_; ++i)
        sum += samples[i] * samples[i];
    estimate.level = static_cast<float>(std::sqrt(sum / windowSize_));
    if (estimate.level < kSilence)
        return estimate;

    computeCorrelation(samples);

    // The highest point of each positive stretch after the first zero crossing is a candidate.
    const auto maxLag = juce::jmin(static_cast<int>(sampleRate_ / kMinHz), static_cast<int>(correlation_.size()) - 2);
    const auto minLag = static_cast<int>(sampleRate_ / kMaxHz);
    std::vector<int> peaks;
    auto positive = false;
    auto seenNegative = false;
    auto highest = 0.0f;
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        const auto value = correlation_[static_cast<std::size_t>(lag)];
        seenNegative = seenNegative || value <= 0.0f;
        if (value <= 0.0f || !seenNegative)
        {
            positive = false;
            continue;
        }
        if (!positive)
            peaks.push_back(lag);
        else if (value > correlation_[static_cast<std::size_t>(peaks.back())])
            peaks.back() = lag;
        positive = true;
        highest = juce::jmax(highest, value);
    }

    auto chosen = 0;
    for (const auto peak : peaks)
        if (peak >= minLag && correlation_[static_cast<std::size_t>(peak)] >= highest * kPeakShare)
        {
            chosen = peak;
            break;
        }
    if (chosen == 0 || highest < kMinClarity)
        return estimate;

    // Peaks also stand at every multiple of the period. Measuring a distant one divides the
    // error; doubling the distance each time keeps the guess well inside its own period.
    auto period = peakNear(chosen, 1);
    if (period <= 0.0)
        return estimate;
    const auto floor = correlation_[static_cast<std::size_t>(chosen)] * 0.9f;
    for (int multiple = 2; period * (multiple + 0.5) < static_cast<double>(correlation_.size()); multiple *= 2)
    {
        const auto guess = juce::roundToInt(period * multiple);
        const auto position = peakNear(guess, juce::jmax(2, juce::roundToInt(period * 0.15)));
        if (position <= 0.0 || correlation_[static_cast<std::size_t>(juce::roundToInt(position))] < floor)
            break;
        period = position / multiple;
    }

    estimate.frequencyHz = sampleRate_ / period;
    estimate.clarity = juce::jlimit(0.0, 1.0, static_cast<double>(correlation_[static_cast<std::size_t>(chosen)]));
    return estimate;
}

} // namespace toanjam
