#pragma once

#include <cmath>
#include <functional>
#include <vector>

#include <JuceHeader.h>

#include "audio/TransportEngine.h"

// Shared by the audio tests: small songs, block-wise rendering and a few measurements.
namespace toanjam::audiotest
{

constexpr double kRate = 48000.0;

inline Note note(double timeSec, double durationSec, int stringIndex, int fret, std::uint32_t techniques = 0)
{
    Note n;
    n.timeSec = timeSec;
    n.durationSec = durationSec;
    n.stringIndex = stringIndex;
    n.fret = fret;
    n.techniques = techniques;
    return n;
}

inline Track guitarTrack(std::vector<Note> notes, int program = 27)
{
    Track track;
    track.name = "Guitar";
    track.tuningMidi = { 40, 45, 50, 55, 59, 64 };
    track.midiProgram = program;
    track.notes = std::move(notes);
    return track;
}

// 4/4 at a steady tempo, with a beat grid and no tracks.
inline Song emptySong(double bpm, int measures)
{
    Song song;
    song.tempoMap = { { 0.0, bpm } };
    song.timeSignatures = { { 0.0, 4, 4 } };
    for (int beat = 0; beat < measures * 4; ++beat)
        song.beats.push_back({ beat * 60.0 / bpm, beat / 4, beat % 4 });
    return song;
}

inline std::shared_ptr<const Song> share(Song song) { return std::make_shared<const Song>(std::move(song)); }

// The smallest complete SoundFont: a looped sine at A4 as preset 27, and nothing else.
inline std::shared_ptr<const SoundFont> makeSineFont()
{
    constexpr int period = 64, periods = 10, rate = 440 * period;
    const auto chunk = [](const char* id, const std::function<void(juce::MemoryOutputStream&)>& write)
    {
        juce::MemoryOutputStream body, out;
        write(body);
        out.write(id, 4);
        out.writeInt(static_cast<int>(body.getDataSize()));
        out << body.getMemoryBlock();
        return out.getMemoryBlock();
    };
    const auto name = [](juce::MemoryOutputStream& out, const juce::String& text)
    {
        char padded[20] {};
        text.copyToUTF8(padded, sizeof(padded));
        out.write(padded, sizeof(padded));
    };
    const auto shorts = [](juce::MemoryOutputStream& out, std::initializer_list<int> values)
    {
        for (const auto value : values)
            out.writeShort(static_cast<short>(value));
    };

    const auto samples = chunk("smpl", [&](auto& out)
    {
        for (int i = 0; i < period * periods; ++i)
            out.writeShort(static_cast<short>(20000.0 * std::sin(juce::MathConstants<double>::twoPi * i / period)));
        out.writeRepeatedByte(0, 92);
    });
    const auto file = chunk("RIFF", [&](auto& riff)
    {
        riff.write("sfbk", 4);
        riff << chunk("LIST", [&](auto& list)
        {
            list.write("INFO", 4);
            list << chunk("ifil", [&](auto& out) { shorts(out, { 2, 1 }); });
        });
        riff << chunk("LIST", [&](auto& list) { list.write("sdta", 4); list << samples; });
        riff << chunk("LIST", [&](auto& list)
        {
            list.write("pdta", 4);
            list << chunk("phdr", [&](auto& out)
            {
                name(out, "Sine");
                shorts(out, { 27, 0, 0, 0, 0, 0, 0, 0, 0 }); // preset, bank, first bag, reserved
                name(out, "EOP");
                shorts(out, { 0, 0, 1, 0, 0, 0, 0, 0, 0 });
            });
            list << chunk("pbag", [&](auto& out) { shorts(out, { 0, 0, 1, 0 }); });
            list << chunk("pmod", [&](auto& out) { shorts(out, { 0, 0, 0, 0, 0 }); });
            list << chunk("pgen", [&](auto& out) { shorts(out, { 41, 0, 0, 0 }); }); // instrument 0
            list << chunk("inst", [&](auto& out)
            {
                name(out, "Sine");
                shorts(out, { 0 });
                name(out, "EOI");
                shorts(out, { 1 });
            });
            list << chunk("ibag", [&](auto& out) { shorts(out, { 0, 0, 2, 0 }); });
            list << chunk("imod", [&](auto& out) { shorts(out, { 0, 0, 0, 0, 0 }); });
            list << chunk("igen", [&](auto& out) { shorts(out, { 54, 1, 53, 0, 0, 0 }); }); // looped, sample 0
            list << chunk("shdr", [&](auto& out)
            {
                name(out, "Sine");
                for (const auto value : { 0, period * periods, period, period * (periods - 1), rate })
                    out.writeInt(value);
                out.writeByte(69);
                out.writeByte(0);
                shorts(out, { 0, 1 });
                name(out, "EOS");
                out.writeRepeatedByte(0, 26);
            });
        });
    });

    const juce::TemporaryFile temporary(".sf2");
    temporary.getFile().replaceWithData(file.getData(), file.getSize());
    return SoundFont::load(temporary.getFile());
}

// Renders in uneven blocks, the way devices do; the callback runs before each one.
inline juce::AudioBuffer<float> render(TransportEngine& engine, double seconds, const std::function<void(double)>& beforeBlock = {})
{
    static constexpr int sizes[] { 480, 512, 64, 333, 1024 };
    const auto total = static_cast<int>(seconds * engine.getSampleRate());
    juce::AudioBuffer<float> result(2, total);
    for (int done = 0, i = 0; done < total; ++i)
    {
        const auto count = juce::jmin(sizes[i % 5], total - done);
        if (beforeBlock)
            beforeBlock(done / engine.getSampleRate());
        juce::AudioBuffer<float> block(result.getArrayOfWritePointers(), 2, done, count);
        engine.render(block);
        done += count;
    }
    return result;
}

inline void solo(TransportEngine& engine, ChannelId heard, std::size_t trackCount)
{
    std::vector<ChannelId> ids { ChannelId::metronome, ChannelId::backing };
    for (std::size_t i = 0; i < trackCount; ++i)
        ids.push_back(ChannelId::track(i));
    for (const auto id : ids)
    {
        ChannelState state;
        state.muted = !(id == heard);
        engine.setChannel(id, state);
    }
}

// Frames where the signal rises to three times what it was a millisecond before.
inline std::vector<int> onsets(const juce::AudioBuffer<float>& audio, float threshold, int minGap)
{
    constexpr int lookBack = 48;
    std::vector<int> found;
    const auto* samples = audio.getReadPointer(0);
    auto last = -minGap;
    auto before = 0.0f;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        if (i >= lookBack)
            before = juce::jmax(std::abs(samples[i - lookBack]), before * 0.998f);
        if (const auto level = std::abs(samples[i]); level > threshold && level > before * 3.0f && i - last >= minGap)
        {
            found.push_back(i);
            last = i;
        }
    }
    return found;
}

// Strength of one frequency over a stretch, by projection on a windowed sinusoid.
inline double strengthAt(const float* samples, int count, double hz, double rate = kRate)
{
    auto re = 0.0, im = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const auto window = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / count);
        const auto angle = juce::MathConstants<double>::twoPi * hz * i / rate;
        re += samples[i] * window * std::cos(angle);
        im += samples[i] * window * std::sin(angle);
    }
    return std::sqrt(re * re + im * im) * 4.0 / count;
}

// The exact pitch of the strongest partial within a semitone of the expected one.
inline double pitchNear(const float* samples, int count, double expectedHz, double rate = kRate)
{
    auto best = expectedHz, bestStrength = -1.0;
    for (auto width = 100.0; width > 0.05; width *= 0.2)
    {
        const auto centre = best;
        for (int step = -10; step <= 10; ++step)
        {
            const auto hz = centre * std::exp2(width * step / 10.0 / 1200.0);
            if (const auto strength = strengthAt(samples, count, hz, rate); strength > bestStrength)
            {
                bestStrength = strength;
                best = hz;
            }
        }
    }
    return best;
}

inline double cents(double hz, double expectedHz) { return 1200.0 * std::log2(hz / expectedHz); }
inline double midiHz(double key) { return 440.0 * std::exp2((key - 69.0) / 12.0); }

} // namespace toanjam::audiotest
