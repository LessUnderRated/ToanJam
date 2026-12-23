// Writes what playback would play: repeats, ties, swing and ornaments are all worked out by
// compileScore, and bends become pitch wheel movement.

#include <algorithm>
#include <cmath>

#include "formats/Readers.h"

namespace toanjam::formats
{

namespace
{
constexpr int kDrumChannel = 10;
constexpr int kBendRange = 12; // semitones
constexpr int kWheelStep = kTicksPerQuarter / 32;

// How far a harmonic sounds above the fretted note.
int harmonicOffset(const Note& note)
{
    if (!hasTechnique(note.techniques, Technique::harmonic))
        return 0;
    if ((note.techniques & (Technique::pinchHarmonic | Technique::tap)) != 0)
        return 12;
    switch (note.fret) // natural harmonics, by the fret they are touched at
    {
        case 3: return 31 - note.fret;
        case 4:
        case 9:
        case 16: return 28 - note.fret;
        case 5:
        case 24: return 24 - note.fret;
        case 7:
        case 19: return 19 - note.fret;
        case 12: return 0;
        default: return 12;
    }
}

class MidiWriter
{
public:
    explicit MidiWriter(Score score)
        : score_(std::move(score))
    {
        // MIDI time follows the written tempo, not a recording.
        score_.syncPoints.clear();
        compiled_ = compileScore(score_);
        auto tick = 0;
        for (const auto& played : compiled_.timeline)
        {
            starts_.push_back(tick);
            tick += header(played).ticks();
        }
    }

    juce::MemoryBlock write()
    {
        juce::MidiFile file;
        file.setTicksPerQuarterNote(kTicksPerQuarter);
        file.addTrack(writeConductor());
        auto nextChannel = 1;
        for (const auto& track : compiled_.song.tracks)
        {
            auto channel = kDrumChannel;
            if (!track.percussion)
            {
                channel = nextChannel;
                nextChannel = nextChannel % 16 + 1;
                if (nextChannel == kDrumChannel)
                    ++nextChannel;
            }
            file.addTrack(writeTrack(track, channel));
        }
        juce::MemoryOutputStream out;
        file.writeTo(out);
        return out.getMemoryBlock();
    }

private:
    const MeasureHeader& header(const PlayedMeasure& played) const
    {
        return score_.measures[static_cast<std::size_t>(played.measureIndex)];
    }

    int tickAt(double seconds) const
    {
        const auto& timeline = compiled_.timeline;
        const auto after = std::upper_bound(timeline.begin(), timeline.end(), seconds,
                                            [](double t, const PlayedMeasure& m) { return t < m.startSec; });
        const auto& played = after == timeline.begin() ? *after : *(after - 1);
        const auto start = starts_[static_cast<std::size_t>(&played - timeline.data())];
        const auto length = std::max(1.0e-9, played.endSec - played.startSec);
        return std::max(0, start + juce::roundToInt((seconds - played.startSec) / length * header(played).ticks()));
    }

    static void add(juce::MidiMessageSequence& events, const juce::MidiMessage& message, int tick)
    {
        events.addEvent(message.withTimeStamp(tick));
    }

    static juce::String toJuce(const std::string& text) { return juce::String::fromUTF8(text.c_str()); }

    juce::MidiMessageSequence writeConductor() const
    {
        juce::MidiMessageSequence events;
        add(events, juce::MidiMessage::textMetaEvent(3, toJuce(score_.title)), 0);
        const MeasureHeader* previous = nullptr;
        auto tempo = 0.0;
        for (std::size_t i = 0; i < starts_.size(); ++i)
        {
            const auto& played = compiled_.timeline[i];
            const auto& now = header(played);
            const auto tick = starts_[i];
            if (previous == nullptr || now.numerator != previous->numerator || now.denominator != previous->denominator)
                add(events, juce::MidiMessage::timeSignatureMetaEvent(now.numerator, now.denominator), tick);
            if (previous == nullptr || now.keySignature != previous->keySignature || now.minorKey != previous->minorKey)
                add(events, juce::MidiMessage::keySignatureMetaEvent(now.keySignature, now.minorKey), tick);
            if (const auto bpm = score_.tempoAt(played.measureIndex); bpm != tempo)
            {
                tempo = bpm;
                add(events, juce::MidiMessage::tempoMetaEvent(juce::roundToInt(60.0e6 / std::clamp(bpm, 4.0, 10000.0))), tick);
            }
            if (!now.label.empty())
                add(events, juce::MidiMessage::textMetaEvent(6, toJuce(now.label)), tick);
            previous = &now;
        }
        return events;
    }

    juce::MidiMessageSequence writeTrack(const Track& track, int channel) const
    {
        juce::MidiMessageSequence events;
        add(events, juce::MidiMessage::textMetaEvent(3, toJuce(track.name)), 0);
        add(events, juce::MidiMessage::programChange(channel, track.midiProgram), 0);
        add(events, juce::MidiMessage::controllerEvent(channel, 7, juce::jlimit(0, 127, juce::roundToInt(track.volume * 127.0f))), 0);
        add(events, juce::MidiMessage::controllerEvent(channel, 10, juce::jlimit(0, 127, 64 + juce::roundToInt(track.pan * 63.0f))), 0);
        if (!track.percussion)
            for (const auto& [controller, value] : { std::pair { 101, 0 }, { 100, 0 }, { 6, kBendRange }, { 38, 0 } })
                add(events, juce::MidiMessage::controllerEvent(channel, controller, value), 0);

        for (const auto& note : track.notes)
            writeNote(events, track, note, channel);
        events.sort();
        return events;
    }

    void writeNote(juce::MidiMessageSequence& events, const Track& track, const Note& note, int channel) const
    {
        const auto start = tickAt(note.timeSec);
        const auto end = tickAt(note.timeSec + note.durationSec);
        if (end <= start)
            return;
        auto pitch = note.fret;
        if (!track.percussion)
            pitch += track.tuningMidi[static_cast<std::size_t>(note.stringIndex)] + track.capo + harmonicOffset(note);
        pitch = std::clamp(pitch, 0, 127);
        add(events, juce::MidiMessage::noteOn(channel, pitch, static_cast<juce::uint8>(std::clamp(note.velocity, 1, 127))), start);
        add(events, juce::MidiMessage::noteOff(channel, pitch), end);
        writeWheel(events, note, start, end, channel);
    }

    void writeWheel(juce::MidiMessageSequence& events, const Note& note, int start, int end, int channel) const
    {
        if (note.bends.empty())
            return;
        const auto addWheel = [&](float semitones, int tick)
        {
            const auto value = 8192 + juce::roundToInt(semitones / kBendRange * 8192.0f);
            add(events, juce::MidiMessage::pitchWheel(channel, std::clamp(value, 0, 16383)), tick);
        };
        std::vector<int> ticks;
        for (const auto& point : note.bends)
            ticks.push_back(tickAt(point.timeSec));

        auto last = 1000.0f;
        std::size_t next = 0;
        for (auto tick = start; tick < end; tick += kWheelStep)
        {
            while (next < ticks.size() && ticks[next] <= tick)
                ++next;
            auto level = next == ticks.size() ? note.bends.back().step : note.bends[next].step;
            if (next > 0 && next < ticks.size())
            {
                const auto& before = note.bends[next - 1];
                level = before.step + (level - before.step) * static_cast<float>(tick - ticks[next - 1])
                                          / static_cast<float>(ticks[next] - ticks[next - 1]);
            }
            if (level != last)
                addWheel(level, tick);
            last = level;
        }
        addWheel(0.0f, end);
    }

    Score score_;
    CompiledScore compiled_;
    std::vector<int> starts_; // tick of every played measure
};
} // namespace

juce::MemoryBlock writeMidi(const Score& score) { return MidiWriter(score).write(); }

} // namespace toanjam::formats
