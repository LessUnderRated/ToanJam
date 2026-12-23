#pragma once

#include <JuceHeader.h>

#include <cmath>
#include <functional>
#include <vector>

// Test guitars and measuring instruments for the effects tests.
namespace toanjam::fxtest
{

using Signal = std::vector<float>;

inline double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

inline Signal sine(double hz, double seconds, double rate, double level)
{
    Signal result(static_cast<std::size_t>(seconds * rate));
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = static_cast<float>(level * std::sin(juce::MathConstants<double>::twoPi * hz * static_cast<double>(i) / rate));
    return result;
}

// Karplus-Strong string picked at an eighth of its length. The pickup hears its velocity, which
// starts out as a pulse wave, and rounds off the top.
inline void addPluck(Signal& signal, double startSec, double hz, double lengthSec, double level, double rate)
{
    const auto period = rate / hz - 0.5;
    const auto size = static_cast<std::size_t>(period);
    const auto part = static_cast<float>(period - static_cast<double>(size));
    const auto count = size + 2;
    Signal loop(count);
    const auto rounding = static_cast<float>(1.0 - std::exp(-juce::MathConstants<double>::twoPi * 3800.0 / rate));
    auto once = 0.0f, twice = 0.0f, peak = 1.0e-9f;
    for (std::size_t i = 0; i < 3 * count; ++i)
    {
        once += rounding * ((i % count < count / 8 ? 0.875f : -0.125f) - once);
        twice += rounding * (once - twice);
        loop[i % count] = twice;
        peak = std::max(peak, std::abs(twice));
    }

    const auto loss = static_cast<float>(std::pow(0.001, 1.0 / (hz * 4.5))); // 4.5 s to -60 dB
    const auto start = static_cast<std::size_t>(startSec * rate);
    const auto length = static_cast<std::size_t>(lengthSec * rate);
    std::size_t at = 0;
    for (std::size_t i = 0; i < length && start + i < signal.size(); ++i)
    {
        if (i >= size)
        {
            const auto past = [&](std::size_t ago) { return loop[(at + 2 * count - ago) % count]; };
            const auto a = past(size), b = past(size + 1), c = i > size + 1 ? past(size + 2 - count) : b;
            loop[at] = loss * 0.5f * (a + part * (b - a) + b + part * (c - b));
        }
        const auto attack = std::min(1.0f, static_cast<float>(i) / static_cast<float>(0.001 * rate));
        const auto release = std::min(1.0f, static_cast<float>(length - i) / static_cast<float>(0.01 * rate));
        signal[start + i] += static_cast<float>(level) * loop[at] / peak * attack * release;
        at = (at + 1) % count;
    }
}

inline double noteHz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

// Eight seconds of chords, muted eighths and a line high up, peaking around -9 dBFS.
inline Signal guitarPhrase(double rate)
{
    Signal signal(static_cast<std::size_t>(8.0 * rate));
    const auto strum = [&](double at, std::initializer_list<int> notes, double length, double level)
    {
        for (const auto note : notes)
            addPluck(signal, at += 0.008, noteHz(note), length, level, rate);
    };
    strum(0.0, { 40, 47, 52, 56, 59, 64 }, 1.0, 0.11);
    strum(1.0, { 45, 52, 57, 61, 64 }, 1.0, 0.11);
    strum(2.0, { 40, 47, 52 }, 0.9, 0.16);
    strum(3.0, { 43, 50, 55 }, 0.9, 0.16);
    for (int i = 0; i < 8; ++i)
        strum(4.0 + 0.125 * i, { 40, 47 }, 0.09, 0.2);
    const std::vector<int> line { 64, 67, 69, 71, 74, 76, 79, 81, 83, 81, 79, 76, 74, 76, 71, 76 };
    for (std::size_t i = 0; i < line.size(); ++i)
        addPluck(signal, 5.0 + 0.1875 * static_cast<double>(i), noteHz(line[i]), 0.22, 0.25, rate);
    return signal;
}

inline Signal bassPhrase(double rate)
{
    Signal signal(static_cast<std::size_t>(8.0 * rate));
    const std::vector<int> line { 28, 28, 40, 28, 33, 33, 45, 35, 31, 31, 43, 38, 36, 35, 33, 30, 28, 40, 28, 23, 28, 31, 33, 35, 38, 40, 43, 45, 47, 45, 43, 40 };
    for (std::size_t i = 0; i < line.size(); ++i)
        addPluck(signal, 0.25 * static_cast<double>(i), noteHz(line[i]), 0.24, 0.35, rate);
    return signal;
}

inline double rms(const Signal& signal, std::size_t from = 0, std::size_t to = ~std::size_t { 0 })
{
    to = std::min(to, signal.size());
    auto sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += static_cast<double>(signal[i]) * signal[i];
    return to > from ? std::sqrt(sum / static_cast<double>(to - from)) : 0.0;
}

inline double peak(const Signal& signal)
{
    auto result = 0.0f;
    for (const auto sample : signal)
        result = std::max(result, std::abs(sample));
    return result;
}

// Loudness after ITU-R BS.1770: K-weighting, 400 ms blocks and both gates.
inline double loudness(const Signal& left, const Signal& right, double rate)
{
    const auto weigh = [rate](const Signal& source)
    {
        auto shelf = juce::dsp::IIR::Coefficients<double>::makeHighShelf(rate, 1500.0, 0.7071, juce::Decibels::decibelsToGain(4.0));
        auto cut = juce::dsp::IIR::Coefficients<double>::makeHighPass(rate, 38.0, 0.5);
        juce::dsp::IIR::Filter<double> first(shelf), second(cut);
        std::vector<double> result;
        for (const auto sample : source)
            result.push_back(second.processSample(first.processSample(sample)));
        return result;
    };
    const auto a = weigh(left), b = weigh(right);
    const auto size = static_cast<std::size_t>(0.4 * rate);
    std::vector<double> blocks;
    for (std::size_t start = 0; start + size <= a.size(); start += size / 4)
    {
        auto sum = 0.0;
        for (std::size_t i = start; i < start + size; ++i)
            sum += a[i] * a[i] + b[i] * b[i];
        blocks.push_back(sum / static_cast<double>(size));
    }
    const auto gated = [&](double threshold)
    {
        auto sum = 0.0;
        auto count = 0;
        for (const auto block : blocks)
            if (block > threshold)
            {
                sum += block;
                ++count;
            }
        return count > 0 ? sum / count : 1.0e-12;
    };
    const auto lufs = [](double power) { return -0.691 + 10.0 * std::log10(power); };
    const auto absolute = std::pow(10.0, (-70.0 + 0.691) / 10.0);
    return lufs(gated(std::max(absolute, gated(absolute) * 0.1)));
}

// Magnitudes of a windowed spectrum; a full scale sine reads 1.
class Spectrum
{
public:
    Spectrum(const Signal& signal, double rate, int order = 15, std::size_t from = ~std::size_t { 0 })
        : size_(1 << order), rate_(rate)
    {
        const auto length = static_cast<std::size_t>(size_);
        const auto start = std::min(from, signal.size() - length); // the end, unless told otherwise
        std::vector<float> data(length * 2);
        std::copy_n(signal.begin() + static_cast<std::ptrdiff_t>(start), length, data.begin());
        juce::dsp::WindowingFunction<float> window(length, juce::dsp::WindowingFunction<float>::blackmanHarris, false);
        window.multiplyWithWindowingTable(data.data(), length);
        juce::dsp::FFT(order).performFrequencyOnlyForwardTransform(data.data(), true);
        bins_.assign(data.begin(), data.begin() + size_ / 2 + 1);
        for (auto& bin : bins_)
            bin *= static_cast<float>(2.0 / (size_ * 0.35875));
    }

    // The level around a frequency, taking in the skirts of the window.
    double at(double hz, int reach = 4) const
    {
        const auto centre = juce::roundToInt(hz / rate_ * size_);
        auto result = 0.0f;
        for (int bin = std::max(0, centre - reach); bin <= std::min(size_ / 2, centre + reach); ++bin)
            result = std::max(result, bins_[static_cast<std::size_t>(bin)]);
        return result;
    }

    // The loudest thing in a range that is no overtone of the note.
    double loudestStranger(double fundamental, double fromHz, double toHz) const
    {
        auto result = 0.0f;
        for (auto bin = static_cast<int>(fromHz / rate_ * size_); bin <= static_cast<int>(toHz / rate_ * size_); ++bin)
        {
            const auto hz = bin * rate_ / size_;
            const auto distance = std::abs(hz - fundamental * std::round(hz / fundamental));
            if (distance > 8.0 * rate_ / size_)
                result = std::max(result, bins_[static_cast<std::size_t>(bin)]);
        }
        return result;
    }

    double binHz() const { return rate_ / size_; }

private:
    int size_;
    double rate_;
    std::vector<float> bins_;
};

} // namespace toanjam::fxtest
