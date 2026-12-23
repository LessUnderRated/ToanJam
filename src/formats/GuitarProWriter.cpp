// Writes Guitar Pro 5.10 files. The layout follows PyGuitarPro (LGPL-3.0, Sviatoslav
// Abakumov) and TuxGuitar (LGPL-2.1, Julian Gabriel Casadesus and contributors).

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"

namespace toanjam::formats
{

namespace
{
constexpr int kMaxGuitarProStrings = 7;
constexpr int kDrumChannel = 9;

bool isSupported(const Duration& d)
{
    constexpr std::array<int, 10> notes { 1, 3, 5, 6, 7, 9, 10, 11, 12, 13 };
    constexpr std::array<int, 10> space { 1, 2, 4, 4, 4, 8, 8, 8, 8, 8 };
    for (std::size_t i = 0; i < notes.size(); ++i)
        if (d.tupletNotes == notes[i] && d.tupletSpace == space[i])
            return d.dots < 2;
    return false;
}

// Length in whole notes.
double exactLength(const Duration& d)
{
    const auto dots = 2.0 - std::ldexp(1.0, -d.dots);
    return dots * d.tupletSpace / (static_cast<double>(d.denominator) * d.tupletNotes);
}

Duration nearestSupported(const Duration& wanted)
{
    Duration best;
    auto bestError = std::numeric_limits<double>::max();
    for (const auto notes : { 1, 3, 5, 6, 7, 9, 10, 11, 12, 13 })
        for (int dots = 0; dots < 2; ++dots)
            for (int denominator = 1; denominator <= 64; denominator *= 2)
            {
                const Duration candidate { denominator, dots, notes, notes == 1 ? 1 : notes == 3 ? 2 : notes < 9 ? 4 : 8 };
                const auto error = std::abs(exactLength(candidate) - exactLength(wanted));
                if (error < bestError - 1.0e-9)
                {
                    best = candidate;
                    bestError = error;
                }
            }
    return best;
}

// Guitar Pro 5 has no double dots and few tuplets. Others become an equal duration, or two tied ones.
std::vector<Duration> supportedDurations(const Duration& d)
{
    if (isSupported(d))
        return { d };
    const auto nearest = nearestSupported(d);
    auto dotted = d;
    dotted.dots = 1;
    if (d.dots == 2 && d.denominator <= 16 && isSupported(dotted)
        && std::abs(exactLength(nearest) - exactLength(d)) > 1.0e-9)
        return { dotted, { d.denominator * 4, 0, d.tupletNotes, d.tupletSpace } };
    return { nearest };
}

class GuitarProWriter
{
public:
    explicit GuitarProWriter(const Score& score)
        : score_(score)
    {
        for (auto& track : score_.tracks)
        {
            const auto strings = track.tuningMidi.size();
            if (track.percussion)
                fitPercussion(track);
            else if (strings > kMaxGuitarProStrings)
                throw FormatError("Guitar Pro 5 allows at most 7 strings, and the track \"" + track.name + "\" has "
                                  + std::to_string(strings));
            moveHammersToOrigins(track);
        }
        assignChannels();
    }

    juce::MemoryBlock write()
    {
        writeFixedText("FICHIER GUITAR PRO v5.10", 30);
        writeInfo();
        writePageSetup();
        writeInt(tempoOf(0));
        writeByte(0); // show the tempo
        writeByte(score_.measures.front().keySignature);
        writeInt(0); // octave
        writeChannels();
        for (int i = 0; i < 19; ++i)
            writeShort(-1); // jumps
        writeInt(0);        // master reverb
        writeInt(static_cast<int>(score_.measures.size()));
        writeInt(static_cast<int>(score_.tracks.size()));

        for (std::size_t i = 0; i < score_.measures.size(); ++i)
            writeMeasureHeader(i);
        for (std::size_t i = 0; i < score_.tracks.size(); ++i)
            writeTrack(i);
        writeByte(0);

        for (std::size_t m = 0; m < score_.measures.size(); ++m)
            for (std::size_t t = 0; t < score_.tracks.size(); ++t)
            {
                const auto& track = score_.tracks[t];
                const auto isTempoChange = t == 0 && m > 0 && tempoOf(m) != tempoOf(m - 1);
                writeVoice(track, track.measures[m].voices[0], isTempoChange ? tempoOf(m) : 0);
                writeVoice(track, track.measures[m].voices[1], 0);
                writeByte(0); // line break
            }
        return out_.getMemoryBlock();
    }

private:
    void writeByte(int value) { out_.writeByte(static_cast<char>(value)); }
    void writeShort(int value) { out_.writeShort(static_cast<short>(value)); }
    void writeInt(int value) { out_.writeInt(value); }

    void writeFixedText(const std::string& text, std::size_t size)
    {
        const auto bytes = encodeWindows1252(text).substr(0, size);
        writeByte(static_cast<int>(bytes.size()));
        out_.write(bytes.data(), bytes.size());
        out_.writeRepeatedByte(0, size - bytes.size());
    }

    void writeText(const std::string& text)
    {
        const auto bytes = encodeWindows1252(text).substr(0, 254);
        writeInt(static_cast<int>(bytes.size()) + 1);
        writeByte(static_cast<int>(bytes.size()));
        out_.write(bytes.data(), bytes.size());
    }

    int tempoOf(std::size_t measure) const
    {
        return std::max(1, juce::roundToInt(score_.tempoAt(static_cast<int>(measure))));
    }

    // Drum notes need no particular string, only one each.
    static void fitPercussion(ScoreTrack& track)
    {
        const auto strings = std::clamp<std::size_t>(track.tuningMidi.size(), 6, kMaxGuitarProStrings);
        const auto alreadyFits = track.tuningMidi.size() == strings;
        track.tuningMidi.assign(strings, 0);
        if (alreadyFits)
            return;
        for (auto& measure : track.measures)
            for (auto& voice : measure.voices)
                for (auto& beat : voice.beats)
                {
                    beat.notes.resize(std::min(beat.notes.size(), strings));
                    for (std::size_t i = 0; i < beat.notes.size(); ++i)
                        beat.notes[i].stringIndex = static_cast<int>(i);
                }
    }

    void assignChannels()
    {
        auto next = 0;
        const auto takeChannel = [&]
        {
            if (next % 16 == kDrumChannel)
                ++next;
            const auto channel = next % 64;
            ++next;
            return channel;
        };
        for (const auto& track : score_.tracks)
        {
            const auto main = track.percussion ? kDrumChannel : takeChannel();
            channels_.push_back({ main, track.percussion ? kDrumChannel : takeChannel() });
        }
    }

    void writeInfo()
    {
        writeText(score_.title);
        writeText({}); // subtitle
        writeText(score_.artist);
        writeText(score_.album);
        writeText(score_.author); // words
        writeText(score_.author); // music
        writeText({});            // copyright
        writeText({});            // tabbed by
        writeText({});            // instructions
        const auto lines = score_.comments.empty() ? juce::StringArray()
                                                   : juce::StringArray::fromLines(juce::String::fromUTF8(score_.comments.c_str()));
        writeInt(lines.size());
        for (const auto& line : lines)
            writeText(line.toStdString());

        writeInt(1); // lyrics track
        for (int i = 0; i < 5; ++i)
        {
            writeInt(1);
            writeInt(0);
        }
    }

    void writePageSetup()
    {
        writeInt(100); // master volume
        writeInt(0);
        out_.writeRepeatedByte(0, 11); // equaliser
        for (const auto value : { 210, 297, 10, 10, 15, 10, 100 })
            writeInt(value); // page size, margins, scale
        writeShort(0x1ff); // every header and footer element
        for (const auto* text : { "%TITLE%", "%SUBTITLE%", "%ARTIST%", "%ALBUM%", "Words by %WORDS%", "Music by %MUSIC%",
                                  "Words & Music by %WORDSMUSIC%", "Copyright %COPYRIGHT%",
                                  "All Rights Reserved - International Copyright Secured", "Page %N%/%P%", "" })
            writeText(text); // the last one names the tempo
    }

    void writeChannels()
    {
        for (int channel = 0; channel < 64; ++channel)
        {
            const ScoreTrack* owner = nullptr;
            for (std::size_t i = 0; i < channels_.size() && owner == nullptr; ++i)
                if (channels_[i].first == channel || channels_[i].second == channel)
                    owner = &score_.tracks[i];
            writeInt(owner != nullptr ? owner->midiProgram : channel % 16 == kDrumChannel ? 0 : 24);
            writeByte(owner != nullptr ? juce::jlimit(0, 16, juce::roundToInt(owner->volume * 16.0f)) : 13);
            writeByte(owner != nullptr ? juce::jlimit(0, 16, juce::roundToInt(owner->pan * 8.0f) + 8) : 8);
            out_.writeRepeatedByte(0, 6);
        }
    }

    void writeMeasureHeader(std::size_t index)
    {
        const auto& header = score_.measures[index];
        const auto* previous = index > 0 ? &score_.measures[index - 1] : nullptr;
        if (previous != nullptr)
            writeByte(0);

        const auto endings = startsAlternateEnding(score_.measures, index) ? header.alternateEndings & 0xffu : 0u;
        auto flags = 0;
        if (previous == nullptr || header.numerator != previous->numerator)
            flags |= 0x01;
        if (previous == nullptr || header.denominator != previous->denominator)
            flags |= 0x02;
        if (header.repeatOpen)
            flags |= 0x04;
        if (header.repeatCloseCount > 0)
            flags |= 0x08;
        if (endings != 0)
            flags |= 0x10;
        if (!header.label.empty())
            flags |= 0x20;
        if (previous == nullptr || header.keySignature != previous->keySignature || header.minorKey != previous->minorKey)
            flags |= 0x40;

        writeByte(flags);
        if (flags & 0x01)
            writeByte(header.numerator);
        if (flags & 0x02)
            writeByte(header.denominator);
        if (flags & 0x08)
            writeByte(header.repeatCloseCount);
        if (flags & 0x20)
        {
            writeText(header.label);
            writeInt(0x000000ff); // red
        }
        if (flags & 0x40)
        {
            writeByte(header.keySignature);
            writeByte(header.minorKey ? 1 : 0);
        }
        if (flags & 0x03)
            out_.writeRepeatedByte(2, 4); // beaming
        writeByte(static_cast<int>(endings));
        writeByte(header.tripletFeel == TripletFeel::eighth ? 1 : header.tripletFeel == TripletFeel::sixteenth ? 2 : 0);
    }

    void writeTrack(std::size_t index)
    {
        const auto& track = score_.tracks[index];
        if (index == 0)
            writeByte(0);
        writeByte((track.percussion ? 0x01 : 0) | 0x08 | (track.muted ? 0x20 : 0));
        writeFixedText(track.name, 40);

        const auto strings = track.tuningMidi.size();
        writeInt(static_cast<int>(strings));
        for (std::size_t i = 0; i < kMaxGuitarProStrings; ++i)
            writeInt(i < strings ? track.tuningMidi[strings - 1 - i] : 0);
        writeInt(1); // port
        writeInt(channels_[index].first + 1);
        writeInt(channels_[index].second + 1);
        writeInt(24); // frets
        writeInt(track.capo);
        const juce::Colour colour(track.colourArgb);
        writeByte(colour.getRed());
        writeByte(colour.getGreen());
        writeByte(colour.getBlue());
        writeByte(0);

        writeShort(0x0043); // show tab, notation and the diagram list
        out_.writeRepeatedByte(0, 3);
        const auto isBass = !track.measures.empty() && track.measures.front().clef == Clef::bass;
        writeInt(isBass ? 12 : 0);
        writeInt(isBass ? 12 : 0);
        writeInt(100);
        out_.writeRepeatedByte(0, 12);
        writeSampledInstrument();
        out_.writeRepeatedByte(0, 4); // equaliser
        writeText({});
        writeText({});
    }

    void writeSampledInstrument()
    {
        for (int i = 0; i < 4; ++i)
            writeInt(-1);
    }

    void writeVoice(const ScoreTrack& track, const Voice& voice, int tempo)
    {
        if (voice.beats.empty())
        {
            writeInt(1);
            writeByte(0x40 | (tempo > 0 ? 0x10 : 0));
            writeByte(0); // empty
            writeByte(0);
            if (tempo > 0)
                writeTempoChange(tempo);
            writeByte(0);
            writeShort(0);
            return;
        }

        std::vector<Beat> beats;
        for (const auto& beat : voice.beats)
        {
            const auto durations = supportedDurations(beat.duration);
            const auto length = std::max(1.0f, static_cast<float>(beat.duration.ticks()));
            auto from = 0.0f;
            for (std::size_t i = 0; i < durations.size(); ++i)
            {
                const auto to = i + 1 == durations.size() ? 1.0f : from + static_cast<float>(durations[i].ticks()) / length;
                beats.push_back(i == 0 ? beat : continuationOf(beat));
                beats.back().duration = durations[i];
                for (std::size_t n = 0; n < beat.notes.size() && durations.size() > 1; ++n)
                {
                    beats.back().notes[n].bend = sliceCurve(beat.notes[n].bend, from, to);
                    beats.back().notes[n].tremoloBar = sliceCurve(beat.notes[n].tremoloBar, from, to);
                }
                from = to;
            }
        }
        writeInt(static_cast<int>(beats.size()));
        for (std::size_t i = 0; i < beats.size(); ++i)
            writeBeat(track, beats[i], i == 0 ? tempo : 0);
    }

    static Beat continuationOf(const Beat& beat)
    {
        Beat result;
        result.velocity = beat.velocity;
        for (const auto& note : beat.notes)
        {
            ScoreNote tied;
            tied.stringIndex = note.stringIndex;
            tied.fret = note.fret;
            tied.tied = true;
            tied.techniques = note.techniques & static_cast<std::uint32_t>(Technique::letRing);
            result.notes.push_back(std::move(tied));
        }
        return result;
    }

    static bool anyNoteHas(const Beat& beat, Technique technique)
    {
        return std::any_of(beat.notes.begin(), beat.notes.end(),
                           [=](const ScoreNote& note) { return hasTechnique(note.techniques, technique); });
    }

    void writeBeat(const ScoreTrack& track, const Beat& beat, int tempo)
    {
        const auto bar = std::find_if(beat.notes.begin(), beat.notes.end(),
                                      [](const ScoreNote& note) { return !note.tremoloBar.empty(); });
        const auto hasBar = bar != beat.notes.end();
        const auto picking = anyNoteHas(beat, Technique::tap)    ? 1
                             : anyNoteHas(beat, Technique::slap) ? 2
                             : anyNoteHas(beat, Technique::pop)  ? 3
                                                                 : 0;
        const auto isBrushed = beat.stroke == Stroke::up || beat.stroke == Stroke::down;
        const auto isPicked = beat.stroke == Stroke::pickUp || beat.stroke == Stroke::pickDown;
        const auto effects = (anyNoteHas(beat, Technique::fadeIn) ? 0x10 : 0) | (picking > 0 ? 0x20 : 0) | (isBrushed ? 0x40 : 0);
        const auto moreEffects = (isPicked ? 0x02 : 0) | (hasBar ? 0x04 : 0);

        auto flags = 0;
        if (beat.duration.dots > 0)
            flags |= 0x01;
        if (beat.chord)
            flags |= 0x02;
        if (!beat.text.empty())
            flags |= 0x04;
        if (effects != 0 || moreEffects != 0)
            flags |= 0x08;
        if (tempo > 0)
            flags |= 0x10;
        if (beat.duration.tupletNotes != 1)
            flags |= 0x20;
        if (beat.isRest())
            flags |= 0x40;

        writeByte(flags);
        if (flags & 0x40)
            writeByte(2);
        auto value = -2;
        while ((1 << (value + 2)) < beat.duration.denominator)
            ++value;
        writeByte(value);
        if (flags & 0x20)
            writeInt(beat.duration.tupletNotes);
        if (flags & 0x02)
            writeChord(*beat.chord);
        if (flags & 0x04)
            writeText(beat.text);
        if (flags & 0x08)
        {
            writeByte(effects);
            writeByte(moreEffects);
            if (picking > 0)
                writeByte(picking);
            if (hasBar)
                writeCurve(bar->tremoloBar, true);
            if (isBrushed)
            {
                constexpr int speed = 3; // a 32nd note
                writeByte(beat.stroke == Stroke::up ? speed : 0);
                writeByte(beat.stroke == Stroke::down ? speed : 0);
            }
            if (isPicked)
                writeByte(beat.stroke == Stroke::pickUp ? 1 : 2);
        }
        if (flags & 0x10)
            writeTempoChange(tempo);

        auto notes = beat.notes;
        std::sort(notes.begin(), notes.end(),
                  [](const ScoreNote& a, const ScoreNote& b) { return a.stringIndex > b.stringIndex; });
        const auto strings = static_cast<int>(track.tuningMidi.size());
        auto played = 0;
        for (const auto& note : notes)
            played |= 1 << (6 - (strings - 1 - note.stringIndex));
        writeByte(played);
        for (const auto& note : notes)
            writeNote(track, note, beat.velocity);
        writeShort(0); // beaming
    }

    void writeTempoChange(int tempo)
    {
        writeByte(-1); // instrument
        writeSampledInstrument();
        out_.writeRepeatedByte(0xff, 6); // volume, pan and effects
        writeText({});
        writeInt(tempo);
        writeByte(0);  // at once
        writeByte(0);  // show it
        writeByte(0);  // changes for every track
        writeByte(-1); // wah
        writeText({});
        writeText({});
    }

    void writeChord(const ScoreChord& chord)
    {
        writeByte(1);
        writeByte(1); // spell with sharps
        out_.writeRepeatedByte(0, 15);
        writeFixedText(chord.name, 22);
        out_.writeRepeatedByte(0, 3);
        writeInt(chord.baseFret);
        const auto fromHighest = [](const std::vector<int>& values, std::size_t i, int fallback)
        {
            return i < values.size() ? values[values.size() - 1 - i] : fallback;
        };
        for (std::size_t i = 0; i < 7; ++i)
            writeInt(fromHighest(chord.frets, i, -1));
        out_.writeRepeatedByte(0, 16); // barres
        out_.writeRepeatedByte(1, 7);  // no omissions
        writeByte(0);
        for (std::size_t i = 0; i < 7; ++i)
            writeByte(fromHighest(chord.fingers, i, -2));
        writeByte(1); // show the diagram
    }

    void writeCurve(const std::vector<CurvePoint>& curve, bool isTremoloBar)
    {
        const auto first = curve.front().semitones;
        const auto last = curve.back().semitones;
        auto deepest = 0.0f;
        for (const auto& point : curve)
            if (std::abs(point.semitones) > std::abs(deepest))
                deepest = point.semitones;

        const auto returns = std::abs(last - deepest) > 0.01f;
        auto preset = 0;
        if (isTremoloBar)
            preset = !returns ? 7 : deepest < 0.0f ? 6 : 9;
        else if (first > 0.0f)
            preset = returns ? 5 : 4;
        else
            preset = returns ? 2 : 1;

        writeByte(preset);
        writeInt(juce::roundToInt(std::abs(deepest) * 50.0f));
        writeInt(static_cast<int>(curve.size()));
        for (const auto& point : curve)
        {
            writeInt(juce::roundToInt(point.position * 60.0f));
            writeInt(juce::roundToInt(point.semitones * 50.0f));
            writeByte(0);
        }
    }

    void writeNote(const ScoreTrack& track, const ScoreNote& note, int velocity)
    {
        const auto has = [&](Technique technique) { return hasTechnique(note.techniques, technique); };
        const auto effects = (note.bend.empty() ? 0 : 0x01) | (has(Technique::hammerOn) ? 0x02 : 0)
                             | (has(Technique::letRing) ? 0x08 : 0) | (note.grace ? 0x10 : 0);
        const auto moreEffects = (has(Technique::staccato) ? 0x01 : 0) | (has(Technique::palmMute) ? 0x02 : 0)
                                 | (note.tremoloPickingDenominator > 0 ? 0x04 : 0)
                                 | (note.slide != SlideType::none ? 0x08 : 0)
                                 | (note.harmonic != HarmonicType::none ? 0x10 : 0) | (note.trillFret >= 0 ? 0x20 : 0)
                                 | (has(Technique::vibrato) ? 0x40 : 0);

        writeByte((has(Technique::heavyAccent) ? 0x02 : 0) | (has(Technique::ghostNote) ? 0x04 : 0)
                  | (effects != 0 || moreEffects != 0 ? 0x08 : 0) | 0x30 | (has(Technique::accent) ? 0x40 : 0)
                  | (note.leftHandFinger >= 0 ? 0x80 : 0));
        writeByte(note.tied ? 2 : has(Technique::mute) ? 3 : 1);
        writeByte(dynamicOf(velocity));
        writeByte(std::min(note.fret, 99));
        if (note.leftHandFinger >= 0)
        {
            writeByte(note.leftHandFinger);
            writeByte(-1);
        }
        writeByte(0); // accidental as usual
        if (effects == 0 && moreEffects == 0)
            return;

        writeByte(effects);
        writeByte(moreEffects);
        if (!note.bend.empty())
            writeCurve(note.bend, false);
        if (note.grace)
            writeGrace(*note.grace, velocity);
        if (note.tremoloPickingDenominator > 0)
            writeByte(note.tremoloPickingDenominator <= 8 ? 1 : note.tremoloPickingDenominator <= 16 ? 2 : 3);
        if (note.slide != SlideType::none)
            writeSlide(note.slide);
        if (note.harmonic != HarmonicType::none)
            writeHarmonic(note, track.tuningMidi[static_cast<std::size_t>(note.stringIndex)]);
        if (note.trillFret >= 0)
        {
            writeByte(note.trillFret);
            writeByte(note.trillDenominator <= 16 ? 1 : note.trillDenominator <= 32 ? 2 : 3);
        }
    }

    void writeGrace(const GraceNote& grace, int velocity)
    {
        writeByte(grace.fret);
        writeByte(dynamicOf(velocity));
        writeByte(grace.hammer ? 3 : grace.slide != SlideType::none ? 1 : 0);
        writeByte(grace.denominator >= 64 ? 1 : grace.denominator >= 32 ? 2 : 3);
        writeByte((grace.dead ? 0x01 : 0) | (grace.onBeat ? 0x02 : 0));
    }

    void writeSlide(SlideType slide)
    {
        switch (slide)
        {
            case SlideType::shift: writeByte(0x01); break;
            case SlideType::legato: writeByte(0x02); break;
            case SlideType::outDown: writeByte(0x04); break;
            case SlideType::outUp: writeByte(0x08); break;
            case SlideType::intoFromBelow: writeByte(0x10); break;
            case SlideType::intoFromAbove: writeByte(0x20); break;
            case SlideType::none: break;
        }
    }

    void writeHarmonic(const ScoreNote& note, int openString)
    {
        switch (note.harmonic)
        {
            case HarmonicType::natural: writeByte(1); break;
            case HarmonicType::artificial:
            {
                constexpr std::array<int, 12> naturals { 0, 0, 2, 2, 4, 5, 5, 7, 7, 9, 9, 11 };
                const auto pitch = (openString + note.fret) % 12;
                const auto natural = naturals[static_cast<std::size_t>(pitch)];
                writeByte(2);
                writeByte(natural);
                writeByte(pitch - natural);
                writeByte(1); // an octave up
                break;
            }
            case HarmonicType::tapped:
                writeByte(3);
                writeByte(note.fret + 12);
                break;
            case HarmonicType::pinch: writeByte(4); break;
            case HarmonicType::semi: writeByte(5); break;
            case HarmonicType::none: break;
        }
    }

    Score score_;
    std::vector<std::pair<int, int>> channels_; // main and effect channel per track
    juce::MemoryOutputStream out_;
};
} // namespace

juce::MemoryBlock writeGuitarPro5(const Score& score) { return GuitarProWriter(score).write(); }

} // namespace toanjam::formats
