// Writes MusicXML 4.0: one staff of notation per track, with string and fret on every note.
// The child order within each element is the one the schema asks for.

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

#include "formats/Readers.h"
#include "formats/ScoreTools.h"

namespace toanjam::formats
{

namespace
{
using Xml = juce::XmlElement;

juce::String toJuce(const std::string& text) { return juce::String::fromUTF8(text.data(), static_cast<int>(text.size())); }

Xml& add(Xml& parent, const char* name) { return *parent.createNewChildElement(name); }

Xml& add(Xml& parent, const char* name, const juce::String& text)
{
    auto& element = add(parent, name);
    element.addTextElement(text);
    return element;
}

Xml& add(Xml& parent, const char* name, int value) { return add(parent, name, juce::String(value)); }

struct Spelling
{
    const char* step;
    int alter;
};

Spelling spell(int pitch, bool withFlats)
{
    constexpr std::array<Spelling, 12> sharps { { { "C", 0 }, { "C", 1 }, { "D", 0 }, { "D", 1 }, { "E", 0 }, { "F", 0 },
                                                  { "F", 1 }, { "G", 0 }, { "G", 1 }, { "A", 0 }, { "A", 1 }, { "B", 0 } } };
    constexpr std::array<Spelling, 12> flats { { { "C", 0 }, { "D", -1 }, { "D", 0 }, { "E", -1 }, { "E", 0 }, { "F", 0 },
                                                 { "G", -1 }, { "G", 0 }, { "A", -1 }, { "A", 0 }, { "B", -1 }, { "B", 0 } } };
    return (withFlats ? flats : sharps)[static_cast<std::size_t>(pitch % 12)];
}

// Writes a pitch as <prefix-step>, <prefix-alter> and <prefix-octave>.
void addPitch(Xml& parent, const char* step, const char* alter, const char* octave, int pitch, bool withFlats)
{
    const auto spelling = spell(pitch, withFlats);
    add(parent, step, spelling.step);
    if (spelling.alter != 0)
        add(parent, alter, spelling.alter);
    add(parent, octave, pitch / 12 - 1);
}

juce::String percent(float fraction) { return juce::String(fraction * 100.0f, 2); }

// Number of the note a tie, hammer-on or slide leads to, per string of a voice.
struct NoteLinks
{
    std::set<const ScoreNote*> tiesOn;    // a tied note follows
    std::set<const ScoreNote*> hammersOn; // a hammered note follows
    std::set<const ScoreNote*> slidInto;  // the note before slides here
};

NoteLinks findLinks(const ScoreTrack& track, std::size_t voice)
{
    NoteLinks links;
    std::array<const ScoreNote*, 16> previous {};
    for (const auto& measure : track.measures)
        for (const auto& beat : measure.voices[voice].beats)
            for (const auto& note : beat.notes)
            {
                auto& before = previous[static_cast<std::size_t>(note.stringIndex)];
                if (before != nullptr)
                {
                    if (note.tied)
                        links.tiesOn.insert(before);
                    if (note.techniques & (Technique::hammerOn | Technique::pullOff))
                        links.hammersOn.insert(before);
                    if (before->slide == SlideType::shift || before->slide == SlideType::legato)
                        links.slidInto.insert(&note);
                }
                before = &note;
            }
    return links;
}

class PartWriter
{
public:
    PartWriter(const Score& score, const ScoreTrack& track, juce::String id)
        : score_(score)
        , track_(track)
        , id_(std::move(id))
        , links_ { findLinks(track, 0), findLinks(track, 1) }
    {
    }

    void writeListing(Xml& list)
    {
        auto& part = add(list, "score-part");
        part.setAttribute("id", id_);
        add(part, "part-name", toJuce(track_.name));

        std::set<int> keys;
        if (track_.percussion)
            for (const auto& measure : track_.measures)
                for (const auto& voice : measure.voices)
                    for (const auto& beat : voice.beats)
                        for (const auto& note : beat.notes)
                            keys.insert(note.fret);
        if (keys.empty())
            keys.insert(-1);
        for (const auto key : keys)
        {
            auto& instrument = add(part, "score-instrument");
            instrument.setAttribute("id", instrumentId(key));
            const auto* name = key < 0 ? juce::MidiMessage::getGMInstrumentName(track_.midiProgram)
                                       : juce::MidiMessage::getRhythmInstrumentName(key);
            add(instrument, "instrument-name", name != nullptr ? juce::String(name) : juce::String(key));
        }
        for (const auto key : keys)
        {
            auto& midi = add(part, "midi-instrument");
            midi.setAttribute("id", instrumentId(key));
            if (track_.percussion)
                add(midi, "midi-channel", 10);
            add(midi, "midi-program", track_.midiProgram + 1);
            if (key >= 0)
                add(midi, "midi-unpitched", key + 1);
            add(midi, "volume", juce::String(std::min(track_.volume, 1.0f) * 100.0f, 2));
            add(midi, "pan", juce::String(track_.pan * 90.0f, 2));
        }
    }

    void writeMeasures(Xml& part)
    {
        part.setAttribute("id", id_);
        for (std::size_t i = 0; i < score_.measures.size(); ++i)
        {
            auto& measure = add(part, "measure");
            measure.setAttribute("number", static_cast<int>(i) + 1);
            writeMeasure(measure, i);
        }
    }

private:
    juce::String instrumentId(int key) const { return id_ + (key < 0 ? juce::String("-I1") : "-X" + juce::String(key)); }

    void writeMeasure(Xml& measure, std::size_t index)
    {
        const auto& header = score_.measures[index];
        const auto* previous = index > 0 ? &score_.measures[index - 1] : nullptr;
        const auto startsEnding = startsAlternateEnding(score_.measures, index);
        withFlats_ = header.keySignature < 0;

        if (header.repeatOpen || startsEnding)
        {
            auto& barline = add(measure, "barline");
            barline.setAttribute("location", "left");
            if (header.repeatOpen)
                add(barline, "bar-style", juce::String("heavy-light"));
            if (startsEnding)
                writeEnding(barline, header.alternateEndings, "start");
            if (header.repeatOpen)
                add(barline, "repeat").setAttribute("direction", "forward");
        }

        writeAttributes(measure, index);
        if (!header.label.empty())
            add(add(add(measure, "direction"), "direction-type"), "rehearsal", toJuce(header.label));
        const auto tempo = score_.tempoAt(static_cast<int>(index));
        if (previous == nullptr || tempo != score_.tempoAt(static_cast<int>(index) - 1))
            writeTempo(measure, tempo);
        if (header.tripletFeel != (previous == nullptr ? TripletFeel::none : previous->tripletFeel))
            writeSwing(measure, header.tripletFeel);

        const auto& voices = track_.measures[index].voices;
        if (voices[0].beats.empty())
        {
            auto& note = add(measure, "note");
            add(note, "rest").setAttribute("measure", "yes");
            add(note, "duration", header.ticks());
            add(note, "voice", 1);
        }
        else
        {
            writeVoice(measure, 0, voices[0]);
        }
        if (!voices[1].beats.empty())
        {
            auto written = header.ticks();
            if (!voices[0].beats.empty())
            {
                written = 0;
                for (const auto& beat : voices[0].beats)
                    written += beat.duration.ticks();
            }
            add(add(measure, "backup"), "duration", written);
            writeVoice(measure, 1, voices[1]);
        }

        const auto endsEnding = header.alternateEndings != 0
                                && (index + 1 == score_.measures.size() || header.repeatCloseCount > 0
                                    || score_.measures[index + 1].alternateEndings != header.alternateEndings
                                    || startsAlternateEnding(score_.measures, index + 1));
        if (header.repeatCloseCount > 0 || endsEnding)
        {
            auto& barline = add(measure, "barline");
            barline.setAttribute("location", "right");
            if (header.repeatCloseCount > 0)
                add(barline, "bar-style", juce::String("light-heavy"));
            if (endsEnding)
                writeEnding(barline, header.alternateEndings, header.repeatCloseCount > 0 ? "stop" : "discontinue");
            if (header.repeatCloseCount > 0)
            {
                auto& repeat = add(barline, "repeat");
                repeat.setAttribute("direction", "backward");
                repeat.setAttribute("times", header.repeatCloseCount);
            }
        }
    }

    static void writeEnding(Xml& barline, std::uint32_t endings, const char* type)
    {
        juce::StringArray numbers;
        for (int i = 0; i < 32; ++i)
            if (endings & (1u << i))
                numbers.add(juce::String(i + 1));
        auto& ending = add(barline, "ending");
        ending.setAttribute("number", numbers.joinIntoString(", "));
        ending.setAttribute("type", type);
    }

    void writeAttributes(Xml& measure, std::size_t index)
    {
        const auto& header = score_.measures[index];
        const auto* previous = index > 0 ? &score_.measures[index - 1] : nullptr;
        const auto clef = track_.measures[index].clef;
        const auto newKey = previous == nullptr || header.keySignature != previous->keySignature || header.minorKey != previous->minorKey;
        const auto newTime = previous == nullptr || header.numerator != previous->numerator || header.denominator != previous->denominator;
        const auto newClef = previous == nullptr || clef != track_.measures[index - 1].clef;
        if (!newKey && !newTime && !newClef)
            return;

        auto& attributes = add(measure, "attributes");
        if (previous == nullptr)
            add(attributes, "divisions", kTicksPerQuarter);
        if (newKey)
        {
            auto& key = add(attributes, "key");
            add(key, "fifths", header.keySignature);
            add(key, "mode", juce::String(header.minorKey ? "minor" : "major"));
        }
        if (newTime)
        {
            auto& time = add(attributes, "time");
            add(time, "beats", header.numerator);
            add(time, "beat-type", header.denominator);
        }
        if (newClef)
            writeClef(attributes, clef);
        if (previous == nullptr && !track_.percussion)
        {
            auto& details = add(attributes, "staff-details");
            for (std::size_t i = 0; i < track_.tuningMidi.size(); ++i)
            {
                auto& tuning = add(details, "staff-tuning");
                tuning.setAttribute("line", static_cast<int>(i) + 1);
                addPitch(tuning, "tuning-step", "tuning-alter", "tuning-octave", track_.tuningMidi[i], false);
            }
            if (track_.capo > 0)
                add(details, "capo", track_.capo);
        }
    }

    void writeClef(Xml& attributes, Clef clef) const
    {
        auto& element = add(attributes, "clef");
        const auto write = [&](const char* sign, int line)
        {
            add(element, "sign", juce::String(sign));
            if (line > 0)
                add(element, "line", line);
        };
        switch (clef)
        {
            case Clef::treble: write("G", 2); break;
            case Clef::bass: write("F", 4); break;
            case Clef::alto: write("C", 3); break;
            case Clef::tenor: write("C", 4); break;
            case Clef::percussion: write("percussion", 0); break;
        }
        // Guitar and bass sound an octave below where they are written.
        if (clef == Clef::treble || clef == Clef::bass)
            add(element, "clef-octave-change", -1);
    }

    static void writeTempo(Xml& measure, double bpm)
    {
        auto& direction = add(measure, "direction");
        direction.setAttribute("placement", "above");
        auto& metronome = add(add(direction, "direction-type"), "metronome");
        add(metronome, "beat-unit", juce::String("quarter"));
        add(metronome, "per-minute", juce::String(bpm));
        add(direction, "sound").setAttribute("tempo", bpm);
    }

    static void writeSwing(Xml& measure, TripletFeel feel)
    {
        auto& direction = add(measure, "direction");
        add(add(direction, "direction-type"), "words", juce::String(feel == TripletFeel::none ? "Straight" : "Swing"));
        auto& swing = add(add(direction, "sound"), "swing");
        if (feel == TripletFeel::none)
        {
            add(swing, "straight");
            return;
        }
        add(swing, "first", 2);
        add(swing, "second", 1);
        add(swing, "swing-type", juce::String(feel == TripletFeel::eighth ? "eighth" : "16th"));
    }

    void writeVoice(Xml& measure, std::size_t voice, const Voice& content)
    {
        for (std::size_t i = 0; i < content.beats.size(); ++i)
        {
            const auto& beat = content.beats[i];
            if (beat.chord)
                writeChordName(measure, *beat.chord);
            if (!beat.text.empty())
                add(add(add(measure, "direction"), "direction-type"), "words", toJuce(beat.text));
            if (const auto dynamic = dynamicOf(beat.velocity); !beat.notes.empty() && dynamic != dynamics_[voice])
            {
                constexpr std::array names { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff" };
                dynamics_[voice] = dynamic;
                auto& direction = add(measure, "direction");
                add(add(add(direction, "direction-type"), "dynamics"), names[static_cast<std::size_t>(dynamic - 1)]);
                add(direction, "voice", static_cast<int>(voice) + 1);
            }

            if (beat.notes.empty())
            {
                auto& note = add(measure, "note");
                add(note, "rest");
                writeLength(note, voice, beat.duration, nullptr);
                continue;
            }
            for (const auto& note : beat.notes)
                if (note.grace)
                    writeGrace(measure, voice, note);
            for (std::size_t n = 0; n < beat.notes.size(); ++n)
                writeNote(measure, voice, beat, beat.notes[n], n == 0);
        }
    }

    void writeChordName(Xml& measure, const ScoreChord& chord) const
    {
        const auto name = toJuce(chord.name);
        auto& harmony = add(measure, "harmony");
        auto& root = add(harmony, "root");
        const auto isNamed = name.isNotEmpty() && name[0] >= 'A' && name[0] <= 'G';
        auto& step = add(root, "root-step", isNamed ? name.substring(0, 1) : juce::String("C"));
        auto rest = name.substring(isNamed ? 1 : 0);
        if (isNamed && (rest.startsWithChar('#') || rest.startsWithChar('b')))
        {
            add(root, "root-alter", rest[0] == '#' ? 1 : -1);
            rest = rest.substring(1);
        }
        if (!isNamed)
            step.setAttribute("text", "");
        add(harmony, "kind", juce::String("other")).setAttribute("text", rest);

        const auto strings = static_cast<int>(chord.frets.size());
        const auto highest = chord.frets.empty() ? -1 : *std::max_element(chord.frets.begin(), chord.frets.end());
        if (highest < 0)
            return; // a name without a diagram
        auto& frame = add(harmony, "frame");
        add(frame, "frame-strings", strings);
        add(frame, "frame-frets", std::max(4, highest - chord.baseFret + 1));
        add(frame, "first-fret", chord.baseFret);
        for (int i = 0; i < strings; ++i)
        {
            const auto index = static_cast<std::size_t>(i);
            if (chord.frets[index] < 0)
                continue;
            auto& note = add(frame, "frame-note");
            add(note, "string", strings - i);
            add(note, "fret", chord.frets[index]);
            if (index < chord.fingers.size() && chord.fingers[index] >= 0)
                add(note, "fingering", chord.fingers[index]);
        }
    }

    void writePitch(Xml& note, int stringIndex, int fret) const
    {
        if (track_.percussion)
        {
            auto& unpitched = add(note, "unpitched");
            add(unpitched, "display-step", juce::String("E"));
            add(unpitched, "display-octave", 4);
            return;
        }
        const auto pitch = track_.tuningMidi[static_cast<std::size_t>(stringIndex)] + track_.capo + fret;
        addPitch(add(note, "pitch"), "step", "alter", "octave", std::min(pitch, 127), withFlats_);
    }

    void addStringAndFret(Xml& technical, int stringIndex, int fret) const
    {
        if (track_.percussion)
            return;
        add(technical, "string", static_cast<int>(track_.tuningMidi.size()) - stringIndex);
        add(technical, "fret", fret);
    }

    static const char* typeName(int denominator)
    {
        switch (denominator)
        {
            case 1: return "whole";
            case 2: return "half";
            case 4: return "quarter";
            case 8: return "eighth";
            case 16: return "16th";
            case 32: return "32nd";
            default: return "64th";
        }
    }

    // Everything from the duration to the time modification; ties only apply to played notes.
    void writeLength(Xml& note, std::size_t voice, const Duration& duration, const ScoreNote* played) const
    {
        add(note, "duration", duration.ticks());
        if (played != nullptr)
        {
            if (played->tied)
                add(note, "tie").setAttribute("type", "stop");
            if (links_[voice].tiesOn.contains(played))
                add(note, "tie").setAttribute("type", "start");
            if (track_.percussion)
                add(note, "instrument").setAttribute("id", instrumentId(played->fret));
        }
        add(note, "voice", static_cast<int>(voice) + 1);
        add(note, "type", juce::String(typeName(duration.denominator)));
        for (int i = 0; i < duration.dots; ++i)
            add(note, "dot");
        if (duration.tupletNotes != 1 || duration.tupletSpace != 1)
        {
            auto& modification = add(note, "time-modification");
            add(modification, "actual-notes", duration.tupletNotes);
            add(modification, "normal-notes", duration.tupletSpace);
        }
    }

    void writeGrace(Xml& measure, std::size_t voice, const ScoreNote& main)
    {
        const auto& grace = *main.grace;
        auto& note = add(measure, "note");
        add(note, "grace").setAttribute(grace.onBeat ? "steal-time-following" : "steal-time-previous", "50");
        writePitch(note, main.stringIndex, grace.fret);
        if (track_.percussion)
            add(note, "instrument").setAttribute("id", instrumentId(main.fret));
        add(note, "voice", static_cast<int>(voice) + 1);
        add(note, "type", juce::String(typeName(grace.denominator)));
        if (grace.dead)
            add(note, "notehead", juce::String("x"));
        auto& notations = add(note, "notations");
        if (grace.slide != SlideType::none)
            addStartStop(notations, "slide", "start");
        auto& technical = add(notations, "technical");
        if (grace.hammer)
            addStartStop(technical, "hammer-on", "start");
        addStringAndFret(technical, main.stringIndex, grace.fret);
    }

    static void addStartStop(Xml& parent, const char* name, const char* type, int number = 1)
    {
        auto& element = add(parent, name);
        element.setAttribute("number", number);
        element.setAttribute("type", type);
    }

    void writeNote(Xml& measure, std::size_t voice, const Beat& beat, const ScoreNote& note, bool isFirst)
    {
        const auto has = [&](Technique technique) { return hasTechnique(note.techniques, technique); };
        auto& element = add(measure, "note");
        element.setAttribute("dynamics", juce::String(beat.velocity * 100.0 / 90.0, 2));
        if (!isFirst)
            add(element, "chord");
        writePitch(element, note.stringIndex, note.fret);
        writeLength(element, voice, beat.duration, &note);
        if (has(Technique::mute) || has(Technique::ghostNote))
        {
            auto& head = add(element, "notehead", juce::String(has(Technique::mute) ? "x" : "normal"));
            if (has(Technique::ghostNote))
                head.setAttribute("parentheses", "yes");
        }

        Xml notations("notations");
        writeConnections(notations, voice, note);
        writeOrnaments(notations, note);
        writeTechnical(notations, voice, beat, note, isFirst);
        writeArticulations(notations, note);
        if (beat.stroke == Stroke::down || beat.stroke == Stroke::up)
            add(notations, "arpeggiate").setAttribute("direction", beat.stroke == Stroke::down ? "up" : "down");
        if (notations.getNumChildElements() > 0)
            element.addChildElement(new Xml(notations));
        if (has(Technique::palmMute))
            add(add(element, "play"), "mute", juce::String("palm"));
    }

    void writeConnections(Xml& notations, std::size_t voice, const ScoreNote& note)
    {
        const auto addTied = [&](const char* type) { add(notations, "tied").setAttribute("type", type); };
        if (note.tied)
            addTied("stop");
        if (links_[voice].tiesOn.contains(&note))
            addTied("start");
        if (hasTechnique(note.techniques, Technique::letRing))
            addTied("let-ring");
        if (links_[voice].slidInto.contains(&note))
            addStartStop(notations, lastSlide_[voice] == SlideType::legato ? "slide" : "glissando", "stop");
        if (note.slide == SlideType::shift || note.slide == SlideType::legato)
        {
            lastSlide_[voice] = note.slide;
            addStartStop(notations, note.slide == SlideType::legato ? "slide" : "glissando", "start");
        }
        if (hasTechnique(note.techniques, Technique::legato))
            add(notations, "other-notation", juce::String("legato")).setAttribute("type", "single");
    }

    static void writeOrnaments(Xml& notations, const ScoreNote& note)
    {
        Xml ornaments("ornaments");
        if (note.trillFret >= 0)
        {
            add(ornaments, "trill-mark");
            add(ornaments, "other-ornament",
                "trill to fret " + juce::String(note.trillFret) + " in 1/" + juce::String(note.trillDenominator));
        }
        if (hasTechnique(note.techniques, Technique::vibrato))
        {
            addStartStop(ornaments, "wavy-line", "start");
            addStartStop(ornaments, "wavy-line", "stop");
        }
        if (note.tremoloPickingDenominator > 0)
        {
            const auto marks = note.tremoloPickingDenominator <= 8 ? 1 : note.tremoloPickingDenominator <= 16 ? 2 : 3;
            add(ornaments, "tremolo", marks).setAttribute("type", "single");
        }
        if (ornaments.getNumChildElements() > 0)
            notations.addChildElement(new Xml(ornaments));
    }

    void writeTechnical(Xml& notations, std::size_t voice, const Beat& beat, const ScoreNote& note, bool isFirst) const
    {
        const auto has = [&](Technique technique) { return hasTechnique(note.techniques, technique); };
        Xml technical("technical");
        if (isFirst && beat.stroke == Stroke::pickDown)
            add(technical, "down-bow");
        if (isFirst && beat.stroke == Stroke::pickUp)
            add(technical, "up-bow");
        if (note.harmonic != HarmonicType::none)
        {
            add(add(technical, "harmonic"), note.harmonic == HarmonicType::natural ? "natural" : "artificial");
            const auto* kind = note.harmonic == HarmonicType::tapped  ? "tapped harmonic"
                               : note.harmonic == HarmonicType::pinch ? "pinch harmonic"
                               : note.harmonic == HarmonicType::semi  ? "semi harmonic"
                                                                      : nullptr;
            if (kind != nullptr)
                add(technical, "other-technical", juce::String(kind));
        }
        if (note.leftHandFinger >= 0)
            add(technical, "fingering", note.leftHandFinger);
        addStringAndFret(technical, note.stringIndex, note.fret);
        if (has(Technique::hammerOn) || has(Technique::pullOff))
            addStartStop(technical, has(Technique::hammerOn) ? "hammer-on" : "pull-off", "stop");
        if (links_[voice].hammersOn.contains(&note))
            addStartStop(technical, "hammer-on", "start");
        writeCurve(technical, note.bend, false);
        writeCurve(technical, note.tremoloBar, true);
        if (has(Technique::tap))
            add(technical, "tap");
        if (has(Technique::slap))
            add(technical, "other-technical", juce::String("slap"));
        if (has(Technique::pop))
            add(technical, "other-technical", juce::String("pop"));
        if (technical.getNumChildElements() > 0)
            notations.addChildElement(new Xml(technical));
    }

    // One <bend> per change of level, timed as percentages of the note.
    static void writeCurve(Xml& technical, const std::vector<CurvePoint>& curve, bool withBar)
    {
        const auto addBend = [&](float level, float from, float to, const char* kind)
        {
            auto& bend = add(technical, "bend");
            bend.setAttribute("first-beat", percent(from));
            bend.setAttribute("last-beat", percent(to));
            add(bend, "bend-alter", juce::String(level, 2));
            if (kind != nullptr)
                add(bend, kind);
            if (withBar)
                add(bend, "with-bar");
        };
        if (!curve.empty() && curve.front().semitones != 0.0f)
            addBend(curve.front().semitones, 0.0f, 0.0f, "pre-bend");
        for (std::size_t i = 1; i < curve.size(); ++i)
            if (curve[i].semitones != curve[i - 1].semitones)
                addBend(curve[i].semitones, curve[i - 1].position, curve[i].position,
                        std::abs(curve[i].semitones) < std::abs(curve[i - 1].semitones) ? "release" : nullptr);
    }

    static void writeArticulations(Xml& notations, const ScoreNote& note)
    {
        const auto has = [&](Technique technique) { return hasTechnique(note.techniques, technique); };
        Xml articulations("articulations");
        if (has(Technique::accent))
            add(articulations, "accent");
        if (has(Technique::heavyAccent))
            add(articulations, "strong-accent");
        if (has(Technique::staccato))
            add(articulations, "staccato");
        if (note.slide == SlideType::intoFromBelow)
            add(articulations, "scoop");
        if (note.slide == SlideType::intoFromAbove)
            add(articulations, "plop");
        if (note.slide == SlideType::outUp)
            add(articulations, "doit");
        if (note.slide == SlideType::outDown)
            add(articulations, "falloff");
        if (has(Technique::fadeIn))
            add(articulations, "other-articulation", juce::String("fade in"));
        if (has(Technique::fadeOut))
            add(articulations, "other-articulation", juce::String("fade out"));
        if (articulations.getNumChildElements() > 0)
            notations.addChildElement(new Xml(articulations));
    }

    const Score& score_;
    const ScoreTrack& track_;
    const juce::String id_;
    const std::array<NoteLinks, 2> links_;
    std::array<int, 2> dynamics_ {};
    std::array<SlideType, 2> lastSlide_ {};
    bool withFlats_ = false;
};
} // namespace

juce::MemoryBlock writeMusicXml(const Score& score)
{
    Xml root("score-partwise");
    root.setAttribute("version", "4.0");
    add(add(root, "work"), "work-title", toJuce(score.title));
    auto& identification = add(root, "identification");
    if (!score.author.empty())
        add(identification, "creator", toJuce(score.author)).setAttribute("type", "composer");
    if (!score.artist.empty())
        add(identification, "creator", toJuce(score.artist)).setAttribute("type", "artist");
    add(add(identification, "encoding"), "software", juce::String("ToanJam"));
    if (!score.album.empty() || !score.comments.empty())
    {
        auto& miscellaneous = add(identification, "miscellaneous");
        if (!score.album.empty())
            add(miscellaneous, "miscellaneous-field", toJuce(score.album)).setAttribute("name", "album");
        if (!score.comments.empty())
            add(miscellaneous, "miscellaneous-field", toJuce(score.comments)).setAttribute("name", "comments");
    }

    auto& list = add(root, "part-list");
    std::vector<PartWriter> parts;
    parts.reserve(score.tracks.size());
    for (const auto& track : score.tracks)
    {
        parts.emplace_back(score, track, "P" + juce::String(static_cast<int>(parts.size()) + 1));
        parts.back().writeListing(list);
    }
    for (auto& part : parts)
        part.writeMeasures(add(root, "part"));

    Xml::TextFormat format;
    format.dtd = "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" "
                 "\"http://www.musicxml.org/dtds/partwise.dtd\">";
    format.newLineChars = "\n";
    format.lineWrapLength = 100000;
    juce::MemoryOutputStream out;
    root.writeTo(out, format);
    return out.getMemoryBlock();
}

} // namespace toanjam::formats
