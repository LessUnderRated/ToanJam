#include "fx/dsp/CabinetImpulse.h"

#include <cmath>
#include <numbers>

#include "fx/dsp/Filters.h"

namespace toanjam::fx
{

namespace
{
constexpr double kModelledSec = 0.045;

struct Bump
{
    double hz, q, db;
};

struct Box
{
    double resonanceHz, resonanceQ;  // where the bottom end stops, and how hard it rings there
    double edgeHz;                   // where the cone gives up
    std::vector<Bump> cone;          // the peaks and dips of its break-up
    double boxMs, boxLevel;          // sound coming back from inside and around the box
    double spreadMs, spreadLevel;    // the other speakers, a little further from the microphone
};

Box describe(CabModel model)
{
    switch (model)
    {
        case CabModel::open12:
            return { 92.0, 0.9, 5200.0,
                     { { 210.0, 0.9, 1.5 }, { 520.0, 0.9, -3.0 }, { 1500.0, 1.2, 2.0 },
                       { 2700.0, 1.6, 5.5 }, { 3500.0, 4.0, -4.0 }, { 4400.0, 3.0, 4.0 } },
                     1.9, -0.16, 0.0, 0.0 };
        case CabModel::twin12:
            return { 84.0, 0.95, 5900.0,
                     { { 180.0, 0.9, 1.0 }, { 450.0, 0.8, -4.0 }, { 1900.0, 1.4, 2.0 },
                       { 3100.0, 1.7, 5.0 }, { 4000.0, 5.0, -4.5 }, { 5200.0, 3.0, 4.5 } },
                     2.4, -0.14, 0.42, 0.22 };
        case CabModel::vintage412:
            return { 104.0, 1.25, 4700.0,
                     { { 140.0, 1.0, 1.5 }, { 420.0, 0.8, -3.5 }, { 1250.0, 1.3, 1.5 },
                       { 2300.0, 1.5, 5.0 }, { 3000.0, 4.0, -3.0 }, { 3900.0, 3.2, 4.0 } },
                     1.35, 0.13, 0.31, 0.26 };
        case CabModel::modern412:
            return { 82.0, 1.35, 4700.0,
                     { { 120.0, 1.0, 2.5 }, { 380.0, 0.7, -5.0 }, { 900.0, 1.5, -1.0 },
                       { 2100.0, 1.8, 3.5 }, { 2800.0, 4.5, -3.5 }, { 3600.0, 2.4, 4.5 } },
                     1.15, 0.15, 0.27, 0.24 };
        case CabModel::bass410:
            return { 58.0, 1.0, 5200.0,
                     { { 110.0, 0.8, 2.0 }, { 480.0, 0.8, -3.5 }, { 1500.0, 1.3, 2.5 },
                       { 2600.0, 2.0, 3.5 }, { 3300.0, 4.0, -4.0 }, { 4600.0, 2.5, 4.0 } },
                     1.6, 0.12, 0.35, 0.22 };
        case CabModel::bass115:
        case CabModel::ownFile:
            break;
    }
    return { 44.0, 1.05, 2500.0,
             { { 85.0, 0.8, 2.5 }, { 350.0, 0.8, -2.5 }, { 950.0, 1.2, 3.0 },
               { 1900.0, 2.0, 2.0 } },
             2.1, 0.14, 0.0, 0.0 };
}

// Average gain over the range where a guitar has its energy, every octave counting the same.
double averageGain(const std::vector<float>& taps, double sampleRate)
{
    constexpr int bands = 30;
    auto power = 0.0;
    for (int band = 0; band < bands; ++band)
    {
        const auto hz = 80.0 * std::pow(5000.0 / 80.0, band / (bands - 1.0));
        const auto turn = std::polar(1.0, -2.0 * std::numbers::pi * hz / sampleRate);
        std::complex<double> phase = 1.0, sum = 0.0;
        for (const auto tap : taps)
        {
            sum += phase * static_cast<double>(tap);
            phase *= turn;
        }
        power += std::norm(sum);
    }
    return std::sqrt(power / bands);
}

void fadeEnd(std::vector<float>& taps)
{
    const auto length = taps.size() / 4;
    for (std::size_t i = 0; i < length; ++i)
        taps[taps.size() - 1 - i] *= 0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * (static_cast<float>(i) + 0.5f) / static_cast<float>(length));
}

std::vector<float> resample(const std::vector<float>& source, double step)
{
    constexpr auto pi = std::numbers::pi;
    constexpr double lobes = 24.0;
    const auto cutoff = std::min(1.0, 1.0 / step);
    const auto reach = lobes / cutoff;
    std::vector<float> result(static_cast<std::size_t>(static_cast<double>(source.size()) / step));
    for (std::size_t n = 0; n < result.size(); ++n)
    {
        const auto at = static_cast<double>(n) * step;
        const auto first = std::max(0, static_cast<int>(std::ceil(at - reach)));
        const auto last = std::min(static_cast<int>(source.size()) - 1, static_cast<int>(at + reach));
        auto sum = 0.0;
        for (int k = first; k <= last; ++k)
        {
            const auto x = (at - k) * cutoff;
            const auto sinc = std::abs(x) < 1.0e-9 ? 1.0 : std::sin(pi * x) / (pi * x);
            const auto window = std::cos(pi * 0.5 * x / lobes);
            sum += source[static_cast<std::size_t>(k)] * sinc * window * window;
        }
        result[n] = static_cast<float>(sum * cutoff);
    }
    return result;
}
} // namespace

ImpulseSamples makeCabinetImpulse(CabModel model, double sampleRate)
{
    const auto box = describe(model);
    std::vector<Pair> sound(static_cast<std::size_t>(kModelledSec * sampleRate));

    // The direct sound, then the box and the neighbouring speakers, duller and later.
    const auto place = [&](double ms, double level)
    {
        if (level == 0.0)
            return;
        std::vector<Pair> late(sound.size());
        late[static_cast<std::size_t>(ms * 0.001 * sampleRate)] = level;
        OnePole dull;
        dull.set(sampleRate, 2200.0);
        for (std::size_t i = 0; i < sound.size(); ++i)
            sound[i] += dull.lowPass(late[i]);
    };
    sound[0] = 1.0;
    place(box.boxMs, box.boxLevel);
    place(box.boxMs * 2.7, -0.6 * box.boxLevel);
    place(box.spreadMs, box.spreadLevel);
    place(box.spreadMs * 1.8, 0.7 * box.spreadLevel);

    const auto count = static_cast<int>(sound.size());
    Svf filter;
    const auto apply = [&]
    {
        filter.reset();
        filter.process(sound.data(), count);
    };
    filter.highPass(sampleRate, box.resonanceHz, 0, box.resonanceQ);
    apply();
    for (const auto& bump : box.cone)
    {
        filter.bell(sampleRate, bump.hz, bump.q, bump.db);
        apply();
    }
    for (const auto q : { 0.54, 1.31 }) // together a fourth order Butterworth low pass
    {
        filter.lowPass(sampleRate, box.edgeHz, 0, q);
        apply();
    }
    filter.lowPass(sampleRate, box.edgeHz * 1.9);
    apply();

    ImpulseSamples result;
    result.sampleRate = sampleRate;
    result.taps.reserve(sound.size());
    for (const auto sample : sound)
        result.taps.push_back(static_cast<float>(sample.left()));
    fadeEnd(result.taps);
    return result;
}

std::optional<ImpulseSamples> readImpulse(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels < 1)
        return std::nullopt;

    // Room for the silence in front as well as the part that is kept.
    const auto length = static_cast<int>(juce::jmin(reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate)));
    juce::AudioBuffer<float> buffer(1, juce::jmax(1, length));
    buffer.clear();
    reader->read(&buffer, 0, length, 0, true, false);

    const auto* samples = buffer.getReadPointer(0);
    const auto peak = buffer.getMagnitude(0, buffer.getNumSamples());
    if (!std::isfinite(peak) || peak < 1.0e-6f)
        return std::nullopt;
    int start = 0;
    while (std::abs(samples[start]) < peak * 0.01f)
        ++start;
    const auto end = juce::jmin(length, start + static_cast<int>(kLongestImpulseSec * reader->sampleRate));

    ImpulseSamples result { { samples + start, samples + end }, reader->sampleRate };
    if (end < length)
        fadeEnd(result.taps);
    return result;
}

std::vector<float> fitImpulse(const ImpulseSamples& impulse, double sampleRate)
{
    auto taps = impulse.sampleRate == sampleRate ? impulse.taps : resample(impulse.taps, impulse.sampleRate / sampleRate);
    if (const auto gain = averageGain(taps, sampleRate); gain > 0.0)
        for (auto& tap : taps)
            tap = static_cast<float>(tap / gain);
    return taps;
}

} // namespace toanjam::fx
