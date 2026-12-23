#include <JuceHeader.h>

#include "AudioTestTools.h"
#include "audio/BackingEqualizer.h"
#include "audio/Limiter.h"

namespace toanjam
{

using namespace audiotest;

class AudioMixerTests final : public juce::UnitTest
{
public:
    AudioMixerTests() : juce::UnitTest("Audio mixer", "audio") {}

    void runTest() override
    {
        testChannels();
        testDefaults();
        testEqualizer();
        testLimiter();
        testInput();
        testInserts();
        testRecording();
        testMixdown();
        testDeviceState();
    }

private:
    // Halves the level and counts how it is treated.
    struct HalfGain final : juce::AudioProcessor
    {
        HalfGain() : juce::AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo())
                                                           .withOutput("Out", juce::AudioChannelSet::stereo())) {}
        const juce::String getName() const override { return "Half"; }
        void prepareToPlay(double sampleRate, int) override { rate = sampleRate; ++prepared; }
        void releaseResources() override { ++released; }
        void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override { buffer.applyGain(0.5f); ++blocks; }
        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return false; }
        bool producesMidi() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        bool hasEditor() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram(int) override {}
        const juce::String getProgramName(int) override { return {}; }
        void changeProgramName(int, const juce::String&) override {}
        void getStateInformation(juce::MemoryBlock&) override {}
        void setStateInformation(const void*, int) override {}

        double rate = 0.0;
        int prepared = 0, released = 0, blocks = 0;
    };

    // Two guitar tracks an octave apart and a click, all easy to tell apart by pitch.
    static Song twoTracks()
    {
        auto song = emptySong(120.0, 4);
        song.tracks.push_back(guitarTrack({ note(0.0, 8.0, 0, 0) }, 16)); // organ, E2
        song.tracks.push_back(guitarTrack({ note(0.0, 8.0, 5, 3) }, 73)); // flute, G4
        return song;
    }

    static double strength(const juce::AudioBuffer<float>& audio, int channel, double key)
    {
        return strengthAt(audio.getReadPointer(channel, audio.getNumSamples() - 24000), 24000, midiHz(key));
    }

    static juce::AudioBuffer<float> sine(double hz, double seconds, float gain, double rate = kRate)
    {
        juce::AudioBuffer<float> audio(2, static_cast<int>(seconds * rate));
        for (int i = 0; i < audio.getNumSamples(); ++i)
            for (int channel = 0; channel < 2; ++channel)
                audio.setSample(channel, i, gain * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * i / rate)));
        return audio;
    }

    static juce::AudioBuffer<float> readFile(const juce::File& file, double& rate)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr)
            return {};
        rate = reader->sampleRate;
        juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
        reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
        return audio;
    }

    void testChannels()
    {
        beginTest("gain, pan, mute and solo act on their own strip and glide");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(twoTracks()));
        engine.setOutputGain(1.0f);
        engine.play();
        const auto first = ChannelId::track(0), second = ChannelId::track(1);
        const auto before = render(engine, 1.0);
        const auto low = strength(before, 0, 40), high = strength(before, 0, 67);
        expect(low > 0.005 && high > 0.005);

        ChannelState state;
        state.muted = true;
        engine.setChannel(first, state);
        const auto muting = render(engine, 2.5);
        expect(strength(muting, 0, 40) < low * 0.001, "muted");
        expectWithinAbsoluteError(strength(muting, 0, 67), high, high * 0.1);
        engine.consumePeak(first);
        render(engine, 0.1);
        expectEquals(engine.consumePeak(first), 0.0f);
        expect(engine.consumePeak(second) > 0.01f);
        expectEquals(engine.consumePeak(ChannelId::metronome), 0.0f);

        state = {};
        state.solo = true;
        engine.setChannel(first, state);
        const auto soloed = render(engine, 1.0);
        expectWithinAbsoluteError(strength(soloed, 0, 40), low, low * 0.1, "a held note comes back when unmuted");
        expect(strength(soloed, 0, 67) < high * 0.001, "solo silences the others");

        state = {};
        state.gain = 0.5f;
        state.pan = 1.0f;
        engine.setChannel(first, state);
        const auto panned = render(engine, 1.0);
        expect(strength(panned, 0, 40) < low * 0.05, "panned away"); // the shared room stays centred
        expectWithinAbsoluteError(strength(panned, 1, 40), low * 0.5, low * 0.05);

        beginTest("a gain change does not click");
        engine.setChannel(second, [] { ChannelState s; s.muted = true; return s; }());
        render(engine, 0.5);
        engine.setChannel(first, {});
        const auto steady = render(engine, 0.5);
        state = {};
        state.gain = 0.0f;
        engine.setChannel(first, state);
        const auto closing = render(engine, 0.1);
        const auto steepest = [](const juce::AudioBuffer<float>& audio)
        {
            auto step = 0.0f;
            for (int i = 1; i < audio.getNumSamples(); ++i)
                step = juce::jmax(step, std::abs(audio.getSample(0, i) - audio.getSample(0, i - 1)));
            return step;
        };
        expect(steepest(closing) < steepest(steady) * 1.2f);
    }

    void testDefaults()
    {
        beginTest("tracks follow the song until they are set, and hide behind a real recording");
        TransportEngine engine(TransportEngine::Output::manual);
        auto song = twoTracks();
        song.tracks[0].volume = 0.6f;
        song.tracks[0].pan = -0.3f;
        song.tracks[1].muted = true;
        engine.setSong(share(song));
        expectEquals(engine.getChannel(ChannelId::track(0)).gain, 0.6f);
        expectEquals(engine.getChannel(ChannelId::track(0)).pan, -0.3f);
        expect(!engine.getChannel(ChannelId::track(0)).muted && engine.getChannel(ChannelId::track(1)).muted);

        song.backingAudioPath = "recording.ogg";
        engine.setSong(share(song));
        expect(engine.getChannel(ChannelId::track(0)).muted);
        ChannelState opened;
        opened.gain = 1.2f;
        engine.setChannel(ChannelId::track(0), opened);
        engine.setSong(share(song));
        expect(!engine.getChannel(ChannelId::track(0)).muted, "an edit keeps the mixer");
        engine.resetTrackChannels();
        expect(engine.getChannel(ChannelId::track(0)).muted);
        expectEquals(engine.getOutputGain(), 0.5f);
        engine.setOutputGain(1.5f);
        expectEquals(engine.getChannel(ChannelId::master).gain, 1.5f);
    }

    void testEqualizer()
    {
        beginTest("each equalizer band moves its own range and flat changes nothing");
        const auto gainAt = [](const BackingEq& eq, double hz)
        {
            BackingEqualizer equalizer;
            equalizer.prepare(kRate);
            auto audio = sine(hz, 1.0, 0.25f);
            for (int at = 0; at < audio.getNumSamples(); at += 256)
                equalizer.process(eq, audio.getWritePointer(0, at), audio.getWritePointer(1, at), juce::jmin(256, audio.getNumSamples() - at));
            return juce::Decibels::gainToDecibels(strengthAt(audio.getReadPointer(1, 24000), 24000, hz) / 0.25);
        };
        for (std::size_t band = 0; band < BackingEq::bandCount; ++band)
        {
            BackingEq eq;
            eq.gainDb[band] = -9.0f;
            const double probes[] { 30.0, 250.0, 1000.0, 3500.0, 17000.0 };
            for (std::size_t probe = 0; probe < BackingEq::bandCount; ++probe)
            {
                const auto gain = gainAt(eq, probes[probe]);
                if (probe == band)
                    expectWithinAbsoluteError(gain, -9.0, 0.8, "band " + juce::String(static_cast<int>(band)));
                else
                    expect(gain > -3.0, "band " + juce::String(static_cast<int>(band)) + " leaks into " + juce::String(probes[probe]));
            }
        }
        expectEquals(gainAt({}, 1000.0), gainAt({}, 1000.0));
        expectWithinAbsoluteError(gainAt({}, 1000.0), 0.0, 1.0e-3);
    }

    void testLimiter()
    {
        beginTest("the limiter holds the ceiling and leaves quieter sound alone");
        Limiter limiter;
        limiter.prepare(kRate);
        auto audio = sine(300.0, 1.0, 0.9f);
        const auto original = audio;
        audio.applyGain(0, 12000, 12000, 3.5f);
        limiter.process(audio.getWritePointer(0), audio.getWritePointer(1), audio.getNumSamples());
        const auto delay = limiter.latencyFrames();
        auto different = 0;
        for (int i = 0; i < 11000; ++i)
            different += audio.getSample(0, i + delay) != original.getSample(0, i);
        expectEquals(different, 0);
        expect(audio.getMagnitude(0, audio.getNumSamples()) <= Limiter::ceiling);
        // Turned down, not chopped: hardly any new overtones once it has settled.
        expect(strengthAt(audio.getReadPointer(0, 14400), 9600, 900.0) < 0.02 * strengthAt(audio.getReadPointer(0, 14400), 9600, 300.0));
        expectWithinAbsoluteError(static_cast<double>(audio.getMagnitude(0, 44000, 4000)), 0.9, 0.01);

        std::vector<float> broken(64, std::numeric_limits<float>::quiet_NaN()), infinite(64, std::numeric_limits<float>::infinity());
        limiter.process(broken.data(), infinite.data(), 64);
        limiter.process(broken.data(), infinite.data(), 64);
        for (int i = 0; i < 64; ++i)
            expect(std::isfinite(broken[static_cast<std::size_t>(i)]) && std::isfinite(infinite[static_cast<std::size_t>(i)]));
    }

    static juce::AudioBuffer<float> renderInput(TransportEngine& engine, const juce::AudioBuffer<float>& input)
    {
        juce::AudioBuffer<float> output(2, input.getNumSamples());
        engine.render(output, &input);
        return output;
    }

    void testInput()
    {
        beginTest("the input is metered and tapped but only heard when monitored");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setOutputGain(1.0f);
        auto input = sine(196.0, 1.0, 0.25f);
        input.clear(1, 0, input.getNumSamples());
        expectEquals(renderInput(engine, input).getMagnitude(0, 48000), 0.0f);
        expectWithinAbsoluteError(engine.consumeInputPeak(), 0.25f, 0.001f);
        std::vector<float> tuner(8192);
        expectEquals(engine.readInput(tuner.data(), 8192), static_cast<std::int64_t>(48000));
        expectEquals(tuner.back(), input.getSample(0, 47999));
        expectWithinAbsoluteError(cents(pitchNear(tuner.data(), 8192, 196.0), 196.0), 0.0, 1.0);

        engine.setMonitoringEnabled(true);
        const auto heard = renderInput(engine, input);
        expectWithinAbsoluteError(strengthAt(heard.getReadPointer(0, 24000), 24000, 196.0), 0.25, 0.002);
        expectWithinAbsoluteError(strengthAt(heard.getReadPointer(1, 24000), 24000, 196.0), 0.25, 0.002, "one side is heard in the centre");
        engine.setInputChannel(1, false);
        expectEquals(renderInput(engine, input).getMagnitude(24000, 24000), 0.0f);
        engine.setInputChannel(0, true);
        const auto stereo = renderInput(engine, input);
        expect(stereo.getMagnitude(0, 24000, 24000) > 0.2f && stereo.getMagnitude(1, 24000, 24000) == 0.0f);
    }

    void testInserts()
    {
        beginTest("processors sit in the input path and are let go cleanly");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setOutputGain(1.0f);
        engine.setMonitoringEnabled(true);
        const auto input = sine(196.0, 1.0, 0.4f);
        const auto effect = std::make_shared<HalfGain>(), plugin = std::make_shared<HalfGain>();
        engine.setInsert(ChannelId::playAlong, effect);
        expectWithinAbsoluteError(renderInput(engine, input).getMagnitude(24000, 24000), 0.2f, 0.001f);
        engine.setInsert(ChannelId::pluginHost, plugin);
        expectWithinAbsoluteError(renderInput(engine, input).getMagnitude(24000, 24000), 0.1f, 0.001f);
        expect(engine.consumePeak(ChannelId::pluginHost) > 0.05f);

        engine.changeManualRate(44100.0);
        expectEquals(effect->prepared, 2);
        expectEquals(effect->rate, 44100.0);
        engine.setInsert(ChannelId::playAlong, nullptr);
        expectEquals(effect->released, 1); // from the rate change; still running in the audio thread's eyes
        renderInput(engine, input);
        expectEquals(effect->released, 2);
        expectEquals(effect.use_count(), 1L);

        engine.setMonitoringEnabled(false);
        const auto blocks = plugin->blocks;
        renderInput(engine, input);
        expect(plugin->blocks > blocks, "the plugin host also runs without input");
        const juce::ScopedLock busy(plugin->getCallbackLock());
        renderInput(engine, input);
    }

    void testRecording()
    {
        beginTest("a take holds the chosen sources, with the guitar on the beat it was played to");
        const auto folder = juce::File::createTempFile("take");
        folder.createDirectory();
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 4)));
        engine.setMetronomeEnabled(true);
        engine.setOutputGain(0.0f); // the master fader does not matter to a recording
        const auto input = sine(330.0, 2.0, 0.3f);

        const auto take = [&](const juce::String& fileName, std::uint32_t sources)
        {
            engine.stop();
            RecordingSettings settings;
            settings.file = folder.getChildFile(fileName);
            settings.sources = sources;
            expectEquals(engine.startRecording(settings), juce::String());
            engine.play();
            renderInput(engine, input);
            const auto status = engine.getRecordingStatus();
            expect(status.active);
            expectWithinAbsoluteError(status.seconds, 2.0, 0.001);
            engine.stopRecording();
            expect(!engine.getRecordingStatus().active);
            expect(!engine.getRecordingStatus().damaged);
            auto rate = 0.0;
            auto audio = readFile(settings.file, rate);
            expectEquals(rate, kRate);
            return audio;
        };

        const auto both = take("both.wav", RecordingSettings::inputLeft | RecordingSettings::metronome);
        expectEquals(both.getNumSamples(), 96000);
        expectWithinAbsoluteError(strengthAt(both.getReadPointer(1, 6000), 12000, 330.0), 0.3, 0.01);

        const auto clicks = take("clicks.wav", RecordingSettings::metronome);
        const auto beats = onsets(clicks, 0.05f, 4000);
        expectEquals(static_cast<int>(beats.size()), 4);
        for (std::size_t i = 0; i < beats.size(); ++i)
            expectWithinAbsoluteError(beats[i] / kRate, 0.5 * static_cast<double>(i) + 0.001, 0.0003); // its limiter's delay

        const auto dry = take("dry.flac", RecordingSettings::inputLeft | RecordingSettings::inputRight);
        expectWithinAbsoluteError(strengthAt(dry.getReadPointer(0, 48000), 40000, 330.0), 0.3, 0.001);
        expectWithinAbsoluteError(dry.getMagnitude(0, 96000), 0.3f, 0.001f);
        const auto processed = take("silent.wav", RecordingSettings::processedInput); // monitoring is off
        expectEquals(processed.getMagnitude(0, processed.getNumSamples()), 0.0f);
        const auto ogg = take("take.ogg", RecordingSettings::inputLeft);
        expectWithinAbsoluteError(strengthAt(ogg.getReadPointer(0, 24000), 40000, 330.0), 0.3, 0.02);

        RecordingSettings impossible;
        impossible.file = folder.getChildFile("take.xyz");
        expect(engine.startRecording(impossible).isNotEmpty());
        expect(!engine.getRecordingStatus().active);

        beginTest("what the player heard is moved back by the round trip");
        auto error = juce::String();
        juce::AudioFormatManager formats;
        RecordingSettings settings;
        settings.file = folder.getChildFile("trip.wav");
        settings.sources = RecordingSettings::inputLeft | RecordingSettings::metronome;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(settings.file);
        Recording recording(settings, juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions()
                                                                                         .withSampleRate(kRate).withNumChannels(2).withBitsPerSample(24)),
                            1000);
        std::vector<float> silence(4000), played(4000), guitar(4000);
        played[500] = 0.5f;
        guitar[1500] = 0.25f; // the answer to it, one round trip later
        const RecordBuses::Stereo none { silence.data(), silence.data() };
        recording.push({ { guitar.data(), guitar.data() }, none, none, none, { played.data(), played.data() } }, 4000);
        recording.finish();
        auto rate = 0.0;
        const auto trip = readFile(settings.file, rate);
        expectWithinAbsoluteError(trip.getSample(0, 1548), 0.75f, 0.001f);

        folder.deleteRecursively();
    }

    void testMixdown()
    {
        beginTest("a mixdown matches playback and leaves the engine alone");
        const auto file = juce::File::createTempFile(".wav");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(twoTracks()));
        engine.setOutputGain(1.0f);
        ChannelState muted;
        muted.muted = true;
        engine.setChannel(ChannelId::track(1), muted);
        engine.setMetronomeEnabled(true);
        engine.seek(3.0);

        const auto mixdown = engine.createMixdown({ file, false });
        auto last = 0.0;
        expectEquals(mixdown->run([&last](double progress) { last = progress; return true; }), juce::String());
        expectEquals(last, 1.0);
        auto rate = 0.0;
        const auto audio = readFile(file, rate);
        expect(audio.getNumSamples() > 8 * 48000 && audio.getNumSamples() < 12.1 * 48000);
        expectWithinAbsoluteError(engine.getPositionSec(), 3.0, 1.0e-9);

        engine.setMetronomeEnabled(false);
        engine.stop();
        engine.play();
        const auto live = render(engine, 4.0);
        auto worst = 0.0f;
        for (int i = 0; i + 48 < live.getNumSamples(); ++i)
            worst = juce::jmax(worst, std::abs(live.getSample(0, i + 48) - audio.getSample(0, i)));
        expect(worst < 1.0e-5f, "differs by " + juce::String(worst));

        const auto stopped = engine.createMixdown({ file, false });
        expectEquals(stopped->run([](double progress) { return progress < 0.5; }), juce::String());
        expect(!file.exists());
    }

    void testDeviceState()
    {
        beginTest("nothing is opened, and no input is claimed, until asked");
        TransportEngine engine;
        engine.setSong(share(emptySong(120.0, 4)));
        engine.setLoopRegion(1.0, 2.0, true);
        engine.seek(1.5);
        engine.setPlaybackRate(0.75);
        for (int i = 0; i < 5; ++i)
            engine.setSong(share(emptySong(120.0, 4)));
        engine.advanceFrame();
        expect(engine.getDeviceManager().getCurrentAudioDevice() == nullptr);
        expect(engine.createDeviceState() == nullptr);
        expect(!engine.isInputEnabled());
        expectWithinAbsoluteError(engine.getPositionSec(), 1.5, 1.0e-9);
        expectEquals(engine.getPlaybackRate(), 0.75);
        expect(!engine.isPlaying());
    }
};

static AudioMixerTests audioMixerTests;

} // namespace toanjam
