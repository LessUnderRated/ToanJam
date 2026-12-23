#include <JuceHeader.h>

#include <tuple>

#include "AudioTestTools.h"
#include "score/Score.h"

namespace toanjam
{

using namespace audiotest;

class AudioSynthTests final : public juce::UnitTest
{
public:
    AudioSynthTests() : juce::UnitTest("Score synth", "audio") {}

    void runTest() override
    {
        testPitch();
        testBendsAndSlides();
        testVibrato();
        testHarmonics();
        testMuting();
        testUnpickedNotes();
        testRinging();
        testRepeatedPicking();
        testHeldNotes();
        testEveryInstrument();
        testDrums();
        testSoundFont();
    }

private:
    static juce::AudioBuffer<float> play(const Track& track, double seconds, double from = 0.0,
                                         std::shared_ptr<const SoundFont> font = nullptr)
    {
        auto song = emptySong(120.0, 8);
        song.tracks.push_back(track);
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSoundFont(std::move(font));
        engine.setSong(share(std::move(song)));
        engine.setOutputGain(1.0f);
        engine.seek(from);
        engine.play();
        return render(engine, seconds);
    }

    static float level(const juce::AudioBuffer<float>& audio, double fromSec, double toSec)
    {
        const auto start = static_cast<int>(fromSec * kRate);
        return audio.getRMSLevel(0, start, static_cast<int>(toSec * kRate) - start);
    }

    static double pitchOf(const juce::AudioBuffer<float>& audio, double fromSec, double lengthSec, double expectedHz)
    {
        return pitchNear(audio.getReadPointer(0, static_cast<int>(fromSec * kRate)), static_cast<int>(lengthSec * kRate), expectedHz);
    }

    void expectPitch(const juce::AudioBuffer<float>& audio, double fromSec, double lengthSec, double key, const juce::String& what,
                     double tolerance = 3.0)
    {
        const auto hz = midiHz(key);
        expectWithinAbsoluteError(cents(pitchOf(audio, fromSec, lengthSec, hz), hz), 0.0, tolerance, what);
    }

    void testPitch()
    {
        beginTest("notes are in tune from a low B to the 24th fret, with tuning and capo");
        const std::vector<int> bass { 23, 28, 33, 38, 43 }, sevenString { 35, 40, 45, 50, 55, 59, 64 };
        for (const auto& [tuning, program] : { std::pair { bass, 33 }, std::pair { sevenString, 27 }, std::pair { sevenString, 25 },
                                               std::pair { sevenString, 30 }, std::pair { sevenString, 0 } })
            for (int string = 0; string < static_cast<int>(tuning.size()); string += 2)
                for (const auto fret : { 0, 7, 24 })
                {
                    auto track = guitarTrack({ note(0.0, 1.5, string, fret) }, program);
                    track.tuningMidi = tuning;
                    track.capo = fret == 7 ? 2 : 0;
                    const auto key = tuning[static_cast<std::size_t>(string)] + fret + track.capo;
                    expectPitch(play(track, 1.4), 0.15, 1.0, key,
                                "program " + juce::String(program) + " string " + juce::String(string) + " fret " + juce::String(fret),
                                program == 30 ? 6.0 : 3.0); // clipping bends the lowest partials of a stiff string a little
                }
        for (const auto program : { 4, 16, 40, 48, 56, 65, 73, 80, 88 })
            expectPitch(play(guitarTrack({ note(0.0, 2.0, 2, 7) }, program), 1.9), 0.6, 1.0, 57, "program " + juce::String(program), 16.0); // some are choruses of detuned voices
    }

    void testBendsAndSlides()
    {
        beginTest("bends and slides arrive where they are written");
        auto bend = note(0.0, 2.0, 3, 7, 0u | Technique::bend);
        bend.maxBend = 2.0f;
        bend.bends = { { 0.4, 0.0f }, { 0.6, 2.0f }, { 1.3, 2.0f }, { 1.5, 1.0f } };
        const auto bent = play(guitarTrack({ bend }), 2.0);
        expectPitch(bent, 0.1, 0.3, 62, "before the bend");
        expectPitch(bent, 0.65, 0.6, 64, "at the top");
        expectPitch(bent, 1.55, 0.4, 63, "after the partial release");

        auto preBend = note(0.0, 1.0, 3, 7, 0u | Technique::bend);
        preBend.bends = { { 0.0, 1.0f }, { 0.5, 0.0f } };
        expectPitch(play(guitarTrack({ preBend }), 1.0), 0.55, 0.4, 62, "released pre-bend");

        auto slide = note(0.0, 1.0, 2, 5, 0u | Technique::slide | Technique::linkNext);
        slide.slideTo = 9;
        const auto slid = play(guitarTrack({ slide, note(1.0, 1.0, 2, 9) }), 2.0);
        expectPitch(slid, 0.1, 0.5, 55, "before the slide");
        expectPitch(slid, 1.05, 0.8, 59, "after the slide");

        auto dive = note(0.0, 0.8, 2, 12, Technique::slide | Technique::unpitchedSlide);
        dive.slideUnpitchTo = 3;
        const auto dived = play(guitarTrack({ dive }), 1.0);
        expect(level(dived, 0.78, 0.83) < 0.3f * level(dived, 0.05, 0.3), "an unpitched slide fades out");
    }

    void testVibrato()
    {
        beginTest("vibrato moves the pitch evenly around the note");
        const auto audio = play(guitarTrack({ note(0.0, 2.0, 3, 9, 0u | Technique::vibrato) }), 2.0);
        auto lowest = 1000.0, highest = -1000.0;
        for (auto at = 0.5; at < 1.5; at += 0.02)
        {
            const auto off = cents(pitchOf(audio, at, 0.05, midiHz(64)), midiHz(64));
            lowest = juce::jmin(lowest, off);
            highest = juce::jmax(highest, off);
        }
        expect(highest - lowest > 20.0 && highest - lowest < 70.0, "range of " + juce::String(highest - lowest) + " cents");
        expectWithinAbsoluteError(highest + lowest, 0.0, 12.0);
    }

    void testHarmonics()
    {
        beginTest("harmonics sound the partial and not the fundamental");
        for (const auto& [fret, partial] : { std::pair { 12, 2 }, std::pair { 7, 3 }, std::pair { 5, 4 } })
        {
            const auto audio = play(guitarTrack({ note(0.0, 1.5, 0, fret, 0u | Technique::harmonic) }), 1.2);
            const auto* samples = audio.getReadPointer(0, 9600);
            expect(strengthAt(samples, 38400, midiHz(40) * partial) > 20.0 * strengthAt(samples, 38400, midiHz(40)),
                   "fret " + juce::String(fret));
        }
        const auto pinched = play(guitarTrack({ note(0.0, 1.5, 2, 5, Technique::harmonic | Technique::pinchHarmonic) }, 30), 1.2);
        const auto* samples = pinched.getReadPointer(0, 9600);
        expect(strengthAt(samples, 38400, midiHz(55) * 4) > 2.0 * strengthAt(samples, 38400, midiHz(55)), "pinched");
    }

    void testMuting()
    {
        beginTest("palm mutes die quickly and dead notes at once");
        const auto open = play(guitarTrack({ note(0.0, 1.0, 0, 3) }), 1.0);
        const auto palm = play(guitarTrack({ note(0.0, 1.0, 0, 3, 0u | Technique::palmMute) }), 1.0);
        const auto dead = play(guitarTrack({ note(0.0, 1.0, 0, 3, 0u | Technique::mute) }), 1.0);
        const auto drop = [](const juce::AudioBuffer<float>& audio)
        {
            return juce::Decibels::gainToDecibels(level(audio, 0.2, 0.25) / level(audio, 0.0, 0.05), -200.0f);
        };
        expect(drop(open) > -6.0f, juce::String(drop(open)));
        expect(drop(palm) < -12.0f && drop(palm) > -40.0f, juce::String(drop(palm)));
        expect(drop(dead) < -30.0f, juce::String(drop(dead)));
        expect(level(dead, 0.0, 0.03) > 0.1f * level(open, 0.0, 0.03), "a dead note is still a thud");
    }

    // Broadband energy a new pick stroke adds: how rough the samples right after a moment are.
    static double attackAt(const juce::AudioBuffer<float>& audio, double timeSec)
    {
        const auto roughness = [&](double from, double to)
        {
            auto sum = 0.0;
            const auto* samples = audio.getReadPointer(0);
            for (int i = static_cast<int>(from * kRate); i < static_cast<int>(to * kRate); ++i)
            {
                const auto edge = samples[i + 2] - 2.0f * samples[i + 1] + samples[i];
                sum += edge * edge;
            }
            return sum;
        };
        return roughness(timeSec, timeSec + 0.03) / roughness(timeSec - 0.05, timeSec - 0.02);
    }

    void testUnpickedNotes()
    {
        beginTest("hammer-ons, pull-offs and linked notes change pitch without a new pick");
        const auto second = [](std::uint32_t firstTechniques, std::uint32_t techniques, int fret)
        {
            return play(guitarTrack({ note(0.0, 0.5, 3, 5, firstTechniques), note(0.5, 0.5, 3, fret, techniques) }), 1.0);
        };
        const auto picked = second(0, 0, 7);
        const auto hammered = second(0, 0u | Technique::hammerOn, 7);
        const auto pulled = second(0, 0u | Technique::pullOff, 3);
        const auto tied = second(0u | Technique::linkNext, 0, 5);
        const auto latency = 0.001;
        expect(attackAt(hammered, 0.5 + latency) < 0.4 * attackAt(picked, 0.5 + latency));
        expect(attackAt(pulled, 0.5 + latency) < 0.4 * attackAt(picked, 0.5 + latency));
        expect(attackAt(tied, 0.5 + latency) < 1.2, juce::String(attackAt(tied, 0.5 + latency)));
        expectPitch(hammered, 0.56, 0.4, 62, "hammered");
        expectPitch(pulled, 0.56, 0.4, 58, "pulled");
        expect(level(hammered, 0.6, 0.9) > 0.4f * level(picked, 0.6, 0.9), "it keeps ringing");
    }

    void testRinging()
    {
        beginTest("let ring holds a broken chord together; plain notes stop");
        const auto broken = [](std::uint32_t techniques)
        {
            auto score = makeEmptyScore(1);
            auto& beats = score.tracks[0].measures[0].voices[0].beats;
            beats.clear();
            for (const auto& [denominator, string, fret] : { std::tuple { 8, 1, 3 }, std::tuple { 8, 2, 2 }, std::tuple { 2, 3, 0 } })
            {
                Beat beat;
                beat.duration.denominator = denominator;
                beat.notes.resize(1);
                beat.notes[0].stringIndex = string;
                beat.notes[0].fret = fret;
                beat.notes[0].techniques = techniques;
                beats.push_back(beat);
            }
            return play(compileScore(score).song.tracks[0], 1.5);
        };
        const auto strengthOfFirst = [](const juce::AudioBuffer<float>& audio)
        {
            return strengthAt(audio.getReadPointer(0, 38400), 24000, midiHz(48));
        };
        expect(strengthOfFirst(broken(0u | Technique::letRing)) > 20.0 * strengthOfFirst(broken(0)));

        beginTest("notes without a written length still ring naturally");
        const auto stub = play(guitarTrack({ note(0.0, 0.08, 3, 5) }), 0.6);
        expect(level(stub, 0.2, 0.25) > 0.3f * level(stub, 0.02, 0.07));
        const auto staccato = play(guitarTrack({ note(0.0, 0.08, 3, 5, 0u | Technique::staccato) }), 0.6);
        expect(level(staccato, 0.2, 0.25) < 0.05f * level(staccato, 0.0, 0.05));
    }

    void testRepeatedPicking()
    {
        beginTest("tremolo picking strikes evenly in time with the song");
        const auto audio = play(guitarTrack({ note(0.0, 1.0, 2, 5, Technique::tremoloPicking | Technique::palmMute) }), 1.0);
        auto strokes = 0;
        for (int n = 1; n < 16; ++n) // 32nds at 120 bpm
            strokes += attackAt(audio, n / 16.0 + 0.001) > 3.0;
        expect(strokes >= 13, juce::String(strokes) + " of 15 strokes");
    }

    void testHeldNotes()
    {
        beginTest("starting inside a held string or organ note joins it, a plucked one stays silent");
        const std::vector<Note> held { note(0.0, 4.0, 2, 5) };
        expect(level(play(guitarTrack(held, 48), 1.0, 2.0), 0.5, 1.0) > 0.01f);
        expect(level(play(guitarTrack(held, 27), 1.0, 2.0), 0.5, 1.0) < 1.0e-5f);
    }

    void testEveryInstrument()
    {
        beginTest("all 128 programs sound, at a similar level, and fall silent again");
        for (int program = 0; program < 128; ++program)
        {
            const auto bass = program >= 32 && program < 40;
            auto track = guitarTrack({ note(0.0, 0.8, 3, bass ? 0 : 5) }, program);
            if (bass)
                track.tuningMidi = { 28, 33, 38, 43 };
            const auto audio = play(track, 7.0);
            const auto loud = audio.getMagnitude(0, 48000);
            expect(loud > 0.03f && loud < 0.75f, "program " + juce::String(program) + " peaks at " + juce::String(loud));
            expect(level(audio, 6.5, 7.0) < 3.0e-4f, "program " + juce::String(program) + " hangs");
        }
    }

    void testDrums()
    {
        beginTest("every drum sounds on time and a closed hi-hat stops an open one");
        for (int key = 35; key <= 81; ++key)
        {
            auto track = guitarTrack({ note(0.5, 0.1, 0, key) });
            track.percussion = true;
            const auto audio = play(track, 1.0);
            const auto start = onsets(audio, 0.004f, 9600);
            expect(!start.empty() && std::abs(start.front() / kRate - 0.501) < 0.0015, "drum " + juce::String(key));
        }
        auto open = guitarTrack({ note(0.0, 0.1, 0, 46) });
        open.percussion = true;
        auto choked = open;
        choked.notes.push_back(note(0.1, 0.1, 0, 42));
        expect(level(play(choked, 0.5), 0.25, 0.35) < 0.3f * level(play(open, 0.5), 0.25, 0.35));
    }

    void testSoundFont()
    {
        beginTest("a SoundFont replaces the instruments it has and follows bends, slides and hammer-ons");
        const auto font = makeSineFont();
        expect(font != nullptr);
        if (font == nullptr)
            return;

        auto bend = note(0.0, 1.0, 3, 7, 0u | Technique::bend);
        bend.bends = { { 0.2, 0.0f }, { 0.4, 2.0f } };
        const auto audio = play(guitarTrack({ bend, note(1.0, 0.5, 2, 5), note(1.5, 0.5, 2, 8, 0u | Technique::hammerOn) }), 2.5, 0.0, font);
        expectPitch(audio, 0.02, 0.17, 62, "before the bend", 6.0);
        expectPitch(audio, 0.45, 0.5, 64, "bent");
        expectPitch(audio, 1.05, 0.4, 55, "picked");
        expectPitch(audio, 1.55, 0.4, 58, "hammered");
        expect(strengthAt(audio.getReadPointer(0, 21600), 24000, midiHz(64) * 2) < 0.01 * strengthAt(audio.getReadPointer(0, 21600), 24000, midiHz(64)),
               "it is the font's sine, not a string");
        expect(level(audio, 2.3, 2.5) < 0.01f, "it stops");

        const auto other = guitarTrack({ note(0.0, 0.5, 2, 5) }, 30);
        const auto builtIn = play(other, 0.5), missing = play(other, 0.5, 0.0, font);
        expectEquals(missing.getRMSLevel(0, 0, 24000), builtIn.getRMSLevel(0, 0, 24000), "an instrument the font lacks");
        expect(SoundFont::load(juce::File::getSpecialLocation(juce::File::currentExecutableFile)) == nullptr);
    }
};

static AudioSynthTests audioSynthTests;

} // namespace toanjam
