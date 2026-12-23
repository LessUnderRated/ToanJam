#include <JuceHeader.h>

#include <cstdlib>
#include <new>

#include "AudioTestTools.h"
#include "audio/AudioFileWriter.h"
#include "audio/PlayheadClock.h"

// Counts heap use on a thread that asked for it, to prove the audio path never allocates.
namespace
{
thread_local bool countAllocations = false;
thread_local int allocations = 0;
} // namespace

void* operator new(std::size_t size)
{
    if (countAllocations)
        ++allocations;
    if (auto* memory = std::malloc(size == 0 ? 1 : size))
        return memory;
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept
{
    if (countAllocations && memory != nullptr)
        ++allocations;
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept { operator delete(memory); }

namespace toanjam
{

using namespace audiotest;

class AudioTransportTests final : public juce::UnitTest
{
public:
    AudioTransportTests() : juce::UnitTest("Audio transport", "audio") {}

    void runTest() override
    {
        testTransparency();
        testAlignment();
        testLoop();
        testLoopEdits();
        testTrainer();
        testTempoChanges();
        testCountIn();
        testPitchUnderStretch();
        testEnd();
        testSongSwap();
        testRateChange();
        testNoAllocations();
        testPlayhead();
        testSilentDevice();
    }

private:
    static constexpr int kClickFrames = 200;

    static float clickSample(int i)
    {
        return 0.6f * static_cast<float>(std::exp(-i / 30.0) * std::cos(0.33 * i));
    }

    static juce::AudioBuffer<float> clicksOnBeats(const Song& song, double seconds)
    {
        juce::AudioBuffer<float> audio(2, static_cast<int>(seconds * kRate));
        audio.clear();
        for (const auto& beat : song.beats)
            for (int i = 0; i < kClickFrames; ++i)
                if (const auto at = juce::roundToInt(beat.timeSec * kRate) + i; at < audio.getNumSamples())
                    for (int channel = 0; channel < 2; ++channel)
                        audio.addSample(channel, at, clickSample(i));
        return audio;
    }

    static juce::File writeWav(const juce::AudioBuffer<float>& audio, double rate = kRate)
    {
        const auto file = juce::File::createTempFile(".wav");
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
        const auto writer = juce::WavAudioFormat().createWriterFor(
            stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(audio.getNumChannels())
                        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
        return file;
    }

    // The engine decodes in the background; tests need all of it.
    static void loadBacking(TransportEngine& engine, const juce::AudioBuffer<float>& audio, double rate = kRate)
    {
        const auto file = writeWav(audio, rate);
        engine.loadBackingFile(file.getFullPathName().toStdString());
        juce::Thread::sleep(150);
        file.deleteFile();
    }

    static juce::AudioBuffer<float> noise(double seconds)
    {
        juce::Random random(5);
        juce::AudioBuffer<float> audio(2, static_cast<int>(seconds * kRate));
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < audio.getNumSamples(); ++i)
                audio.setSample(channel, i, random.nextFloat() * 0.8f - 0.4f);
        return audio;
    }

    static int latency() { return static_cast<int>(kRate * 0.001); } // of the limiter

    void testTransparency()
    {
        beginTest("rate 1 passes the backing track through bit for bit");
        const auto source = noise(3.0);
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 1)));
        loadBacking(engine, source);
        engine.setOutputGain(1.0f);
        render(engine, 0.1);
        engine.play();
        const auto out = render(engine, 2.0);
        auto different = 0;
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i + latency() < out.getNumSamples(); ++i)
                different += out.getSample(channel, i + latency()) != source.getSample(channel, i);
        expectEquals(different, 0);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.0, 1.0e-9);
    }

    // Where the click pattern best fits around an expected frame.
    static double clickError(const juce::AudioBuffer<float>& audio, double expectedFrame)
    {
        const auto* samples = audio.getReadPointer(0);
        const auto centre = static_cast<int>(expectedFrame);
        auto best = 0.0, bestAt = 0.0;
        for (int at = juce::jmax(0, centre - 480); at < centre + 480 && at + kClickFrames < audio.getNumSamples(); ++at)
        {
            auto sum = 0.0;
            for (int i = 0; i < kClickFrames; ++i)
                sum += samples[at + i] * clickSample(i);
            if (std::abs(sum) > best)
            {
                best = std::abs(sum);
                bestAt = at;
            }
        }
        return (bestAt - expectedFrame) / kRate * 1000.0;
    }

    void testAlignment()
    {
        beginTest("click, synth and backing meet within a millisecond at every rate");
        auto song = emptySong(120.0, 8);
        std::vector<Note> plucks;
        for (const auto& beat : song.beats)
            plucks.push_back(note(beat.timeSec, 0.12, 2, 5, 0u | Technique::palmMute));
        song.tracks.push_back(guitarTrack(plucks));
        const auto backing = clicksOnBeats(song, 16.0);

        for (const auto rate : { 0.5, 0.75, 1.0, 1.5, 0.35, 2.0 })
        {
            const auto start = 1.25; // half way between two beats
            const auto run = [&](ChannelId heard)
            {
                TransportEngine engine(TransportEngine::Output::manual);
                engine.setSong(share(song));
                loadBacking(engine, backing);
                engine.setOutputGain(1.0f);
                engine.setMetronomeEnabled(true);
                solo(engine, heard, 1);
                engine.setPlaybackRate(rate);
                engine.seek(start);
                render(engine, 0.1);
                engine.play();
                return render(engine, 4.0);
            };
            const auto expected = [&](std::size_t n) { return (1.5 + 0.5 * n - start) / rate * kRate + latency(); };
            const auto check = [&](const std::vector<int>& found, const juce::String& what)
            {
                const auto count = static_cast<std::size_t>((4.0 * rate + start - 1.5) / 0.5);
                expect(found.size() >= count, what + " missed beats at rate " + juce::String(rate));
                for (std::size_t n = 0; n < juce::jmin(count, found.size()); ++n)
                    expectWithinAbsoluteError((found[n] - expected(n)) / kRate * 1000.0, 0.0, 0.25,
                                              what + " at rate " + juce::String(rate));
            };
            check(onsets(run(ChannelId::metronome), 0.05f, 4000), "click");
            check(onsets(run(ChannelId::track(0)), 0.004f, 4000), "synth");

            const auto stretched = run(ChannelId::backing);
            for (std::size_t n = 0; expected(n) + 2000 < stretched.getNumSamples(); ++n)
                expectWithinAbsoluteError(clickError(stretched, expected(n)), 0.0, 1.0,
                                          "backing at rate " + juce::String(rate));
        }

        beginTest("a backing file at another sample rate stays aligned");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 8)));
        juce::AudioBuffer<float> tone(1, 44100 * 4);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample(0, i, static_cast<float>(0.5 * std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / 44100.0)));
        loadBacking(engine, tone, 44100.0);
        engine.setOutputGain(1.0f);
        engine.play();
        const auto out = render(engine, 2.0);
        auto worst = 0.0;
        for (int i = 4800; i < 90000; ++i)
            worst = juce::jmax(worst, std::abs(out.getSample(1, i + latency())
                                               - 0.5 * std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / kRate)));
        expect(worst < 1.0e-4, "resampling error " + juce::String(worst));
    }

    void testLoop()
    {
        beginTest("a loop turns on the exact sample and does not click");
        const auto source = noise(4.0);
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 2)));
        loadBacking(engine, source);
        engine.setOutputGain(1.0f);
        engine.setLoopRegion(1.0, 1.75, true);
        engine.seek(1.0);
        engine.play();
        const auto out = render(engine, 5.0);
        const auto length = static_cast<int>(0.75 * kRate);
        const auto fade = static_cast<int>(0.007 * kRate);
        auto different = 0;
        for (int i = fade; i + latency() < out.getNumSamples(); ++i)
            if (i % length < length - fade)
                different += out.getSample(0, i + latency()) != source.getSample(0, static_cast<int>(kRate) + i % length);
        expectEquals(different, 0);

        beginTest("a tone that fits the loop runs through the turn unbroken");
        for (const auto rate : { 1.0, 0.75 })
        {
            juce::AudioBuffer<float> tone(2, static_cast<int>(4 * kRate));
            for (int i = 0; i < tone.getNumSamples(); ++i)
                for (int channel = 0; channel < 2; ++channel)
                    tone.setSample(channel, i, static_cast<float>(0.4 * std::sin(juce::MathConstants<double>::twoPi * 220.0 * i / kRate)));
            TransportEngine smooth(TransportEngine::Output::manual);
            smooth.setSong(share(emptySong(120.0, 2)));
            loadBacking(smooth, tone);
            smooth.setOutputGain(1.0f);
            smooth.setPlaybackRate(rate);
            smooth.setLoopRegion(1.0, 2.0, true);
            smooth.seek(1.0);
            smooth.play();
            const auto heard = render(smooth, 6.0);
            auto steepest = 0.0f, quietest = 1.0f;
            for (int i = 9600; i + 480 < heard.getNumSamples(); i += 240)
                quietest = juce::jmin(quietest, heard.getMagnitude(0, i, 480));
            for (int i = 9600; i < heard.getNumSamples(); ++i)
                steepest = juce::jmax(steepest, std::abs(heard.getSample(0, i) - heard.getSample(0, i - 1)));
            expect(steepest < 0.4f * 0.0288f * 1.35f, "step of " + juce::String(steepest) + " at rate " + juce::String(rate));
            expect(quietest > 0.3f, "dip to " + juce::String(quietest) + " at rate " + juce::String(rate));
        }

        beginTest("click and synth stay on the beat after many rounds at a slow rate");
        auto song = emptySong(100.0, 8);
        song.tracks.push_back(guitarTrack({ note(1.2, 0.3, 1, 3), note(3.0, 0.3, 1, 5), note(3.6, 0.3, 1, 7) }));
        TransportEngine rounds(TransportEngine::Output::manual);
        rounds.setSong(share(song));
        rounds.setOutputGain(1.0f);
        rounds.setMetronomeEnabled(true);
        rounds.setPlaybackRate(0.75);
        rounds.setLoopRegion(1.2, 3.6, true); // four beats; the note at 3.6 belongs to the next bar
        rounds.seek(1.2);
        solo(rounds, ChannelId::metronome, 1);
        render(rounds, 0.1);
        rounds.play();
        const auto beats = onsets(render(rounds, 20.0), 0.05f, 4000);
        expectEquals(static_cast<int>(beats.size()), 25);
        for (std::size_t n = 0; n < beats.size(); ++n)
            expectWithinAbsoluteError((beats[n] - latency()) / kRate, 0.8 * static_cast<double>(n), 0.0003);

        rounds.stop();
        rounds.seek(1.2);
        solo(rounds, ChannelId::track(0), 1);
        render(rounds, 0.2);
        rounds.play();
        const auto notes = onsets(render(rounds, 9.0), 0.01f, 9600);
        expectEquals(static_cast<int>(notes.size()), 6);
        for (std::size_t n = 0; n < notes.size(); ++n)
            expectWithinAbsoluteError((notes[n] - latency()) / kRate, 3.2 * static_cast<double>(n / 2) + (n % 2) * 2.4, 0.0005);
    }

    void testLoopEdits()
    {
        beginTest("switching a loop on behind the playhead jumps in; seeking past it plays on");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 10)));
        engine.seek(8.0);
        engine.play();
        render(engine, 0.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 8.5, 1.0e-6);
        engine.setLoopRegion(2.0, 4.0, true);
        render(engine, 0.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.5, 0.001);
        engine.seek(10.0);
        expectWithinAbsoluteError(engine.getPositionSec(), 10.0, 1.0e-9);
        render(engine, 1.0);
        expectWithinAbsoluteError(engine.getPositionSec(), 11.0, 1.0e-6);
        engine.pause();
        render(engine, 0.1);
        engine.play();
        render(engine, 0.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.5, 0.001);
        engine.seek(1.0); // before the loop: plays into it
        render(engine, 3.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.5, 0.001);
        engine.setLoopRegion(2.0, 3.0, true);
        render(engine, 1.0);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.5, 0.001);
        engine.clearLoop();
        render(engine, 1.0);
        expectWithinAbsoluteError(engine.getPositionSec(), 3.5, 0.001);
    }

    void testTrainer()
    {
        beginTest("the trainer speeds up every other round and stops at the target");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 10)));
        engine.setPlaybackRate(0.9);
        SpeedTrainer trainer;
        trainer.enabled = true;
        trainer.startRate = 0.5;
        trainer.targetRate = 0.8;
        trainer.step = 0.2;
        trainer.repeatsPerStep = 2;
        engine.setSpeedTrainer(trainer);
        expectEquals(engine.getPlaybackRate(), 0.9); // no loop yet
        engine.setLoopRegion(1.0, 2.0, true);
        expectEquals(engine.getPlaybackRate(), 0.5);
        engine.seek(1.0);
        engine.play();
        std::vector<double> rates;
        render(engine, 14.0, [&](double)
        {
            if (rates.empty() || rates.back() != engine.getPlaybackRate())
                rates.push_back(engine.getPlaybackRate());
        });
        expect(rates.size() == 3, "saw " + juce::String(static_cast<int>(rates.size())) + " rates");
        expectWithinAbsoluteError(rates[1], 0.7, 1.0e-9);
        expectWithinAbsoluteError(rates[2], 0.8, 1.0e-9);
        // Two rounds of 2 s, two of 1/0.7 s, then 1/0.8 s each.
        const auto expected = 1.0 + std::fmod((14.0 - 4.0 - 2.0 / 0.7) * 0.8, 1.0);
        expectWithinAbsoluteError(engine.getPositionSec(), expected, 0.001);

        engine.setLoopRegion(1.0, 2.5, true); // moving an edge keeps the speed reached
        render(engine, 0.1);
        expectWithinAbsoluteError(engine.getPlaybackRate(), 0.8, 1.0e-9);
        engine.stop();
        expectEquals(engine.getPlaybackRate(), 0.5);
        engine.clearLoop();
        expectEquals(engine.getPlaybackRate(), 0.9);
        render(engine, 0.1);
        expectEquals(engine.getPlaybackRate(), 0.9);
    }

    void testTempoChanges()
    {
        beginTest("the click follows tempo and metre changes and accents the downbeat");
        Song song;
        song.tempoMap = { { 0.0, 100.0 }, { 2.4, 150.0 } };
        song.timeSignatures = { { 0.0, 4, 4 }, { 2.4, 3, 4 } };
        std::vector<double> times;
        for (int beat = 0; beat < 4; ++beat)
            song.beats.push_back({ beat * 0.6, 0, beat });
        for (int beat = 0; beat < 9; ++beat)
            song.beats.push_back({ 2.4 + beat * 0.4, 1 + beat / 3, beat % 3 });
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(song));
        engine.setOutputGain(1.0f);
        engine.setMetronomeEnabled(true);
        engine.setPlaybackRate(0.8);
        render(engine, 0.1);
        engine.play();
        const auto audio = render(engine, 7.4);
        const auto found = onsets(audio, 0.05f, 4000);
        expectEquals(static_cast<int>(found.size()), 13);
        for (std::size_t i = 0; i < juce::jmin(found.size(), song.beats.size()); ++i)
        {
            expectWithinAbsoluteError((found[i] - latency()) / kRate, song.beats[i].timeSec / 0.8, 0.0003);
            const auto loud = std::abs(audio.getSample(0, found[i])) > 0.45f;
            expect(loud == (song.beats[i].beatInMeasure == 0), "accent of click " + juce::String(static_cast<int>(i)));
        }
    }

    void testCountIn()
    {
        beginTest("the count-in leads into the start at the local tempo and rate");
        auto song = emptySong(120.0, 8);
        song.tracks.push_back(guitarTrack({ note(5.0, 0.5, 0, 0) }));
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(song));
        engine.setOutputGain(1.0f);
        engine.setCountInMeasures(2);
        engine.setPlaybackRate(0.5);
        engine.seek(5.0); // third beat of a bar
        render(engine, 0.1);
        engine.play();

        std::vector<int> remaining;
        const auto audio = render(engine, 9.0, [&](double)
        {
            const auto beats = engine.getCountInBeatsRemaining();
            if (remaining.empty() || remaining.back() != beats)
                remaining.push_back(beats);
            if (beats > 0)
                expectWithinAbsoluteError(engine.getPositionSec(), 5.0, 1.0e-9);
        });
        const auto found = onsets(audio, 0.008f, 9600);
        expectEquals(static_cast<int>(found.size()), 9); // eight clicks and the note
        for (std::size_t i = 0; i < found.size(); ++i)
            expectWithinAbsoluteError((found[i] - latency()) / kRate, static_cast<double>(i), 0.0005);
        for (std::size_t i = 0; i < 8 && i < found.size(); ++i)
            expect((std::abs(audio.getSample(0, found[i])) > 0.45f) == (i % 4 == 2), "3 4 1 2, accent on 1");
        expect(remaining == std::vector<int>({ 0, 8, 7, 6, 5, 4, 3, 2, 1, 0 }));
        expectWithinAbsoluteError(engine.getPositionSec(), 5.5, 0.001);

        beginTest("counting in again on every round of a loop");
        engine.stop();
        engine.setPlaybackRate(1.0);
        engine.setCountInMeasures(1);
        engine.setCountInOnLoop(true);
        engine.setLoopRegion(2.0, 4.0, true);
        engine.seek(2.0);
        render(engine, 0.1);
        engine.play();
        render(engine, 2.0 + 2.0 + 1.0); // count, round, half way through the next count
        expectEquals(engine.getCountInBeatsRemaining(), 2);
        render(engine, 1.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.5, 0.001);
    }

    void testPitchUnderStretch()
    {
        beginTest("slowing down keeps the pitch, down to the low strings of a bass");
        std::vector<double> partials;
        juce::AudioBuffer<float> chord(1, static_cast<int>(8 * kRate));
        chord.clear();
        for (const auto key : { 28, 40, 47, 52, 56, 64 }) // E major over a bass E
            for (int k = 1; k <= 4; ++k)
            {
                const auto hz = midiHz(key) * k;
                if (std::none_of(partials.begin(), partials.end(), [hz](double other) { return std::abs(hz - other) < 12.0; }))
                {
                    partials.push_back(hz);
                    for (int i = 0; i < chord.getNumSamples(); ++i)
                        chord.addSample(0, i, 0.05f / static_cast<float>(k)
                                                  * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * i / kRate + key * k)));
                }
            }
        for (const auto rate : { 0.5, 0.75, 0.9, 1.25 })
        {
            TransportEngine engine(TransportEngine::Output::manual);
            engine.setSong(share(emptySong(120.0, 1)));
            loadBacking(engine, chord);
            engine.setOutputGain(1.0f);
            engine.setPlaybackRate(rate);
            engine.play();
            const auto out = render(engine, 4.0);
            for (const auto hz : partials)
                if (hz < 700.0)
                    expectWithinAbsoluteError(cents(pitchNear(out.getReadPointer(0, 48000), 96000, hz), hz), 0.0, 3.0,
                                              juce::String(hz) + " Hz at rate " + juce::String(rate));
        }
    }

    void testEnd()
    {
        beginTest("playback stops at the end and starts over from the beginning");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(emptySong(120.0, 1)));
        expectWithinAbsoluteError(engine.getDurationSec(), 2.0, 1.0e-9);
        engine.seek(1.5);
        engine.play();
        expect(engine.isPlaying());
        render(engine, 1.0);
        expect(!engine.isPlaying());
        expectWithinAbsoluteError(engine.getPositionSec(), 2.0, 1.0e-6);
        engine.togglePlayPause();
        expect(engine.isPlaying());
        render(engine, 0.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 0.5, 1.0e-6);
        engine.pause();
        engine.seek(1.0);
        expect(!engine.isPlaying());
        expectWithinAbsoluteError(engine.getPositionSec(), 1.0, 1.0e-9);
        render(engine, 0.5);
        expectWithinAbsoluteError(engine.getPositionSec(), 1.0, 1.0e-9);
    }

    void testSongSwap()
    {
        beginTest("setting an edited song many times a second is inaudible");
        auto song = emptySong(120.0, 4);
        std::vector<Note> notes;
        for (int i = 0; i < 32; ++i)
            notes.push_back(note(i * 0.25, 0.24, i % 6, 3 + i % 5));
        song.tracks.push_back(guitarTrack(notes));
        song.tracks.push_back(guitarTrack(notes, 48));
        const auto shared = share(song);
        const auto run = [&](bool edited)
        {
            TransportEngine engine(TransportEngine::Output::manual);
            engine.setSong(shared);
            engine.setMetronomeEnabled(true);
            engine.setLoopRegion(1.0, 3.0, true);
            ChannelState quiet;
            quiet.gain = 0.7f;
            engine.setChannel(ChannelId::track(0), quiet);
            engine.play();
            auto audio = render(engine, 6.0, [&](double) { if (edited) engine.setSong(share(*shared)); });
            expect(engine.getLoopRegion().enabled);
            expectEquals(engine.getChannel(ChannelId::track(0)).gain, 0.7f);
            return audio;
        };
        const auto plain = run(false), edited = run(true);
        auto worst = 0.0f;
        for (int i = 0; i < plain.getNumSamples(); ++i)
            worst = juce::jmax(worst, std::abs(plain.getSample(0, i) - edited.getSample(0, i)));
        expectEquals(worst, 0.0f);

        beginTest("a new instrument or an added track leaves the other tracks ringing undisturbed");
        const auto firstTrackOnly = [&](bool changed)
        {
            TransportEngine engine(TransportEngine::Output::manual);
            engine.setSong(shared);
            ChannelState silent;
            silent.muted = true;
            engine.setChannel(ChannelId::track(1), silent);
            engine.setChannel(ChannelId::track(2), silent);
            engine.play();
            return render(engine, 4.0, [&, n = 0](double) mutable
            {
                if (!changed || ++n % 9 != 0)
                    return;
                auto other = *shared;
                other.tracks[1].midiProgram = n % 128;
                if (n % 2 == 0)
                    other.tracks.push_back(other.tracks[0]);
                engine.setSong(share(std::move(other)));
            });
        };
        const auto alone = firstTrackOnly(false), beside = firstTrackOnly(true);
        worst = 0.0f;
        for (int i = 0; i < alone.getNumSamples(); ++i)
            worst = juce::jmax(worst, std::abs(alone.getSample(0, i) - beside.getSample(0, i)));
        expectEquals(worst, 0.0f);

        beginTest("a different song can arrive mid-play");
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(shared);
        engine.play();
        const auto audio = render(engine, 4.0, [&, n = 0](double) mutable
        {
            auto other = emptySong(90.0 + n % 7, 4);
            for (int t = 0; t < n % 5; ++t)
                other.tracks.push_back(guitarTrack(notes, (n * 13 + t * 29) % 128));
            if (++n % 3 == 0)
                engine.setSong(share(std::move(other)));
        });
        expect(std::isfinite(audio.getMagnitude(0, audio.getNumSamples())));
        expectWithinAbsoluteError(engine.getPositionSec(), 4.0, 0.001);
    }

    void testRateChange()
    {
        beginTest("changing the rate or the device sample rate keeps the place");
        auto song = emptySong(120.0, 20);
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(share(song));
        loadBacking(engine, clicksOnBeats(song, 40.0));
        engine.setOutputGain(1.0f);
        engine.play();
        render(engine, 1.0);
        engine.setPlaybackRate(0.5);
        expectEquals(engine.getPlaybackRate(), 0.5);
        const auto slow = render(engine, 4.0); // 1 s to 3 s of the song
        expectWithinAbsoluteError(engine.getPositionSec(), 3.0, 0.001);
        for (int beat = 1; beat < 4; ++beat)
            expectWithinAbsoluteError(clickError(slow, beat * kRate + latency()), 0.0, 1.0);
        engine.changeManualRate(44100.0);
        expect(engine.isPlaying());
        expectWithinAbsoluteError(engine.getPositionSec(), 3.0, 0.001);
        render(engine, 1.0);
        expectWithinAbsoluteError(engine.getPositionSec(), 3.5, 0.001);
        expectEquals(engine.getPlaybackRate(), 0.5);
        engine.setPlaybackRate(5.0);
        expectEquals(engine.getPlaybackRate(), 2.0);
    }

    void testNoAllocations()
    {
        beginTest("nothing on the audio path touches the heap");
        auto song = emptySong(140.0, 16);
        for (const auto program : { 27, 30, 33, 0, 48, 73 })
        {
            std::vector<Note> notes;
            for (int i = 0; i < 100; ++i)
                notes.push_back(note(i * 0.107, 0.3, i % 6, i % 12, 1u << (i % 25)));
            song.tracks.push_back(guitarTrack(notes, program));
        }
        song.tracks.push_back(song.tracks.front());
        song.tracks.back().percussion = true;
        for (auto& n : song.tracks.back().notes)
            n.fret = 35 + n.fret;

        // Straight at the core, so that only what runs on the audio thread is counted.
        const SongPlan plans[] { buildSongPlan(song), buildSongPlan(song) };
        ScoreSynth synths[] { { plans[0], kRate, nullptr }, { plans[0], kRate, makeSineFont() } };
        const BackingReader reader(BackingTrack::fromBuffer(noise(11.0), 44100.0), kRate);
        RecordingSettings settings;
        settings.file = juce::File::createTempFile(".wav");
        settings.sources = ~0u;
        juce::String error;
        Recording recording(settings, createAudioFileWriter(settings.file, kRate, error), 480);

        const auto core = std::make_unique<EngineCore>();
        core->prepare(kRate, 0.01, true);
        EngineControl control;
        control.playing = control.metronome = control.monitoring = control.countInOnLoop = true;
        control.playSerial = 1;
        control.countInMeasures = 1;
        control.trainer.enabled = true;
        control.loop = { 1.0, 2.0, true };
        control.durationSec = 11.0;
        control.eq.gainDb.fill(3.0f);
        control.backing = &reader;
        control.recording = &recording;

        juce::AudioBuffer<float> block(2, 512);
        allocations = 0;
        for (int i = 0; i < 1500; ++i)
        {
            control.plan = &plans[i / 70 % 2];
            control.synth = &synths[i / 400 % 2];
            control.strips[ChannelId::firstTrack + i / 30 % 7].muted = i % 60 < 30;
            control.countInOnLoop = i < 700;
            control.loop.enabled = i < 1100;
            if (i % 50 == 20)
            {
                control.seekSec = i % 100 * 0.05;
                ++control.seekSerial;
            }
            ++control.serial;
            core->send(control);

            const juce::ScopedNoDenormals noDenormals;
            countAllocations = true;
            core->process(block.getReadPointer(0), nullptr, block.getArrayOfWritePointers(), 2, 512, i * 512 / kRate);
            countAllocations = false;
        }
        expectEquals(allocations, 0);
        recording.finish();
        settings.file.deleteFile();
    }

    void testPlayhead()
    {
        beginTest("the playhead runs smoothly from jittery callbacks and shows what is heard");
        PlayheadClock clock;
        const auto latencySec = 0.030;
        clock.prepare(kRate, latencySec, true);
        clock.beginStretch(10.0, 0.5 / kRate, 0.5, true); // half speed from 10 s
        juce::Random random(3);
        auto previous = 0.0, worst = 0.0;
        auto backwards = 0;
        const auto trueRate = kRate * 1.0002; // sound cards never agree with the computer's clock
        for (int block = 0; block < 1500; ++block)
        {
            const auto blockTime = 100.0 + block * 480 / trueRate;
            clock.advance(480);
            if (block == 1000)
                clock.beginStretch(4.0, 0.5 / kRate, 0.5, false); // the loop turns
            clock.publish(blockTime + random.nextDouble() * 0.004, 480);
            for (int frame = 0; frame < 4; ++frame)
            {
                const auto now = blockTime + 0.004 + frame * 0.0015;
                const auto shown = clock.read(now).songSec;
                const auto heard = juce::jmax(0.0, (now - 100.0 - latencySec) * trueRate / kRate - 0.002);
                const auto turn = 1001 * 480 / kRate;
                const auto expected = heard < turn ? 10.0 + heard * 0.5 : 4.0 + (heard - turn) * 0.5;
                if (block > 300 && std::abs(heard - turn) > 0.004)
                    worst = juce::jmax(worst, std::abs(shown - expected));
                if (shown < previous && block != 1003 && block != 1004)
                    ++backwards;
                previous = shown;
            }
        }
        expectEquals(backwards, 0);
        expect(worst < 0.0006, "playhead off by " + juce::String(worst * 1000.0) + " ms of song");

        clock.beginStretch(50.0, 0.5 / kRate, 0.5, true); // a seek shows at once, before it is heard
        clock.advance(480);
        clock.publish(100.0 + 1500 * 480 / trueRate, 480);
        expectWithinAbsoluteError(clock.read(100.0 + 1500 * 480 / trueRate + 0.005).songSec, 50.0, 1.0e-9);
    }

    void testSilentDevice()
    {
        beginTest("without a sound card a stand-in keeps time");
        std::atomic<int> frames { 0 };
        SilentDevice device([&](float* const*, int, int count, double) { frames += count; });
        device.start(kRate);
        juce::Thread::sleep(500);
        device.stop();
        expectWithinAbsoluteError(frames.load() / kRate, 0.5, 0.05);
    }
};

static AudioTransportTests audioTransportTests;

} // namespace toanjam
