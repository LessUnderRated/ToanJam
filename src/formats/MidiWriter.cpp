// Plays a score into a MIDI file: repeats are written out, ties joined, and bends become
// pitch wheel movement.

#include <algorithm>
#include <array>
#include <cmath>

#include "formats/Readers.h"
#include "formats/ScoreTools.h"

namespace toanjam::formats
{

namespace
{
constexpr int kDrumChannel = 10;
constexpr int kBendRange = 12; // semitones
constexpr int kWheelStep = kTicksPerQuarter / 32;

// Moves offbeats later for swing; everything between is stretched to match.
int swing(int tick, TripletFeel feel)
{
    if (feel == TripletFeel::none)
        return tick;
    const auto pair = feel == TripletFeel::eighth ? kTicksPerQuarter : kTicksPerQuarter / 2;
    const auto start = tick / pair * pair;
    const auto inside = tick - start;
    const auto half = pair / 2;
    return start + (inside < half ? inside * 4 / 3 : pair * 2 / 3 + (inside - half) * 2 / 3);
}

// How far a harmonic sounds above the fretted (or, for natural ones, the open) string.
int harmonicOffset(const ScoreNote& note)
{
    if (note.harmonic == HarmonicType::none)
        return 0;
    if (note.harmonic != HarmonicType::natural)
        return 12;
    switch (note.fret)
    {
        case 3: return 31 - note.fret;
        case 4:
        case 9:
        case 16: return 28 - note.fret;
        case 5:
        case 24: return 24 - note.fret;
        case 7:
        case 19: return 19 - note.fret;
        default: return 0; // at the twelfth fret the sound is the fretted note
    }
}

struct Sound
{
    int start = 0;
    int end = 0;
    int pitch = 0;
    int velocity = 0;
    const ScoreNote* note = nullptr;
};

class MidiWriter
{
public:
    explicit MidiWriter(const Score& score)
        : score_(score)
    {
        file_.setTicksPerQuarterNote(kTicksPerQuarter);
        auto tick = 0;
        for (const auto& played : compileScore(score).timeline)
        {
            order_.push_back({ static_cast<std::size_t>(played.measureIndex), tick });
            tick += score.measures[order_.back().first].ticks();
        }
    }

    juce::MemoryBlock write()
    {
        writeConductor();
        auto nextChannel = 1;
        for (const auto& track : score_.tracks)
        {
            auto channel = kDrumChannel;
            if (!track.percussion)
            {
                channel = nextChannel;
                nextChannel = nextChannel % 16 + 1;
                if (nextChannel == kDrumChannel)
                    ++nextChannel;
            }
            writeTrack(track, channel);
        }
        juce::MemoryOutputStream out;
        file_.writeTo(out);
        return out.getMemoryBlock();
    }

private:
    static void add(juce::MidiMessageSequence& events, const juce::MidiMessage& message, int tick)
    {
        events.addEvent(message.withTimeStamp(std::max(0, tick)));
    }

    static juce::String toJuce(const std::string& text) { return juce::String::fromUTF8(text.c_str()); }

    void writeConductor()
    {
        juce::MidiMessageSequence events;
        add(events, juce::MidiMessage::textMetaEvent(3, toJuce(score_.title)), 0);
        const MeasureHeader* previous = nullptr;
        auto tempo = 0.0;
        for (const auto& [index, tick] : order_)
        {
            const auto& header = score_.measures[index];
            if (previous == nullptr || header.numerator != previous->numerator || header.denominator != previous->denominator)
                add(events, juce::MidiMessage::timeSignatureMetaEvent(header.numerator, header.denominator), tick);
            if (previous == nullptr || header.keySignature != previous->keySignature || header.minorKey != previous->minorKey)
                add(events, juce::MidiMessage::keySignatureMetaEvent(header.keySignature, header.minorKey), tick);
            if (const auto bpm = score_.tempoAt(static_cast<int>(index)); bpm != tempo)
            {
                tempo = bpm;
                add(events, juce::MidiMessage::tempoMetaEvent(juce::roundToInt(60.0e6 / std::clamp(bpm, 4.0, 10000.0))), tick);
            }
            if (!header.label.empty())
                add(events, juce::MidiMessage::textMetaEvent(6, toJuce(header.label)), tick);
            previous = &header;
        }
        file_.addTrack(events);
    }

    void writeTrack(const ScoreTrack& track, int channel)
    {
        juce::MidiMessageSequence events;
        add(events, juce::MidiMessage::textMetaEvent(3, toJuce(track.name)), 0);
        add(events, juce::MidiMessage::programChange(channel, track.midiProgram), 0);
        add(events, juce::MidiMessage::controllerEvent(channel, 7, juce::jlimit(0, 127, juce::roundToInt(track.volume * 127.0f))), 0);
        add(events, juce::MidiMessage::controllerEvent(channel, 10, juce::jlimit(0, 127, 64 + juce::roundToInt(track.pan * 63.0f))), 0);
        if (!track.percussion)
            for (const auto& [controller, value] : { std::pair { 101, 0 }, { 100, 0 }, { 6, kBendRange }, { 38, 0 } })
                add(events, juce::MidiMessage::controllerEvent(channel, controller, value), 0);

        for (std::size_t voice = 0; voice < 2; ++voice)
            for (const auto& sound : collectSounds(track, voice))
                writeSound(events, sound, channel);
        events.sort();
        file_.addTrack(events);
    }

    // The notes of a voice in time order, with ties joined and let ring notes held.
    std::vector<Sound> collectSounds(const ScoreTrack& track, std::size_t voice) const
    {
        std::vector<Sound> sounds;
        std::array<std::ptrdiff_t, 16> lastOnString;
        lastOnString.fill(-1);
        for (const auto& [index, measureStart] : order_)
        {
            const auto& header = score_.measures[index];
            auto tick = 0;
            for (const auto& beat : track.measures[index].voices[voice].beats)
            {
                const auto start = measureStart + swing(tick, header.tripletFeel);
                tick += beat.duration.ticks();
                for (const auto& note : beat.notes)
                {
                    const auto rings = hasTechnique(note.techniques, Technique::letRing);
                    const auto end = measureStart + (rings ? std::max(tick, header.ticks()) : swing(tick, header.tripletFeel));
                    auto& last = lastOnString[static_cast<std::size_t>(note.stringIndex)];
                    if (last >= 0)
                    {
                        auto& before = sounds[static_cast<std::size_t>(last)];
                        if (note.tied)
                        {
                            before.end = end;
                            continue;
                        }
                        before.end = std::min(before.end, start);
                    }
                    last = static_cast<std::ptrdiff_t>(sounds.size());
                    sounds.push_back(makeSound(track, beat, note, start, end));
                }
            }
        }
        return sounds;
    }

    static Sound makeSound(const ScoreTrack& track, const Beat& beat, const ScoreNote& note, int start, int end)
    {
        const auto has = [&](Technique technique) { return hasTechnique(note.techniques, technique); };
        auto velocity = beat.velocity;
        if (has(Technique::heavyAccent))
            velocity += 32;
        else if (has(Technique::accent))
            velocity += 16;
        if (has(Technique::ghostNote))
            velocity -= 24;
        if (has(Technique::mute))
            end = std::min(end, start + kTicksPerQuarter / 8);
        else if (has(Technique::staccato))
            end = start + (end - start) / 2;
        const auto pitch = track.percussion ? note.fret : openString(track, note) + note.fret + harmonicOffset(note);
        return { start, end, std::clamp(pitch, 0, 127), std::clamp(velocity, 1, 127), &note };
    }

    static int openString(const ScoreTrack& track, const ScoreNote& note)
    {
        return track.tuningMidi[static_cast<std::size_t>(note.stringIndex)] + track.capo;
    }

    static void playNote(juce::MidiMessageSequence& events, int channel, int pitch, int velocity, int start, int end)
    {
        if (end <= start)
            return;
        add(events, juce::MidiMessage::noteOn(channel, pitch, static_cast<juce::uint8>(velocity)), start);
        add(events, juce::MidiMessage::noteOff(channel, pitch), end);
    }

    static void writeSound(juce::MidiMessageSequence& events, Sound sound, int channel)
    {
        const auto& note = *sound.note;
        if (note.grace && !note.grace->dead)
        {
            const auto length = std::min(kTicksPerQuarter * 4 / note.grace->denominator, (sound.end - sound.start) / 2);
            const auto pitch = std::clamp(sound.pitch + note.grace->fret - note.fret, 0, 127);
            const auto start = note.grace->onBeat ? sound.start : std::max(0, sound.start - length);
            playNote(events, channel, pitch, sound.velocity, start, start + length);
            if (note.grace->onBeat)
                sound.start += length;
        }

        const auto isTrill = note.trillFret >= 0 && note.trillFret != note.fret;
        if (isTrill || note.tremoloPickingDenominator > 0)
        {
            const auto step = std::max(1, kTicksPerQuarter * 4 / std::max(1, isTrill ? note.trillDenominator : note.tremoloPickingDenominator));
            const auto other = isTrill ? std::clamp(sound.pitch + note.trillFret - note.fret, 0, 127) : sound.pitch;
            for (auto i = 0, start = sound.start; start < sound.end; ++i, start += step)
                playNote(events, channel, i % 2 == 0 ? sound.pitch : other, sound.velocity, start, std::min(sound.end, start + step));
        }
        else
        {
            playNote(events, channel, sound.pitch, sound.velocity, sound.start, sound.end);
        }
        writeWheel(events, note.bend.empty() ? note.tremoloBar : note.bend, sound, channel);
    }

    static void writeWheel(juce::MidiMessageSequence& events, const std::vector<CurvePoint>& curve, const Sound& sound, int channel)
    {
        if (curve.empty() || sound.end <= sound.start)
            return;
        const auto addWheel = [&](float semitones, int tick)
        {
            const auto value = 8192 + juce::roundToInt(semitones / kBendRange * 8192.0f);
            add(events, juce::MidiMessage::pitchWheel(channel, std::clamp(value, 0, 16383)), tick);
        };
        auto last = 1000.0f;
        for (auto tick = sound.start; tick < sound.end; tick += kWheelStep)
        {
            const auto position = static_cast<float>(tick - sound.start) / static_cast<float>(sound.end - sound.start);
            const auto after = std::find_if(curve.begin(), curve.end(), [=](const CurvePoint& p) { return p.position > position; });
            auto level = after == curve.end() ? curve.back().semitones : after->semitones;
            if (after != curve.end() && after != curve.begin())
            {
                const auto& before = *(after - 1);
                level = before.semitones
                        + (after->semitones - before.semitones) * (position - before.position) / (after->position - before.position);
            }
            if (level != last)
                addWheel(level, tick);
            last = level;
        }
        addWheel(0.0f, sound.end);
    }

    const Score& score_;
    std::vector<std::pair<std::size_t, int>> order_; // measure and start tick, in playing order
    juce::MidiFile file_;
};
} // namespace

juce::MemoryBlock writeMidi(const Score& score) { return MidiWriter(score).write(); }

} // namespace toanjam::formats
