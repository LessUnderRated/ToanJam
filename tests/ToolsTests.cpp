#include <JuceHeader.h>

#include <cmath>

#include "tools/PitchDetector.h"

namespace toanjam
{

namespace
{
double centsBetween(double a, double b)
{
    return 1200.0 * std::log2(a / b);
}

double midiToHz(double midi)
{
    return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0);
}

struct Tone
{
    std::vector<double> partials { 1.0 };
    double inharmonicity = 0.0; // stiffness of a string: partial n sits at n f sqrt(1 + B n^2)
    double noise = 0.0;         // RMS relative to the tone
    double decayPerSec = 0.0;
    double sampleRate = 48000.0;
    double startPhase = 0.3;
};

std::vector<float> makeTone(double frequency, const Tone& tone, int length, juce::Random& random)
{
    std::vector<double> samples(static_cast<std::size_t>(length));
    auto power = 0.0;
    for (std::size_t n = 1; n <= tone.partials.size(); ++n)
    {
        const auto order = static_cast<double>(n);
        const auto partial = order * frequency * std::sqrt(1.0 + tone.inharmonicity * order * order);
        if (partial > tone.sampleRate * 0.45)
            break;
        const auto amplitude = tone.partials[n - 1];
        power += amplitude * amplitude * 0.5;
        for (std::size_t i = 0; i < samples.size(); ++i)
        {
            const auto t = static_cast<double>(i) / tone.sampleRate;
            samples[i] += amplitude * std::exp(-tone.decayPerSec * order * t)
                          * std::sin(2.0 * juce::MathConstants<double>::pi * partial * t + tone.startPhase * order * order);
        }
    }

    const auto scale = 0.1 / std::sqrt(power);
    std::vector<float> result;
    for (const auto sample : samples)
    {
        // Twelve uniform values make a good enough Gaussian.
        auto gaussian = -6.0;
        for (int i = 0; i < 12; ++i)
            gaussian += random.nextDouble();
        result.push_back(static_cast<float>(sample * scale + gaussian * tone.noise * 0.1));
    }
    return result;
}
} // namespace

class ToolsTests final : public juce::UnitTest
{
public:
    ToolsTests() : juce::UnitTest("Practice tools", "modules") {}

    void runTest() override
    {
        testPitchDetector();
    }

private:
    // Detects every semitone from B0 to E6, a few cents off pitch, and returns the worst error.
    double worstError(const Tone& tone, int lowest = 23, int highest = 88)
    {
        PitchDetector detector(tone.sampleRate);
        auto random = getRandom();
        auto worst = 0.0;
        for (int midi = lowest; midi <= highest; ++midi)
        {
            const auto frequency = midiToHz(midi + random.nextDouble() * 0.9 - 0.45);
            const auto samples = makeTone(frequency, tone, detector.windowSize(), random);
            const auto estimate = detector.detect(samples.data());
            expect(estimate.isPitched(), "nothing found at MIDI " + juce::String(midi));
            if (!estimate.isPitched())
                continue;
            const auto error = std::abs(centsBetween(estimate.frequencyHz, frequency));
            if (error > 20.0)
                logMessage("MIDI " + juce::String(midi) + " off by " + juce::String(error, 1) + " cents");
            worst = juce::jmax(worst, error);
        }
        logMessage("worst error " + juce::String(worst, 3) + " cents");
        return worst;
    }

    void testPitchDetector()
    {
        const std::vector<double> saw { 1.0, 0.5, 0.33, 0.25, 0.2, 0.17, 0.14, 0.12, 0.11, 0.1, 0.09, 0.08 };
        // A wound low string near the bridge pickup: the fundamental is the weakest part.
        const std::vector<double> lowString { 0.12, 1.0, 0.7, 0.45, 0.5, 0.3, 0.2, 0.15, 0.1 };

        beginTest("pitch detector: pure tones, 48 and 44.1 and 96 kHz");
        for (const auto rate : { 48000.0, 44100.0, 96000.0 })
            expectLessThan(worstError({ { 1.0 }, 0.0, 0.0, 0.0, rate }), 0.5);

        beginTest("pitch detector: rich tones");
        expectLessThan(worstError({ saw }), 0.5);
        expectLessThan(worstError({ lowString }), 0.5);

        beginTest("pitch detector: noise 20 dB below a decaying tone");
        expectLessThan(worstError({ saw, 0.0, 0.1, 1.5 }), 3.0);
        expectLessThan(worstError({ lowString, 0.0, 0.1, 1.5 }, 23, 64), 3.0);

        beginTest("pitch detector: stiff strings");
        expectLessThan(worstError({ lowString, 0.00006, 0.02, 1.0 }, 23, 64), 4.0);

        beginTest("pitch detector: silence and noise have no pitch");
        PitchDetector detector(48000.0);
        std::vector<float> samples(static_cast<std::size_t>(detector.windowSize()));
        expect(!detector.detect(samples.data()).isPitched());
        auto random = getRandom();
        auto falsePitches = 0;
        for (int run = 0; run < 50; ++run)
        {
            for (auto& sample : samples)
                sample = random.nextFloat() * 0.2f - 0.1f;
            falsePitches += detector.detect(samples.data()).isPitched() ? 1 : 0;
        }
        expectEquals(falsePitches, 0);

        beginTest("pitch detector: fast enough for a meter");
        const auto tone = makeTone(82.4, { saw }, detector.windowSize(), random);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        for (int run = 0; run < 100; ++run)
            detector.detect(tone.data());
        const auto each = (juce::Time::getMillisecondCounterHiRes() - start) / 100.0;
        logMessage("one detection takes " + juce::String(each, 3) + " ms");
        expectLessThan(each, 5.0);
    }
};

static ToolsTests toolsTests;

} // namespace toanjam
