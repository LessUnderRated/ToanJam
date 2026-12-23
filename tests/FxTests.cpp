#include <JuceHeader.h>

#include "FxHeapWatch.h"
#include "FxSignals.h"
#include "audio/TransportEngine.h"
#include "fx/FxChain.h"
#include "fx/FxPreset.h"
#include "fx/dsp/Drive.h"

namespace toanjam
{

namespace
{
using namespace fxtest;

struct StereoSignal
{
    Signal left, right;
};

// Runs a signal through the chain in blocks of a given size, or of random sizes up to it.
StereoSignal play(FxChain& chain, const Signal& left, const Signal& right, int block = 256, juce::Random* random = nullptr)
{
    StereoSignal result { left, right };
    juce::MidiBuffer midi;
    for (std::size_t at = 0; at < left.size();)
    {
        const auto wanted = random != nullptr ? 1 + random->nextInt(block) : block;
        const auto count = std::min(left.size() - at, static_cast<std::size_t>(wanted));
        float* channels[] { result.left.data() + at, result.right.data() + at };
        juce::AudioBuffer<float> buffer(channels, 2, static_cast<int>(count));
        chain.processBlock(buffer, midi);
        at += count;
    }
    return result;
}

StereoSignal play(FxChain& chain, const Signal& input, int block = 256) { return play(chain, input, input, block); }

FxSettings onlyOn(std::initializer_list<FxModule> modules, std::initializer_list<std::pair<FxParam, double>> values = {})
{
    FxSettings settings;
    settings.enabled.fill(false);
    for (const auto module : modules)
        settings.setOn(module, true);
    for (const auto& [param, value] : values)
        settings.set(param, static_cast<float>(value));
    return settings;
}

// A fresh chain that already sounds: the start-up fade is over.
std::unique_ptr<FxChain> chainWith(const FxSettings& settings, double rate = 48000.0, int block = 256)
{
    auto chain = std::make_unique<FxChain>();
    chain->setSettings(settings, FxChain::Change::recall);
    chain->prepareToPlay(rate, block);
    play(*chain, Signal(static_cast<std::size_t>(rate * 0.2), 0.0f), block);
    return chain;
}

double gainDbAt(const FxSettings& settings, double hz, double level = 0.01, double rate = 48000.0)
{
    const auto tone = sine(hz, 1.0, rate, level);
    const auto half = tone.size() / 2;
    return toDb(rms(play(*chainWith(settings, rate), tone).left, half) / rms(tone, half));
}

// How much more there is above a frequency than a smooth signal has: clicks reach that high.
double loudestStep(const Signal& signal, double rate, double aboveHz)
{
    auto coefficients = juce::dsp::IIR::Coefficients<double>::makeHighPass(rate, aboveHz, 0.7071);
    juce::dsp::IIR::Filter<double> a(coefficients), b(coefficients), c(coefficients);
    auto result = 0.0;
    for (std::size_t i = 0; i < signal.size(); ++i)
    {
        const auto y = c.processSample(b.processSample(a.processSample(signal[i])));
        if (i > static_cast<std::size_t>(rate * 0.1))
            result = std::max(result, std::abs(y));
    }
    return result;
}

class FxSoundTests final : public juce::UnitTest
{
public:
    FxSoundTests() : juce::UnitTest("Effects sound", "fx") {}

    void runTest() override
    {
        testPlainChain();
        testRates();
        testTone();
        testDrive();
        testDynamics();
        testDelay();
        testReverb();
        testModulation();
        testSwitching();
        testRobustness();
        testAudioThread();
        testInEngine();
    }

private:
    static constexpr double kRate = 48000.0;

    void testPlainChain()
    {
        beginTest("with everything off the guitar comes through untouched");
        juce::Random random(3);
        Signal left(48000), right(48000);
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            left[i] = random.nextFloat() * 1.6f - 0.8f;
            right[i] = random.nextFloat() * 1.6f - 0.8f;
        }
        auto chain = chainWith(onlyOn({}));
        const auto out = play(*chain, left, right, 97);
        auto worst = 0.0f;
        for (std::size_t i = 0; i < left.size(); ++i)
            worst = juce::jmax(worst, std::abs(out.left[i] - left[i]), std::abs(out.right[i] - right[i]));
        expectLessThan(worst, 1.0e-6f);
        expectEquals(chain->getLatencySamples(), 0);

        beginTest("silence in gives silence out");
        for (const auto& preset : factoryFxPresets())
        {
            auto fresh = chainWith(preset.settings);
            expectEquals(peak(play(*fresh, Signal(48000, 0.0f)).left), 0.0, preset.name);
        }

        beginTest("the block size does not change the sound");
        const auto& settings = factoryFxPresets()[5].settings;
        const auto phrase = guitarPhrase(kRate);
        const Signal part(phrase.begin(), phrase.begin() + 96000);
        const auto reference = play(*chainWith(settings), part, 256);
        for (const auto block : { 16, 480, 2048 })
        {
            const auto other = play(*chainWith(settings), part, block);
            auto difference = 0.0f;
            // chainWith() plays the same silence whatever the block, so both start alike.
            for (std::size_t i = 0; i < part.size(); ++i)
                difference = juce::jmax(difference, std::abs(other.left[i] - reference.left[i]), std::abs(other.right[i] - reference.right[i]));
            expectLessThan(difference, 1.0e-5f, "block " + juce::String(block));
        }

        beginTest("reported latency is what the modules add");
        for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            auto amp = chainWith(onlyOn({ FxModule::drive }, { { FxParam::driveAmount, 0 }, { FxParam::driveTone, 10 } }), rate);
            Signal impulse(4096, 0.0f);
            impulse[1000] = 0.01f;
            const auto response = play(*amp, impulse).left;
            const auto loudest = std::max_element(response.begin(), response.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
            const auto found = static_cast<int>(loudest - response.begin()) - 1000;
            expectWithinAbsoluteError(found, amp->getLatencySamples(), 2, juce::String(rate));
            expectLessThan(amp->getLatencySamples() / rate, 0.00012);
        }
    }

    void testRates()
    {
        beginTest("sounds alike at every sample rate");
        const auto& settings = factoryFxPresets()[9].settings;
        std::vector<double> reference;
        for (const auto rate : { 48000.0, 44100.0, 88200.0, 96000.0, 192000.0 })
        {
            const auto phrase = guitarPhrase(rate);
            const auto out = play(*chainWith(settings, rate), phrase);
            std::vector<double> bands;
            for (auto hz = 100.0; hz < 5000.0; hz *= 2.0)
            {
                auto coefficients = juce::dsp::IIR::Coefficients<double>::makeBandPass(rate, hz, 1.4);
                juce::dsp::IIR::Filter<double> filter(coefficients);
                Signal band;
                for (const auto sample : out.left)
                    band.push_back(static_cast<float>(filter.processSample(sample)));
                bands.push_back(toDb(rms(band)));
            }
            if (reference.empty())
                reference = bands;
            for (std::size_t i = 0; i < bands.size(); ++i)
                expectWithinAbsoluteError(bands[i], reference[i], 1.0, juce::String(rate) + " band " + juce::String(static_cast<int>(i)));
        }
    }

    void testTone()
    {
        beginTest("equaliser bands do what they say");
        const std::vector<std::pair<FxParam, double>> bands { { FxParam::eqLow, 60.0 }, { FxParam::eqLowMid, 250.0 }, { FxParam::eqMid, 750.0 },
                                                              { FxParam::eqHighMid, 2200.0 }, { FxParam::eqHigh, 8000.0 } };
        for (const auto& [param, hz] : bands)
            for (const auto db : { -12.0, 12.0 })
            {
                const auto settings = onlyOn({ FxModule::equaliser }, { { param, db } });
                expectWithinAbsoluteError(gainDbAt(settings, hz), db, 1.6, juce::String(hz));
                // The curve on screen is the curve that is heard.
                for (const auto at : { 60.0, 250.0, 1000.0, 5000.0 })
                    expectWithinAbsoluteError(fx::Equaliser::gainDbAt(settings, at), gainDbAt(settings, at), 0.5);
            }

        beginTest("amp tone knobs work around the centre");
        for (const auto voicing : { AmpVoicing::clean, AmpVoicing::crunch, AmpVoicing::highGain, AmpVoicing::bass })
            for (const auto& [param, hz] : { std::pair { FxParam::ampBass, 80.0 }, std::pair { FxParam::ampMid, 600.0 }, std::pair { FxParam::ampTreble, 4000.0 },
                                             std::pair { FxParam::ampPresence, 7000.0 } })
            {
                auto settings = onlyOn({ FxModule::amp }, { { FxParam::ampVoicing, static_cast<int>(voicing) }, { FxParam::ampGain, 0 } });
                settings.set(param, 2.0f);
                const auto low = gainDbAt(settings, hz, 0.0005);
                settings.set(param, 8.0f);
                const auto high = gainDbAt(settings, hz, 0.0005);
                expectGreaterThan(high - low, 7.0, infoFor(param).name);
                expectLessThan(high - low, 17.0, infoFor(param).name);
            }

        beginTest("cabinets take off the top and the bottom");
        for (const auto model : { CabModel::open12, CabModel::twin12, CabModel::vintage412, CabModel::modern412, CabModel::bass410, CabModel::bass115 })
        {
            const auto settings = onlyOn({ FxModule::cabinet }, { { FxParam::cabModel, static_cast<int>(model) }, { FxParam::cabHighCut, 20000 }, { FxParam::cabLowCut, 20 } });
            const auto box = textFor(FxParam::cabModel, static_cast<float>(model));
            const auto body = gainDbAt(settings, 1000.0);
            expectWithinAbsoluteError(body, 0.0, 8.0, box);
            expectLessThan(gainDbAt(settings, 12000.0), body - 20.0, box);
            expectLessThan(gainDbAt(settings, 25.0), body - 4.0, box);
        }
        auto edge = onlyOn({ FxModule::cabinet }, { { FxParam::cabMic, 0 } });
        const auto centre = gainDbAt(edge, 5000.0);
        edge.set(FxParam::cabMic, 100.0f);
        expectGreaterThan(centre - gainDbAt(edge, 5000.0), 8.0);

        beginTest("convolution matches the impulse response tap by tap");
        juce::Random random(9);
        std::vector<float> taps(1000);
        for (auto& tap : taps)
            tap = random.nextFloat() - 0.5f;
        const fx::Impulse impulse(taps);
        fx::Convolver convolver;
        convolver.prepare(40);
        convolver.setImpulse(&impulse);
        convolver.reset();
        std::vector<fx::Pair> signal(3000);
        std::vector<double> left(signal.size()), right(signal.size());
        for (std::size_t i = 0; i < signal.size(); ++i)
            signal[i] = { left[i] = random.nextDouble() - 0.5, right[i] = random.nextDouble() - 0.5 };
        for (std::size_t at = 0; at < signal.size();)
        {
            const auto count = std::min<std::size_t>(signal.size() - at, 1 + static_cast<std::size_t>(random.nextInt(100)));
            convolver.process(signal.data() + at, static_cast<int>(count));
            at += count;
        }
        auto worst = 0.0;
        for (std::size_t i = 0; i < signal.size(); i += 7)
        {
            auto l = 0.0, r = 0.0;
            for (std::size_t tap = 0; tap < taps.size() && tap <= i; ++tap)
            {
                l += taps[tap] * left[i - tap];
                r += taps[tap] * right[i - tap];
            }
            worst = juce::jmax(worst, std::abs(l - signal[i].left()), std::abs(r - signal[i].right()));
        }
        expectLessThan(worst, 1.0e-4);
    }

    void testDrive()
    {
        beginTest("each kind of dirt has its own overtones");
        const auto overtone = [&](const FxSettings& settings, int number, double level)
        {
            const auto out = play(*chainWith(settings), sine(220.0, 1.0, kRate, level));
            const Spectrum spectrum(out.left, kRate);
            return toDb(spectrum.at(220.0 * number) / spectrum.at(220.0));
        };
        const auto drive = [](DriveType type, double amount)
        {
            return onlyOn({ FxModule::drive }, { { FxParam::driveType, static_cast<int>(type) }, { FxParam::driveAmount, amount }, { FxParam::driveTone, 8 } });
        };
        expectLessThan(overtone(drive(DriveType::overdrive, 5), 2, 0.3), -60.0, "overdrive is symmetrical");
        expectGreaterThan(overtone(drive(DriveType::overdrive, 5), 3, 0.3), -35.0);
        expectGreaterThan(overtone(drive(DriveType::distortion, 6), 3, 0.3), -16.0);
        expectGreaterThan(overtone(drive(DriveType::distortion, 6), 2, 0.05), -50.0, "distortion is a little lopsided");
        expectGreaterThan(overtone(drive(DriveType::fuzz, 6), 2, 0.1), -26.0, "fuzz is very lopsided");

        const auto amp = [](AmpVoicing voicing, double gain)
        {
            return onlyOn({ FxModule::amp }, { { FxParam::ampVoicing, static_cast<int>(voicing) }, { FxParam::ampGain, gain } });
        };
        const auto clean = overtone(amp(AmpVoicing::clean, 3), 3, 0.1), crunch = overtone(amp(AmpVoicing::crunch, 5), 3, 0.1);
        const auto high = overtone(amp(AmpVoicing::highGain, 5), 3, 0.1);
        expectLessThan(clean, -35.0);
        expectGreaterThan(crunch, clean + 12.0);
        expectGreaterThan(high, -16.0);
        // Playing harder gets dirtier, which is what makes an amp answer to the hand.
        expectGreaterThan(overtone(amp(AmpVoicing::crunch, 2), 3, 0.4), overtone(amp(AmpVoicing::crunch, 2), 3, 0.04) + 10.0);

        beginTest("high notes do not alias, and nothing leaves DC behind");
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
            for (int kind = 0; kind < 7; ++kind)
                for (const auto hz : { 329.63, 1318.5 }) // up to the 24th fret of the top string
                {
                    const auto settings = kind < 3 ? drive(static_cast<DriveType>(kind), 10) : amp(static_cast<AmpVoicing>(kind - 3), 10);
                    const auto out = play(*chainWith(settings, rate), sine(hz, 1.2, rate, 0.5));
                    const Spectrum spectrum(out.left, rate);
                    const auto what = juce::String(rate) + " kind " + juce::String(kind) + " " + juce::String(hz);
                    expectLessThan(toDb(spectrum.loudestStranger(hz, 30.0, 16000.0) / spectrum.at(hz)), -55.0, what);
                    expectLessThan(toDb(spectrum.at(0.0, 2) / spectrum.at(hz)), -90.0, what);
                }
    }

    void testDynamics()
    {
        beginTest("the gate opens on a note, stays open while it rings and shuts out hum");
        auto settings = onlyOn({ FxModule::input }, { { FxParam::gateThreshold, -50 }, { FxParam::gateRelease, 100 } });
        const auto hum = sine(50.0, 3.0, kRate, juce::Decibels::decibelsToGain(-62.0));
        expectLessThan(toDb(peak(play(*chainWith(settings), hum).left)), -100.0);

        auto string = Signal(static_cast<std::size_t>(3.0 * kRate));
        addPluck(string, 0.5, 82.41, 1.5, 0.3, kRate);
        for (std::size_t i = 0; i < string.size(); ++i)
            string[i] += hum[i];
        const auto gated = play(*chainWith(settings), string).left;
        const auto at = [&](double sec) { return static_cast<std::size_t>(sec * kRate); };
        expectWithinAbsoluteError(toDb(rms(gated, at(0.52), at(1.9)) / rms(string, at(0.52), at(1.9))), 0.0, 0.1, "a ringing note is left alone");
        expectWithinAbsoluteError(toDb(rms(gated, at(0.502), at(0.52)) / rms(string, at(0.502), at(0.52))), 0.0, 0.6, "and so is its attack");
        expectLessThan(toDb(peak(Signal(gated.begin() + static_cast<std::ptrdiff_t>(at(2.4)), gated.end()))), -120.0, "nothing is left after it");

        beginTest("the gate does not chatter around its threshold");
        auto wobbling = sine(110.0, 2.0, kRate, juce::Decibels::decibelsToGain(-50.0));
        for (std::size_t i = 0; i < wobbling.size(); ++i)
            wobbling[i] *= 1.0f + 0.25f * std::sin(static_cast<float>(i) * 0.002f);
        const auto steady = play(*chainWith(settings), wobbling).left;
        expectWithinAbsoluteError(toDb(rms(steady, 48000) / rms(wobbling, 48000)), 0.0, 0.1);

        beginTest("the compressor follows its curve, attack and release");
        const auto compressed = [&](double inDb, double ratio)
        {
            const auto s = onlyOn({ FxModule::compressor }, { { FxParam::compThreshold, -30 }, { FxParam::compRatio, ratio }, { FxParam::compAttack, 5 },
                                                              { FxParam::compRelease, 300 }, { FxParam::compLevel, 0 } });
            const auto out = play(*chainWith(s), sine(1000.0, 1.5, kRate, juce::Decibels::decibelsToGain(inDb)));
            return toDb(peak(Signal(out.left.end() - 9600, out.left.end())));
        };
        expectWithinAbsoluteError(compressed(-45.0, 4.0), -45.0, 0.1);
        expectWithinAbsoluteError(compressed(-10.0, 4.0), -25.0, 0.6);
        expectWithinAbsoluteError(compressed(-10.0, 20.0), -29.0, 0.6);

        const auto s = onlyOn({ FxModule::compressor }, { { FxParam::compThreshold, -40 }, { FxParam::compRatio, 4 }, { FxParam::compAttack, 20 },
                                                          { FxParam::compRelease, 200 }, { FxParam::compLevel, 0 } });
        auto step = sine(1000.0, 3.0, kRate, juce::Decibels::decibelsToGain(-10.0));
        for (std::size_t i = 0; i < step.size(); ++i)
            if (i < at(1.0) || i >= at(2.0))
                step[i] *= juce::Decibels::decibelsToGain(-35.0f); // well below the threshold
        const auto out = play(*chainWith(s), step).left;
        const auto gainAt = [&](double sec) { return toDb(rms(out, at(sec), at(sec + 0.002)) / rms(step, at(sec), at(sec + 0.002))); };
        const auto full = gainAt(1.9);
        expectWithinAbsoluteError(full, -22.5, 0.7);
        expectWithinAbsoluteError(gainAt(1.02) / full, 0.63, 0.1, "attack time");
        expectWithinAbsoluteError(gainAt(2.2) / full, 0.37, 0.1, "release time");
        expectWithinAbsoluteError(gainAt(2.99), 0.0, 0.4);
    }

    void testDelay()
    {
        beginTest("echoes come when they should");
        Signal click(static_cast<std::size_t>(3.0 * kRate), 0.0f);
        click[4800] = 0.5f;
        const auto echoAt = [&](const Signal& signal, double sec)
        {
            const auto from = signal.begin() + 4800 + static_cast<std::ptrdiff_t>(sec * kRate) - 480;
            const auto loudest = std::max_element(from, from + 960, [](float a, float b) { return std::abs(a) < std::abs(b); });
            return std::pair { static_cast<int>(loudest - from) - 480, std::abs(*loudest) };
        };
        auto settings = onlyOn({ FxModule::delay }, { { FxParam::delayTime, 250 }, { FxParam::delayFeedback, 50 }, { FxParam::delayMix, 50 }, { FxParam::delayTone, 10 } });
        auto out = play(*chainWith(settings), click);
        auto previous = 1.0f;
        for (int i = 1; i <= 4; ++i)
        {
            const auto [offset, level] = echoAt(out.left, 0.25 * i);
            expectWithinAbsoluteError(offset, 0, 4); // the tone filter rounds every echo a little more
            expectGreaterThan(level, previous * 0.3f);
            expectLessThan(level, previous * 0.6f);
            previous = level;
        }
        expectWithinAbsoluteError(out.left[4800], 0.5f, 0.001f);

        beginTest("synced to the tempo, and following it");
        settings.set(FxParam::delaySync, 5.0f); // dotted eighth
        auto chain = chainWith(settings);
        chain->setTempo(120.0);
        play(*chain, Signal(9600, 0.0f));
        expectWithinAbsoluteError(echoAt(play(*chain, click).left, 0.375).first, 0, 2);
        chain->setTempo(90.0);
        play(*chain, Signal(480000, 0.0f));
        expectWithinAbsoluteError(echoAt(play(*chain, click).left, 0.5).first, 0, 2);

        beginTest("ping-pong goes from side to side");
        settings.set(FxParam::delayPingPong, 1.0f);
        settings.set(FxParam::delaySync, 0.0f);
        out = play(*chainWith(settings), click);
        expectGreaterThan(echoAt(out.left, 0.25).second, 0.1f);
        expectLessThan(echoAt(out.right, 0.25).second, 1.0e-4f);
        expectGreaterThan(echoAt(out.right, 0.5).second, 0.05f);
        expectLessThan(echoAt(out.left, 0.5).second, 1.0e-4f);
    }

    void testReverb()
    {
        beginTest("reverb dies away in the time it says");
        for (const auto type : { ReverbType::room, ReverbType::plate, ReverbType::hall })
            for (const auto decay : { 0.8, 2.0, 5.0 })
                for (const auto rate : { 44100.0, 96000.0 })
                {
                    const auto settings = onlyOn({ FxModule::reverb }, { { FxParam::reverbType, static_cast<int>(type) }, { FxParam::reverbDecay, decay },
                                                                         { FxParam::reverbMix, 100 }, { FxParam::reverbTone, 10 } });
                    // A burst around 500 Hz, then the slope of the backward integral (Schroeder).
                    auto burst = sine(500.0, decay + 1.0, rate, 0.5);
                    for (std::size_t i = static_cast<std::size_t>(0.1 * rate); i < burst.size(); ++i)
                        burst[i] = 0.0f;
                    const auto tail = play(*chainWith(settings, rate), burst).left;
                    std::vector<double> energy(tail.size() + 1, 0.0);
                    for (auto i = tail.size(); i-- > 0;)
                        energy[i] = energy[i + 1] + static_cast<double>(tail[i]) * tail[i];
                    const auto start = static_cast<std::size_t>(0.35 * rate); // once the first echoes are over
                    auto from = start, to = start;
                    while (to < tail.size() && energy[to] > energy[start] * 1.0e-3)
                        if (energy[++to] > energy[start] * std::pow(10.0, -0.5))
                            from = to;
                    const auto measured = 60.0 / 25.0 * static_cast<double>(to - from) / rate;
                    expectWithinAbsoluteError(measured / decay, 1.0, 0.2, textFor(FxParam::reverbType, static_cast<float>(type)) + " " + juce::String(decay));
                }

        beginTest("a mono guitar gets a wide, smooth tail");
        auto noise = Signal(static_cast<std::size_t>(3.0 * kRate), 0.0f);
        juce::Random random(4);
        for (std::size_t i = 0; i < 4800; ++i)
            noise[i] = random.nextFloat() - 0.5f;
        const auto wet = play(*chainWith(onlyOn({ FxModule::reverb }, { { FxParam::reverbType, 2 }, { FxParam::reverbDecay, 3 }, { FxParam::reverbMix, 100 } })), noise);
        auto both = 0.0, l = 0.0, r = 0.0;
        for (std::size_t i = 14400; i < noise.size(); ++i)
        {
            both += static_cast<double>(wet.left[i]) * wet.right[i];
            l += static_cast<double>(wet.left[i]) * wet.left[i];
            r += static_cast<double>(wet.right[i]) * wet.right[i];
        }
        expectLessThan(std::abs(both) / std::sqrt(l * r), 0.3, "the sides hardly resemble each other");
        expectWithinAbsoluteError(toDb(std::sqrt(l / r)), 0.0, 1.0);
        // No single tone stands out by ringing on.
        const Spectrum late(wet.left, kRate, 14, 72000);
        std::vector<double> levels;
        for (auto hz = 200.0; hz < 2000.0; hz += late.binHz())
            levels.push_back(late.at(hz, 0));
        auto worst = 0.0;
        constexpr std::ptrdiff_t reach = 40; // compared with its neighbours, as the top dies away sooner
        for (std::ptrdiff_t i = reach; i + reach < static_cast<std::ptrdiff_t>(levels.size()); ++i)
        {
            std::vector<double> around(levels.begin() + i - reach, levels.begin() + i + reach);
            std::nth_element(around.begin(), around.begin() + reach, around.end());
            worst = juce::jmax(worst, toDb(levels[static_cast<std::size_t>(i)] / around[static_cast<std::size_t>(reach)]));
        }
        expectLessThan(worst, 14.5); // noise reaches about 9
    }

    void testModulation()
    {
        beginTest("modulation moves at the rate it says");
        const auto settings = onlyOn({ FxModule::modulation }, { { FxParam::modType, 3 }, { FxParam::modRate, 5 }, { FxParam::modDepth, 60 } });
        const auto out = play(*chainWith(settings), sine(1000.0, 2.0, kRate, 0.5)).left;
        std::vector<double> levels;
        for (std::size_t i = 0; i + 480 <= out.size(); i += 480)
            levels.push_back(rms(out, i, i + 480));
        auto dips = 0;
        for (std::size_t i = 1; i + 1 < levels.size(); ++i)
            dips += levels[i] < levels[i - 1] && levels[i] <= levels[i + 1] ? 1 : 0;
        expectWithinAbsoluteError(dips, 10, 1);
        const auto [lowest, highest] = std::minmax_element(levels.begin(), levels.end());
        expectWithinAbsoluteError(*lowest / *highest, 0.4, 0.04);

        beginTest("chorus, flanger and phaser change the sound but not the loudness");
        const auto phrase = guitarPhrase(kRate);
        const auto dry = loudness(phrase, phrase, kRate);
        for (const auto type : { 0, 1, 2 })
        {
            const auto wet = play(*chainWith(onlyOn({ FxModule::modulation }, { { FxParam::modType, type }, { FxParam::modDepth, 70 }, { FxParam::modFeedback, 40 } })), phrase);
            expectWithinAbsoluteError(loudness(wet.left, wet.right, kRate), dry, 3.5, "type " + juce::String(type));
            auto difference = Signal(phrase.size());
            for (std::size_t i = 0; i < phrase.size(); ++i)
                difference[i] = wet.left[i] - wet.right[i];
            expectGreaterThan(toDb(rms(difference) / rms(wet.left)), -25.0, "it is stereo");
        }
    }

    // ------------------------------------------------------------ Switching

    void testSwitching()
    {
        beginTest("no switch clicks");
        // A low, steady tone has nothing up high, so anything there is a click.
        const auto tone = sine(196.0, 1.2, kRate, 0.25);
        auto base = onlyOn({ FxModule::input, FxModule::equaliser, FxModule::cabinet, FxModule::delay, FxModule::reverb, FxModule::output },
                           { { FxParam::delayMix, 40 }, { FxParam::reverbMix, 40 }, { FxParam::eqLow, 3 }, { FxParam::compThreshold, -40 } });
        const auto clickOf = [&](const FxSettings& from, const FxSettings& to, FxChain::Change change)
        {
            auto chain = chainWith(from);
            play(*chain, tone);
            chain->setSettings(to, change);
            auto on = tone; // carries on where the first one stopped
            for (std::size_t i = 0; i < on.size(); ++i)
                on[i] = static_cast<float>(0.25 * std::sin(juce::MathConstants<double>::twoPi * 196.0 * static_cast<double>(i + tone.size()) / kRate));
            const auto out = play(*chain, on);
            auto coefficients = juce::dsp::IIR::Coefficients<double>::makeHighPass(kRate, 6000.0, 0.7071);
            juce::dsp::IIR::Filter<double> a(coefficients), b(coefficients);
            auto worst = 0.0;
            for (std::size_t i = 0; i < out.left.size(); ++i)
            {
                const auto y = std::abs(b.processSample(a.processSample(out.left[i])));
                if (i > 100) // the filter starts from nothing
                    worst = juce::jmax(worst, y);
            }
            return toDb(worst);
        };
        constexpr auto limit = -74.0; // a click of a thousandth of full scale would be louder
        for (int i = 0; i < kFxModuleCount; ++i)
        {
            const auto module = static_cast<FxModule>(i);
            if (module == FxModule::drive || module == FxModule::amp)
                continue; // these make overtones themselves; see below
            auto other = base;
            other.setOn(module, !other.isOn(module));
            expectLessThan(clickOf(base, other, FxChain::Change::edit), limit, infoFor(module).name);
            expectLessThan(clickOf(other, base, FxChain::Change::edit), limit, infoFor(module).name);
        }
        auto moved = base;
        moved.move(FxModule::reverb, 1);
        expectLessThan(clickOf(base, moved, FxChain::Change::edit), limit, "reorder");
        for (const auto& [param, value] : { std::pair { FxParam::inputGain, 12.0f }, std::pair { FxParam::cabLowCut, 300.0f }, std::pair { FxParam::cabModel, 3.0f },
                                            std::pair { FxParam::eqMid, 15.0f }, std::pair { FxParam::delayTime, 731.0f }, std::pair { FxParam::delayMix, 100.0f },
                                            std::pair { FxParam::delayPingPong, 1.0f }, std::pair { FxParam::reverbType, 2.0f }, std::pair { FxParam::reverbDecay, 9.0f },
                                            std::pair { FxParam::reverbPreDelay, 140.0f }, std::pair { FxParam::outputLevel, -40.0f }, std::pair { FxParam::gateThreshold, -20.0f } })
        {
            auto other = base;
            other.set(param, value);
            expectLessThan(clickOf(base, other, FxChain::Change::edit), limit, infoFor(param).help);
            expectLessThan(clickOf(other, base, FxChain::Change::recall), limit, infoFor(param).help);
        }

        beginTest("distorting presets fade over without a burst");
        const auto& presets = factoryFxPresets();
        const auto phrase = guitarPhrase(kRate);
        for (std::size_t i = 0; i < presets.size(); ++i)
        {
            const auto& from = presets[i].settings;
            const auto& to = presets[(i + 7) % presets.size()].settings;
            const auto alone = juce::jmax(loudestStep(play(*chainWith(from), phrase).left, kRate, 9000.0), loudestStep(play(*chainWith(to), phrase).left, kRate, 9000.0));
            auto chain = chainWith(from);
            Signal joined;
            for (std::size_t at = 0; at + 24000 <= phrase.size(); at += 24000)
            {
                const auto part = play(*chain, Signal(phrase.begin() + static_cast<std::ptrdiff_t>(at), phrase.begin() + static_cast<std::ptrdiff_t>(at + 24000)));
                joined.insert(joined.end(), part.left.begin(), part.left.end());
                chain->setSettings(at / 24000 % 2 == 0 ? to : from, FxChain::Change::recall);
            }
            expectLessThan(toDb(loudestStep(joined, kRate, 9000.0) / alone), 4.0, presets[i].name);
        }

        beginTest("old echoes ring out under the next preset");
        auto chain = chainWith(onlyOn({ FxModule::delay }, { { FxParam::delayTime, 400 }, { FxParam::delayMix, 50 }, { FxParam::delayFeedback, 0 } }));
        auto pluck = Signal(4800, 0.0f);
        addPluck(pluck, 0.0, 440.0, 0.09, 0.5, kRate);
        play(*chain, pluck);
        chain->setSettings(onlyOn({}), FxChain::Change::recall);
        const auto after = play(*chain, Signal(48000, 0.0f)).left;
        expectGreaterThan(rms(after, 14400, 19200), 0.02);
        expectLessThan(rms(after, 28800, 48000), 1.0e-6);

        beginTest("a sound that is switched back and forth quickly settles on the last one");
        for (int i = 0; i < 60; ++i)
        {
            chain->setSettings(presets[static_cast<std::size_t>(i) % presets.size()].settings, FxChain::Change::recall);
            play(*chain, Signal(phrase.begin() + i * 700, phrase.begin() + i * 700 + 700), 64);
        }
        chain->setSettings(onlyOn({}), FxChain::Change::recall);
        play(*chain, Signal(48000 * 14, 0.0f), 2048);
        const auto plain = play(*chain, tone).left;
        auto difference = 0.0f;
        for (std::size_t i = 0; i < tone.size(); ++i)
            difference = juce::jmax(difference, std::abs(plain[i] - tone[i]));
        expectLessThan(difference, 1.0e-6f);
    }

    // ------------------------------------------------------------ Robustness

    void testRobustness()
    {
        beginTest("stable with extreme settings, signals, rates and block sizes");
        auto random = getRandom();
        for (const auto rate : { 44100.0, 48000.0, 88200.0, 192000.0 })
        {
            FxChain chain;
            chain.prepareToPlay(rate, 256);
            for (int round = 0; round < 40; ++round)
            {
                FxSettings settings;
                for (int i = 0; i < kFxParamCount; ++i)
                {
                    const auto& info = infoFor(static_cast<FxParam>(i));
                    const auto pick = random.nextInt(3);
                    settings.set(static_cast<FxParam>(i), pick == 0 ? info.low : pick == 1 ? info.high : info.low + (info.high - info.low) * random.nextFloat());
                }
                for (auto& on : settings.enabled)
                    on = random.nextInt(4) > 0;
                for (int i = 0; i < 5; ++i)
                    settings.move(static_cast<FxModule>(1 + random.nextInt(8)), 1 + random.nextInt(8));
                chain.setTempo(random.nextInt(3) == 0 ? 20.0 : 300.0 * random.nextDouble());
                chain.setSettings(settings, random.nextBool() ? FxChain::Change::edit : FxChain::Change::recall);

                Signal left(static_cast<std::size_t>(0.15 * rate)), right(left.size());
                const auto kind = random.nextInt(4);
                for (std::size_t i = 0; i < left.size(); ++i)
                {
                    left[i] = kind == 0 ? (i / 50 % 2 == 0 ? 1.0f : -1.0f) : kind == 1 ? random.nextFloat() * 2.0f - 1.0f : kind == 2 ? 1.0f : 0.0f;
                    right[i] = kind == 1 ? left[i] * 0.5f : -left[i];
                }
                if (round % 10 == 3)
                    left[100] = std::numeric_limits<float>::quiet_NaN();
                if (round % 10 == 4)
                    right[50] = std::numeric_limits<float>::infinity();
                const auto out = play(chain, left, right, 1 + random.nextInt(2048), &random);
                const auto highest = juce::jmax(peak(out.left), peak(out.right));
                const auto finite = [](float x) { return std::isfinite(x); };
                expect(std::all_of(out.left.begin(), out.left.end(), finite) && std::all_of(out.right.begin(), out.right.end(), finite), toJson({ {}, {}, {}, settings }));
                expect(highest <= 4.0, toJson({ {}, {}, {}, settings }));
            }
            chain.setSettings(onlyOn({}), FxChain::Change::recall);
            play(chain, Signal(static_cast<std::size_t>(rate * 14.0), 0.0f), 2048);
            expectEquals(peak(play(chain, Signal(4800, 0.0f)).left), 0.0, "and it comes to rest");
        }

        beginTest("a new device in the middle of a sound");
        FxChain chain;
        chain.setSettings(factoryFxPresets()[5].settings, FxChain::Change::recall);
        const auto phrase = guitarPhrase(kRate);
        for (const auto rate : { 44100.0, 192000.0, 48000.0 })
        {
            chain.prepareToPlay(rate, 128);
            expectGreaterThan(rms(play(chain, phrase).left), 0.005);
        }

        beginTest("clipping at the input is noticed, loud settings are not taken for it");
        auto loud = chainWith(onlyOn({ FxModule::input }, { { FxParam::inputGain, 24 } }));
        play(*loud, sine(220.0, 0.2, kRate, 0.9));
        expectEquals(loud->consumeClippedSamples(), 0);
        expectWithinAbsoluteError(loud->consumeInputPeak(), 0.9f, 0.01f);
        play(*loud, sine(220.0, 0.2, kRate, 1.0));
        expectGreaterThan(loud->consumeClippedSamples(), 0);
        expectEquals(loud->consumeClippedSamples(), 0);
    }

    void testAudioThread()
    {
        beginTest("the audio thread allocates nothing, whatever is switched or loaded");
        const auto file = juce::File::createTempFile("wav");
        writeWav(file, 44100.0, 3000);
        FxChain chain;
        chain.setImpulseFolder(file.getParentDirectory());
        chain.prepareToPlay(kRate, 256);
        juce::AudioBuffer<float> buffer(2, 256);
        juce::MidiBuffer midi;
        auto random = getRandom();
        HeapWatch watch;
#if JUCE_WINDOWS
        expect(watch.usesHeap([&] { std::free(std::malloc(100000)); }), "the watch itself works");
#endif
        auto allocating = 0;
        for (int i = 0; i < 600; ++i)
        {
            if (i % 9 == 0)
            {
                auto settings = factoryFxPresets()[static_cast<std::size_t>(random.nextInt(static_cast<int>(factoryFxPresets().size())))].settings;
                if (random.nextBool())
                {
                    settings.set(FxParam::cabModel, static_cast<float>(CabModel::ownFile));
                    settings.cabinetFile = file.getFileName();
                }
                chain.setSettings(settings, random.nextBool() ? FxChain::Change::edit : FxChain::Change::recall);
            }
            for (int side = 0; side < 2; ++side)
                for (int n = 0; n < 256; ++n)
                    buffer.setSample(side, n, random.nextFloat() - 0.5f);
            allocating += watch.usesHeap([&] { chain.processBlock(buffer, midi); }) ? 1 : 0;
        }
        expectEquals(allocating, 0);
        expect(!chain.isImpulseMissing());
        file.deleteFile();

        beginTest("settings may change on one thread while another plays");
        FxChain shared;
        shared.prepareToPlay(kRate, 128);
        std::atomic<bool> stop { false };
        std::atomic<bool> sane { true };
        std::thread audio([&]
        {
            juce::AudioBuffer<float> block(2, 128);
            juce::MidiBuffer none;
            juce::Random noise(1);
            while (!stop)
            {
                for (int n = 0; n < 128; ++n)
                    for (int side = 0; side < 2; ++side)
                        block.setSample(side, n, noise.nextFloat() * 0.4f - 0.2f);
                shared.processBlock(block, none);
                if (!std::isfinite(block.getMagnitude(0, 128)) || block.getMagnitude(0, 128) > 50.0f)
                    sane = false;
            }
        });
        for (int i = 0; i < 1500; ++i)
        {
            auto settings = factoryFxPresets()[static_cast<std::size_t>(i) % factoryFxPresets().size()].settings;
            settings.set(FxParam::cabModel, static_cast<float>(i % 6)); // builds and drops an impulse response
            shared.setSettings(settings, i % 3 == 0 ? FxChain::Change::edit : FxChain::Change::recall);
            if (i % 8 == 0)
                juce::Thread::sleep(1);
        }
        stop = true;
        audio.join();
        expect(sane.load());

        beginTest("a block takes a small part of its time");
        for (const auto rate : { 48000.0, 192000.0 })
        {
            auto slowest = 0.0;
            juce::String slowestName;
            const auto phrase = guitarPhrase(rate);
            const Signal part(phrase.begin() + static_cast<std::ptrdiff_t>(4.0 * rate), phrase.begin() + static_cast<std::ptrdiff_t>(5.0 * rate));
            for (const auto& preset : factoryFxPresets())
            {
                auto test = chainWith(preset.settings, rate);
                auto best = 1.0;
                for (int run = 0; run < 3; ++run) // others use this machine too
                {
                    const auto start = juce::Time::getHighResolutionTicks();
                    play(*test, part);
                    best = juce::jmin(best, juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start));
                }
                if (best > slowest)
                {
                    slowest = best;
                    slowestName = preset.name;
                }
            }
            logMessage(juce::String(juce::roundToInt(rate)) + " Hz: the most demanding preset, " + slowestName + ", takes " + juce::String(slowest * 100.0, 2) + "% of real time");
            expectLessThan(slowest, rate > 100000.0 ? 0.25 : 0.12);
        }

        // While one sound is faded into the next both are running.
        FxChain busy;
        busy.prepareToPlay(kRate, 256);
        const auto phrase = guitarPhrase(kRate);
        const Signal part(phrase.begin(), phrase.begin() + 4800);
        const auto start = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < 100; ++i)
        {
            busy.setSettings(factoryFxPresets()[static_cast<std::size_t>(i) % factoryFxPresets().size()].settings, FxChain::Change::recall);
            play(busy, part);
        }
        const auto load = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) / 10.0;
        logMessage("Another preset ten times a second takes " + juce::String(load * 100.0, 2) + "% of real time");
        expectLessThan(load, 0.25);
    }

    static void writeWav(const juce::File& file, double rate, int length)
    {
        juce::AudioBuffer<float> impulse(1, length);
        juce::Random random(5);
        for (int i = 0; i < length; ++i)
            impulse.setSample(0, i, (random.nextFloat() - 0.5f) * std::exp(-static_cast<float>(i) * 0.004f));
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
        writer->writeFromAudioSampleBuffer(impulse, 0, length);
    }

    void testInEngine()
    {
        beginTest("plays in the engine's play-along channel");
        TransportEngine engine(TransportEngine::Output::manual);
        auto chain = std::make_shared<FxChain>();
        chain->setSettings(factoryFxPresets()[8].settings, FxChain::Change::recall);
        engine.setInputEnabled(true);
        engine.setMonitoringEnabled(true);
        engine.setInsert(ChannelId::playAlong, chain);
        const auto phrase = guitarPhrase(engine.getSampleRate());
        juce::AudioBuffer<float> input(2, static_cast<int>(phrase.size())), output(2, input.getNumSamples());
        for (int side = 0; side < 2; ++side)
            input.copyFrom(side, 0, phrase.data(), input.getNumSamples());
        output.clear();
        engine.render(output, &input);
        expectGreaterThan(output.getRMSLevel(0, 0, output.getNumSamples()), 0.01f);
        expectLessThan(output.getMagnitude(0, output.getNumSamples()), 1.01f);
        expectGreaterThan(chain->consumeInputPeak(), 0.1f);

        engine.changeManualRate(96000.0); // the engine prepares the chain again
        output.clear();
        engine.render(output, &input);
        expectGreaterThan(output.getRMSLevel(0, 0, output.getNumSamples()), 0.005f);
        engine.setInsert(ChannelId::playAlong, nullptr);
        engine.render(output, &input);
    }
};

FxSoundTests fxSoundTests;
} // namespace
} // namespace toanjam
