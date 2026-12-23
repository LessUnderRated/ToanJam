// The score.gpif XML inside Guitar Pro 6, 7 and 8 files. Element meanings follow TuxGuitar
// (LGPL-2.1, Julian Gabriel Casadesus and contributors) and Power Tab Editor 2 (GPL-3.0,
// Cameron White); the audio track fields are those documented by alphaTab.

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "formats/FretChooser.h"
#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"
#include "formats/UntrustedText.h"
#include "score/PlayOrder.h"

namespace toanjam::formats
{

namespace
{
constexpr int kDrumChannel = 9;
constexpr double kAudioFrameRate = 44100.0; // whatever the audio file itself uses

// Guitar Pro 6 names a drum sound by element and variation; these are the GM keys.
constexpr std::array<std::array<int, 3>, 17> kDrumElements { {
    { 36, 36, 36 }, { 38, 38, 37 }, { 56, 56, 56 }, { 56, 56, 56 }, { 56, 56, 56 }, { 41, 41, 41 },
    { 43, 43, 43 }, { 45, 45, 45 }, { 47, 47, 47 }, { 50, 50, 50 }, { 42, 46, 46 }, { 44, 44, 44 },
    { 49, 49, 49 }, { 57, 57, 57 }, { 55, 55, 55 }, { 51, 59, 53 }, { 52, 52, 52 },
} };

using ElementMap = std::unordered_map<int, const juce::XmlElement*>;

ElementMap indexById(const juce::XmlElement& root, const char* list, const char* item)
{
    ElementMap result;
    if (const auto* parent = root.getChildByName(list))
        for (const auto* child : parent->getChildWithTagNameIterator(item))
            result.emplace(child->getIntAttribute("id"), child);
    return result;
}

const juce::XmlElement* find(const ElementMap& map, int id)
{
    const auto found = map.find(id);
    return found == map.end() ? nullptr : found->second;
}

// Calls visit(name, property) for each <Property> of an element.
template <typename Visit>
void forEachProperty(const juce::XmlElement& element, Visit visit)
{
    if (const auto* properties = element.getChildByName("Properties"))
        for (const auto* property : properties->getChildWithTagNameIterator("Property"))
            visit(property->getStringAttribute("name"), *property);
}

// A bend or tremolo bar movement: three levels and the offsets at which each is reached.
struct Movement
{
    bool present = false;
    double origin = 0.0, middle = 0.0, destination = 0.0;
    double originOffset = 0.0, destinationOffset = 100.0;
    std::optional<double> middleOffset1, middleOffset2;

    // Takes "OriginValue", "MiddleOffset1" and so on.
    void set(const juce::String& field, double value)
    {
        if (field == "OriginValue") origin = value;
        else if (field == "MiddleValue") middle = value;
        else if (field == "DestinationValue") destination = value;
        else if (field == "OriginOffset") originOffset = value;
        else if (field == "MiddleOffset1") middleOffset1 = value;
        else if (field == "MiddleOffset2") middleOffset2 = value;
        else if (field == "DestinationOffset") destinationOffset = value;
    }

    std::vector<CurvePoint> curve() const
    {
        std::vector<CurvePoint> points;
        if (!present)
            return points;
        const auto add = [&](double offset, double value)
        {
            const CurvePoint point { static_cast<float>(offset / 100.0), static_cast<float>(value / 50.0) };
            const auto before = points.empty() ? 0.0f : points.back().position;
            if (points.empty() || point.position > before
                || (point.position == before && point.semitones != points.back().semitones))
                points.push_back(point);
        };
        add(0.0, origin);
        add(originOffset, origin);
        // The editor writes 12 for a middle point that was never moved.
        if (const auto offset = middleOffset1.value_or(50.0); offset != 12.0)
            add(offset, middle);
        if (const auto offset = middleOffset2.value_or(50.0); offset != 12.0)
            add(offset, middle);
        add(destinationOffset, destination);
        add(100.0, destination);
        removeStraightPoints(points);
        return points;
    }

private:
    // Drops points on the straight line between their neighbours.
    static void removeStraightPoints(std::vector<CurvePoint>& points)
    {
        for (std::size_t i = 1; i + 1 < points.size();)
        {
            const auto& a = points[i - 1];
            const auto& b = points[i];
            const auto& c = points[i + 1];
            const auto span = c.position - a.position;
            const auto expected = span > 0.0f ? a.semitones + (c.semitones - a.semitones) * (b.position - a.position) / span
                                              : b.semitones + 1.0f;
            if (std::abs(expected - b.semitones) < 0.02f)
                points.erase(points.begin() + static_cast<std::ptrdiff_t>(i));
            else
                ++i;
        }
    }
};

int velocityFromName(const juce::String& name)
{
    static const juce::StringArray names { "PPP", "PP", "P", "MP", "MF", "F", "FF", "FFF" };
    const auto index = names.indexOf(name);
    return velocityOf(index < 0 ? 6 : index + 1);
}

int fingerFromName(const juce::String& name)
{
    static const juce::StringArray thumbToLittle { "P", "I", "M", "A", "C" };
    return thumbToLittle.indexOf(name);
}

class GpifReader
{
public:
    GpifReader(const juce::XmlElement& root, const ImportSource& source, const AssetLoader& loadAsset, Warnings& warnings)
        : root_(root)
        , source_(source)
        , loadAsset_(loadAsset)
        , warnings_(warnings)
        , bars_(indexById(root, "Bars", "Bar"))
        , voices_(indexById(root, "Voices", "Voice"))
        , beats_(indexById(root, "Beats", "Beat"))
        , notes_(indexById(root, "Notes", "Note"))
    {
    }

    Score read()
    {
        readInfo();
        readRhythms();
        readTracks();
        readMeasures();
        readTempos();
        extendAlternateEndings(score_.measures);
        readBackingTrack();
        for (auto& track : score_.tracks)
        {
            if (track.percussion)
                makePercussion(track);
            resolveTiedFrets(track);
            moveHammersToTargets(track);
            track.role = guessRole(track);
        }
        return std::move(score_);
    }

private:
    // One per ScoreTrack: a Guitar Pro track with two staves becomes two tracks.
    struct Staff
    {
        std::vector<int> articulations; // drum key per articulation
        std::unordered_map<int, ScoreChord> chords;
    };

    struct PendingGrace
    {
        int stringIndex = 0;
        GraceNote grace;
    };

    void readInfo()
    {
        const auto* info = root_.getChildByName("Score");
        if (info == nullptr)
            return;
        const auto text = [&](const char* name) { return childText(*info, name).toStdString(); };
        score_.title = text("Title");
        score_.artist = text("Artist");
        score_.album = text("Album");
        const auto words = text("Words");
        const auto music = text("Music");
        score_.author = words.empty() ? music : music.empty() || music == words ? words : words + ", " + music;
        if (score_.author.empty())
            score_.author = text("WordsAndMusic");
        score_.comments = text("Notices");
        appendLine(score_.comments, "Subtitle", text("SubTitle"));
        appendLine(score_.comments, "Copyright", text("Copyright"));
        appendLine(score_.comments, "Tabbed by", text("Tabber"));
        appendLine(score_.comments, "Instructions", text("Instructions"));
    }

    void readRhythms()
    {
        static const juce::StringArray values { "Whole", "Half", "Quarter", "Eighth", "16th", "32nd", "64th", "128th", "256th" };
        for (const auto& [id, element] : indexById(root_, "Rhythms", "Rhythm"))
        {
            const auto value = values.indexOf(childText(*element, "NoteValue"));
            if (value < 0)
                throw FormatError("The file is damaged");
            const auto* dot = element->getChildByName("AugmentationDot");
            auto notes = 1;
            auto space = 1;
            for (const auto* name : { "PrimaryTuplet", "SecondaryTuplet" })
                if (const auto* tuplet = element->getChildByName(name))
                {
                    notes *= std::clamp(tuplet->getIntAttribute("num", 1), 1, 64);
                    space *= std::clamp(tuplet->getIntAttribute("den", 1), 1, 64);
                }
            rhythms_[id] = makeDuration(1 << value, dot != nullptr ? dot->getIntAttribute("count", 1) : 0, notes, space);
        }
    }

    void readTracks()
    {
        const auto* list = root_.getChildByName("Tracks");
        if (list == nullptr)
            return;
        for (const auto* element : list->getChildWithTagNameIterator("Track"))
        {
            auto track = readTrack(*element);
            const auto* staves = element->getChildByName("Staves");
            if (staves == nullptr)
            {
                // Guitar Pro 6 only shows a second staff in the name of the instrument.
                const auto* instrument = element->getChildByName("Instrument");
                addStaff(track, *element, *element);
                if (instrument != nullptr && instrument->getStringAttribute("ref").endsWith("-gs"))
                {
                    track.name += " (2)";
                    addStaff(track, *element, *element);
                }
                continue;
            }
            auto number = 0;
            for (const auto* staff : staves->getChildWithTagNameIterator("Staff"))
            {
                auto copy = track;
                if (++number > 1)
                    copy.name += " (" + std::to_string(number) + ")";
                addStaff(std::move(copy), *element, *staff);
            }
        }
    }

    ScoreTrack readTrack(const juce::XmlElement& element)
    {
        ScoreTrack track;
        track.name = childText(element, "Name").replaceCharacters("\r\n", "  ").toStdString();
        if (const auto rgb = parseInts(childText(element, "Color")); rgb.size() == 3)
            track.colourArgb = juce::Colour(static_cast<juce::uint8>(rgb[0]), static_cast<juce::uint8>(rgb[1]),
                                            static_cast<juce::uint8>(rgb[2])).getARGB();
        track.muted = childText(element, "PlaybackState") == "Mute";

        if (const auto* midi = element.getChildByName("GeneralMidi"))
        {
            track.midiProgram = childInt(*midi, "Program");
            track.percussion = midi->getStringAttribute("table") == "Percussion"
                               || childInt(*midi, "PrimaryChannel", -1) == kDrumChannel;
        }
        if (const auto* sounds = element.getChildByName("Sounds"))
            if (const auto* sound = sounds->getChildByName("Sound"))
                if (const auto* midi = sound->getChildByName("MIDI"))
                    track.midiProgram = childInt(*midi, "Program");
        if (const auto* connection = element.getChildByName("MidiConnection"))
            track.percussion = childInt(*connection, "PrimaryChannel", -1) == kDrumChannel;
        if (const auto* instrument = element.getChildByName("InstrumentSet"))
            track.percussion = track.percussion || childText(*instrument, "Type") == "drumKit";

        if (const auto* rse = element.getChildByName("RSE"))
            if (const auto* strip = rse->getChildByName("ChannelStrip"))
            {
                const auto values = juce::StringArray::fromTokens(childText(*strip, "Parameters"), " ", {});
                if (values.size() > 12)
                {
                    track.pan = values[11].getFloatValue() * 2.0f - 1.0f;
                    track.volume = values[12].getFloatValue();
                }
            }

        if (const auto* automations = element.getChildByName("Automations"))
            for (const auto* automation : automations->getChildWithTagNameIterator("Automation"))
                if (childInt(*automation, "Bar") > 0 || childText(*automation, "Position").getDoubleValue() > 0.0)
                    warnings_.lost("instrument, volume and pan changes during the song");
        if (const auto* lyrics = element.getChildByName("Lyrics"))
            for (const auto* line : lyrics->getChildWithTagNameIterator("Line"))
                appendLine(score_.comments, "Lyrics", childText(*line, "Text").toStdString());
        return track;
    }

    void addStaff(ScoreTrack track, const juce::XmlElement& trackElement, const juce::XmlElement& staffElement)
    {
        Staff staff;
        track.tuningMidi.clear();
        forEachProperty(staffElement, [&](const juce::String& name, const juce::XmlElement& property)
        {
            if (name == "Tuning")
                track.tuningMidi = parseInts(childText(property, "Pitches"));
            else if (name == "CapoFret")
                track.capo = childInt(property, "Fret");
            else if (name == "PartialCapoFret" && childInt(property, "Fret") > 0)
                warnings_.lost("partial capo");
            else if (name == "DiagramCollection" || name == "ChordCollection")
                readChords(property, staff);
        });
        if (track.percussion)
        {
            track.tuningMidi.assign(std::max<std::size_t>(6, track.tuningMidi.size()), 0);
            readArticulations(trackElement, staff);
        }
        else if (track.tuningMidi.empty())
        {
            track.tuningMidi = ScoreTrack().tuningMidi;
        }
        score_.tracks.push_back(std::move(track));
        staves_.push_back(std::move(staff));
    }

    static void readArticulations(const juce::XmlElement& trackElement, Staff& staff)
    {
        const auto* instrument = trackElement.getChildByName("InstrumentSet");
        const auto* elements = instrument != nullptr ? instrument->getChildByName("Elements") : nullptr;
        if (elements == nullptr)
            return;
        for (const auto* element : elements->getChildWithTagNameIterator("Element"))
            if (const auto* articulations = element->getChildByName("Articulations"))
                for (const auto* articulation : articulations->getChildWithTagNameIterator("Articulation"))
                    staff.articulations.push_back(childInt(*articulation, "OutputMidiNumber"));
    }

    static void readChords(const juce::XmlElement& collection, Staff& staff)
    {
        const auto* items = collection.getChildByName("Items");
        if (items == nullptr)
            return;
        for (const auto* item : items->getChildWithTagNameIterator("Item"))
        {
            ScoreChord chord;
            chord.name = item->getStringAttribute("name").toStdString();
            if (const auto* diagram = item->getChildByName("Diagram"))
            {
                const auto strings = static_cast<std::size_t>(std::clamp(diagram->getIntAttribute("stringCount"), 0, 16));
                const auto baseFret = diagram->getIntAttribute("baseFret");
                chord.baseFret = baseFret + 1;
                chord.frets.assign(strings, -1);
                for (const auto* fret : diagram->getChildWithTagNameIterator("Fret"))
                    if (const auto string = static_cast<std::size_t>(fret->getIntAttribute("string", -1)); string < strings)
                        chord.frets[string] = fret->getIntAttribute("fret") + baseFret;
                if (const auto* fingering = diagram->getChildByName("Fingering"))
                    readFingering(*fingering, strings, chord);
            }
            staff.chords.emplace(item->getIntAttribute("id"), std::move(chord));
        }
    }

    static void readFingering(const juce::XmlElement& fingering, std::size_t strings, ScoreChord& chord)
    {
        static const juce::StringArray names { "Thumb", "Index", "Middle", "Ring", "Pinky" };
        std::vector<int> fingers(strings, -1);
        for (const auto* position : fingering.getChildWithTagNameIterator("Position"))
            if (const auto string = static_cast<std::size_t>(position->getIntAttribute("string", -1)); string < strings)
                fingers[string] = names.indexOf(position->getStringAttribute("finger"));
        if (std::any_of(fingers.begin(), fingers.end(), [](int finger) { return finger >= 0; }))
            chord.fingers = std::move(fingers);
    }

    void readMeasures()
    {
        const auto* list = root_.getChildByName("MasterBars");
        if (list == nullptr)
            return;
        for (const auto* element : list->getChildWithTagNameIterator("MasterBar"))
        {
            masterBars_.push_back(parseInts(childText(*element, "Bars")));
            score_.measures.push_back(readHeader(*element));
        }
        checkScoreSize(static_cast<std::int64_t>(score_.measures.size()), static_cast<std::int64_t>(score_.tracks.size()));

        for (std::size_t t = 0; t < score_.tracks.size(); ++t)
        {
            auto& track = score_.tracks[t];
            track.measures.resize(score_.measures.size());
            for (std::size_t m = 0; m < score_.measures.size(); ++m)
                if (const auto* bar = barFor(m, t))
                    readBar(*bar, t, m);
        }

        const auto* master = root_.getChildByName("MasterTrack");
        if (master != nullptr && master->getChildByName("Anacrusis") != nullptr)
            alignPickup();
    }

    MeasureHeader readHeader(const juce::XmlElement& element)
    {
        MeasureHeader header;
        if (const auto time = parseInts(childText(element, "Time"), "/"); time.size() == 2)
            setTimeSignature(header, time[0], time[1]);
        if (const auto* key = element.getChildByName("Key"))
        {
            header.keySignature = childInt(*key, "AccidentalCount");
            header.minorKey = childText(*key, "Mode") == "Minor";
        }
        const auto feel = childText(element, "TripletFeel");
        if (feel == "Triplet8th")
            header.tripletFeel = TripletFeel::eighth;
        else if (feel == "Triplet16th")
            header.tripletFeel = TripletFeel::sixteenth;
        else if (feel.isNotEmpty() && feel != "NoTripletFeel")
            warnings_.lost("dotted and Scottish swing feels");

        if (const auto* repeat = element.getChildByName("Repeat"))
        {
            header.repeatOpen = repeat->getStringAttribute("start") == "true";
            if (repeat->getStringAttribute("end") == "true")
                header.repeatCloseCount = std::max(1, repeat->getIntAttribute("count", 2));
        }
        for (const auto ending : parseInts(childText(element, "AlternateEndings")))
            if (ending >= 1 && ending <= 32)
                header.alternateEndings |= 1u << (ending - 1);
        if (const auto* section = element.getChildByName("Section"))
        {
            const auto letter = childText(*section, "Letter");
            const auto text = childText(*section, "Text").replaceCharacters("\r\n", "  ");
            header.label = (letter.isEmpty() ? text : text.isEmpty() ? letter : letter + ": " + text).toStdString();
        }
        if (element.getChildByName("Directions") != nullptr)
            warnings_.lost("jumps such as D.S. and Coda");
        if (element.getChildByName("Fermatas") != nullptr)
            warnings_.lost("fermatas");
        if (element.getChildByName("FreeTime") != nullptr)
            warnings_.lost("free time");
        return header;
    }

    // The bar a staff plays in a measure, following "repeat the last bar" marks back.
    const juce::XmlElement* barFor(std::size_t measure, std::size_t staff) const
    {
        for (;;)
        {
            const auto& ids = masterBars_[measure];
            const auto* bar = staff < ids.size() ? find(bars_, ids[staff]) : nullptr;
            const auto mark = bar != nullptr ? childText(*bar, "SimileMark") : juce::String();
            const std::size_t back = mark == "Simple" ? 1 : mark == "FirstOfDouble" || mark == "SecondOfDouble" ? 2 : 0;
            if (back == 0 || back > measure)
                return bar;
            measure -= back;
        }
    }

    void readBar(const juce::XmlElement& bar, std::size_t trackIndex, std::size_t measureIndex)
    {
        auto& track = score_.tracks[trackIndex];
        auto& measure = track.measures[measureIndex];
        const auto clef = childText(bar, "Clef");
        measure.clef = track.percussion || clef == "Neutral" ? Clef::percussion
                       : clef == "F4"                        ? Clef::bass
                       : clef == "C3"                        ? Clef::alto
                       : clef == "C4"                        ? Clef::tenor
                                                             : Clef::treble;

        const auto ids = parseInts(childText(bar, "Voices"));
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            const auto* element = ids[i] >= 0 ? find(voices_, ids[i]) : nullptr;
            if (element == nullptr)
                continue;
            // Voices three and four take the place of an unused first or second voice.
            auto slot = i;
            if (i >= 2)
                slot = measure.voices[0].beats.empty() ? 0 : measure.voices[1].beats.empty() ? 1 : 2;
            if (slot >= 2)
                warnings_.lost("third and fourth voices");
            else
                measure.voices[slot] = readVoice(*element, trackIndex);
        }
    }

    Voice readVoice(const juce::XmlElement& element, std::size_t trackIndex)
    {
        Voice voice;
        std::vector<PendingGrace> graces;
        for (const auto id : parseInts(childText(element, "Beats")))
        {
            const auto* beatElement = find(beats_, id);
            if (beatElement == nullptr)
                continue;
            if (++beatCount_ > kMaxBeats)
                throw FormatError("The file is too large");
            auto beat = readBeat(*beatElement, trackIndex);

            const auto graceType = childText(*beatElement, "GraceNotes");
            if (graceType.isNotEmpty())
            {
                if (!graces.empty())
                    warnings_.lost("runs of several grace notes");
                graces = asGraces(beat, graceType == "OnBeat");
                continue;
            }
            for (const auto& pending : graces)
            {
                const auto target = std::find_if(beat.notes.begin(), beat.notes.end(), [&](const ScoreNote& note)
                {
                    return note.stringIndex == pending.stringIndex;
                });
                if (target == beat.notes.end())
                    warnings_.lost("grace notes on another string than the note they lead to");
                else
                    target->grace = pending.grace;
            }
            graces.clear();
            voice.beats.push_back(std::move(beat));
        }
        return voice;
    }

    static std::vector<PendingGrace> asGraces(const Beat& beat, bool onBeat)
    {
        std::vector<PendingGrace> result;
        for (const auto& note : beat.notes)
        {
            GraceNote grace;
            grace.fret = note.fret;
            grace.denominator = std::max(16, beat.duration.denominator);
            grace.onBeat = onBeat;
            grace.dead = hasTechnique(note.techniques, Technique::mute);
            if (note.slide == SlideType::shift || note.slide == SlideType::legato)
                grace.slide = note.slide;
            grace.hammer = hasTechnique(note.techniques, Technique::hammerOn);
            result.push_back({ note.stringIndex, grace });
        }
        return result;
    }

    Beat readBeat(const juce::XmlElement& element, std::size_t trackIndex)
    {
        Beat beat;
        const auto* rhythm = element.getChildByName("Rhythm");
        const auto duration = rhythms_.find(rhythm != nullptr ? rhythm->getIntAttribute("ref") : -1);
        if (duration == rhythms_.end())
            throw FormatError("The file is damaged");
        beat.duration = duration->second;
        beat.text = childText(element, "FreeText").toStdString();
        const auto& staff = staves_[trackIndex];
        if (element.getChildByName("Chord") != nullptr)
            if (const auto chord = staff.chords.find(childInt(element, "Chord", -1)); chord != staff.chords.end())
                beat.chord = chord->second;

        std::uint32_t techniques = 0;
        Movement bar;
        forEachProperty(element, [&](const juce::String& name, const juce::XmlElement& property)
        {
            if (name == "Brush")
                beat.stroke = childText(property, "Direction") == "Up" ? Stroke::up : Stroke::down;
            else if (name == "PickStroke" && beat.stroke == Stroke::none)
                beat.stroke = childText(property, "Direction") == "Up" ? Stroke::pickUp : Stroke::pickDown;
            else if (name == "Slapped")
                techniques |= Technique::slap;
            else if (name == "Popped")
                techniques |= Technique::pop;
            else if (name == "VibratoWTremBar")
                techniques |= Technique::vibrato;
            else if (name == "WhammyBar")
                bar.present = true;
            else if (name.startsWith("WhammyBar"))
                bar.set(name.substring(9), childText(property, "Float").getDoubleValue());
            else if (name == "Rasgueado")
                warnings_.lost("rasgueado");
        });
        if (const auto* whammy = element.getChildByName("Whammy"))
        {
            bar.present = true;
            for (const auto* field : { "origin", "middle", "destination" })
                bar.set(juce::String(field).substring(0, 1).toUpperCase() + juce::String(field).substring(1) + "Value",
                        whammy->getDoubleAttribute(juce::String(field) + "Value"));
            for (const auto* field : { "originOffset", "middleOffset1", "middleOffset2", "destinationOffset" })
                if (whammy->hasAttribute(field))
                    bar.set(juce::String(field).substring(0, 1).toUpperCase() + juce::String(field).substring(1),
                            whammy->getDoubleAttribute(field));
        }
        if (const auto arpeggio = childText(element, "Arpeggio"); arpeggio.isNotEmpty())
            beat.stroke = arpeggio == "Up" ? Stroke::up : Stroke::down;
        const auto fade = childText(element, "Fadding");
        if (fade == "FadeIn" || fade == "VolumeSwell")
            techniques |= Technique::fadeIn;
        if (fade == "FadeOut" || fade == "VolumeSwell")
            techniques |= Technique::fadeOut;
        if (const auto* legato = element.getChildByName("Legato"); legato != nullptr && legato->getStringAttribute("origin") == "true")
            techniques |= Technique::legato;
        if (element.getChildByName("Ottavia") != nullptr)
            warnings_.lost("octave marks (8va)");
        const auto tremolo = parseInts(childText(element, "Tremolo"), "/");
        beat.velocity = velocityFromName(childText(element, "Dynamic"));

        const auto barCurve = bar.curve();
        for (const auto id : parseInts(childText(element, "Notes")))
        {
            const auto* noteElement = find(notes_, id);
            if (noteElement == nullptr)
                continue;
            ScoreNote note;
            note.techniques = techniques;
            note.tremoloBar = barCurve;
            if (tremolo.size() == 2 && tremolo[1] > 0)
                note.tremoloPickingDenominator = 4 * std::min(tremolo[1], 16);
            readNote(*noteElement, trackIndex, beat, std::move(note));
        }
        if (beat.notes.empty() && !barCurve.empty())
            warnings_.lost("tremolo bar on rests");
        return beat;
    }

    void readNote(const juce::XmlElement& element, std::size_t trackIndex, Beat& beat, ScoreNote note)
    {
        const auto& track = score_.tracks[trackIndex];
        auto string = -1, fret = -1, midi = -1, tone = -1, octave = -1, drumElement = -1, variation = 0;
        Movement bend;
        forEachProperty(element, [&](const juce::String& name, const juce::XmlElement& property)
        {
            if (name == "String") string = childInt(property, "String");
            else if (name == "Fret") fret = childInt(property, "Fret");
            else if (name == "Midi") midi = childInt(property, "Number");
            else if (name == "Tone") tone = childInt(property, "Step");
            else if (name == "Octave") octave = childInt(property, "Number");
            else if (name == "Element") drumElement = childInt(property, "Element");
            else if (name == "Variation") variation = childInt(property, "Variation");
            else if (name == "PalmMuted") note.techniques |= Technique::palmMute;
            else if (name == "Muted") note.techniques |= Technique::mute;
            else if (name == "Tapped" || name == "LeftHandTapped") note.techniques |= Technique::tap;
            else if (name == "HopoOrigin") note.techniques |= Technique::hammerOn; // until moveHammersToTargets
            else if (name == "Slide") note.slide = slideFromFlags(childInt(property, "Flags"));
            else if (name == "HarmonicType") note.harmonic = harmonicFromName(childText(property, "HType"));
            else if (name == "HarmonicFret") noteTouchPoint(childText(property, "HFret").getDoubleValue());
            else if (name == "Bended") bend.present = true;
            else if (name.startsWith("Bend")) bend.set(name.substring(4), childText(property, "Float").getDoubleValue());
        });
        note.bend = bend.curve();

        if (const auto* tie = element.getChildByName("Tie"))
            note.tied = tie->getStringAttribute("destination") == "true";
        if (childText(element, "AntiAccent") == "Normal")
            note.techniques |= Technique::ghostNote;
        const auto accent = childInt(element, "Accent");
        if (accent & 0x03)
            note.techniques |= Technique::staccato;
        if (accent & 0x04)
            note.techniques |= Technique::heavyAccent;
        if (accent & 0x08)
            note.techniques |= Technique::accent;
        if (accent & 0x10)
            warnings_.lost("tenuto");
        if (element.getChildByName("Vibrato") != nullptr)
            note.techniques |= Technique::vibrato;
        if (element.getChildByName("LetRing") != nullptr)
            note.techniques |= Technique::letRing;
        note.leftHandFinger = fingerFromName(childText(element, "LeftFingering"));
        if (element.getChildByName("RightFingering") != nullptr)
            warnings_.lost("right hand fingering");
        if (element.getChildByName("Ornament") != nullptr)
            warnings_.lost("turns and mordents");

        if (track.percussion)
        {
            note.fret = drumKey(element, staves_[trackIndex], drumElement, variation, midi, fret);
            note.stringIndex = string;
            flagDetails(note);
            beat.notes.push_back(std::move(note));
            return;
        }

        if (midi < 0 && tone >= 0 && octave >= 0)
            midi = tone + 12 * octave - 12;
        if (string >= 0 && fret >= 0)
        {
            note.stringIndex = string;
            note.fret = fret;
        }
        else if (!placePitch(beat, track, midi, note))
        {
            warnings_.lost("notes below the lowest string");
            return;
        }
        if (const auto trill = childInt(element, "Trill"); trill > 0)
        {
            const auto open = string >= 0 && string < static_cast<int>(track.tuningMidi.size())
                                  ? track.tuningMidi[static_cast<std::size_t>(string)] + track.capo
                                  : midi - fret;
            note.trillFret = std::max(0, note.fret + trill - (midi >= 0 ? midi : open + note.fret));
            note.trillDenominator = trillSpeed(element);
        }
        flagDetails(note);
        beat.notes.push_back(std::move(note));
    }

    static int trillSpeed(const juce::XmlElement& note)
    {
        const auto* properties = note.getChildByName("XProperties");
        const auto* speed = properties != nullptr ? properties->getChildByAttribute("id", "688062467") : nullptr;
        const auto ticks = speed != nullptr ? childInt(*speed, "Int") : 0; // 480 to a quarter note
        return ticks <= 0 ? 32 : std::clamp(1920 / ticks, 8, 128);
    }

    static int drumKey(const juce::XmlElement& element, const Staff& staff, int drumElement, int variation, int midi, int fret)
    {
        const auto articulation = childInt(element, "InstrumentArticulation", -1);
        if (articulation >= 0 && articulation < static_cast<int>(staff.articulations.size()))
            if (const auto key = staff.articulations[static_cast<std::size_t>(articulation)]; key > 0)
                return key;
        if (drumElement >= 0 && drumElement < static_cast<int>(kDrumElements.size()))
            return kDrumElements[static_cast<std::size_t>(drumElement)][static_cast<std::size_t>(std::clamp(variation, 0, 2))];
        return midi > 0 ? midi : std::max(0, fret);
    }

    SlideType slideFromFlags(int flags)
    {
        constexpr std::array<SlideType, 6> types { SlideType::shift,         SlideType::legato,
                                                   SlideType::outDown,       SlideType::outUp,
                                                   SlideType::intoFromBelow, SlideType::intoFromAbove };
        if (flags >= 0x40)
            warnings_.lost("pick scrapes");
        flags &= 0x3f;
        if ((flags & (flags - 1)) != 0)
            warnings_.lost("second slide on the same note");
        for (std::size_t i = 0; i < types.size(); ++i)
            if (flags & (1 << i))
                return types[i];
        return SlideType::none;
    }

    HarmonicType harmonicFromName(const juce::String& name)
    {
        if (name == "Natural")
            return HarmonicType::natural;
        if (name == "Artificial")
            return HarmonicType::artificial;
        if (name == "Tap")
            return HarmonicType::tapped;
        if (name == "Pinch")
            return HarmonicType::pinch;
        if (name == "Semi")
            return HarmonicType::semi;
        if (name == "Feedback")
        {
            warnings_.add("Feedback harmonics became pinch harmonics");
            return HarmonicType::pinch;
        }
        return HarmonicType::none;
    }

    void noteTouchPoint(double fret)
    {
        if (fret != 0.0 && fret != 12.0)
            warnings_.lost("touch point of artificial harmonics");
    }

    // A pickup is written as a short first measure. Resting before it keeps it against the bar line.
    void alignPickup()
    {
        for (auto& track : score_.tracks)
            for (auto& voice : track.measures.front().voices)
            {
                const auto missing = score_.measures.front().ticks() - voiceTicks(voice);
                if (voice.beats.empty() || missing <= 0)
                    continue;
                Voice padded;
                appendRests(padded, 0, missing);
                std::move(voice.beats.begin(), voice.beats.end(), std::back_inserter(padded.beats));
                voice = std::move(padded);
            }
    }

    template <typename Visit>
    void forEachMasterAutomation(const char* type, Visit visit) const
    {
        const auto* master = root_.getChildByName("MasterTrack");
        const auto* list = master != nullptr ? master->getChildByName("Automations") : nullptr;
        if (list == nullptr)
            return;
        for (const auto* automation : list->getChildWithTagNameIterator("Automation"))
            if (childText(*automation, "Type") == type)
                visit(*automation);
    }

    void readTempos()
    {
        struct Change
        {
            double place = 0.0; // measures from the start
            double bpm = 0.0;
        };
        std::vector<Change> changes;
        forEachMasterAutomation("Tempo", [&](const juce::XmlElement& automation)
        {
            constexpr std::array<double, 6> quarters { 1.0, 0.5, 1.0, 1.5, 2.0, 3.0 };
            const auto values = juce::StringArray::fromTokens(childText(automation, "Value"), " ", {});
            const auto unit = static_cast<std::size_t>(std::clamp(values[1].getIntValue(), 0, 5));
            changes.push_back({ childInt(automation, "Bar") + std::clamp(childText(automation, "Position").getDoubleValue(), 0.0, 1.0),
                                values[0].getDoubleValue() * quarters[unit] });
            if (childText(automation, "Linear") == "true")
                warnings_.lost("gradual tempo changes");
        });
        std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.place < b.place; });
        for (const auto& change : changes)
        {
            if (std::abs(change.place - std::round(change.place)) > 1.0e-6)
                warnings_.add("Tempo changes inside a measure were moved to the nearest bar line");
            setTempo(score_, juce::roundToInt(std::floor(change.place + 0.5)), change.bpm);
        }
    }

    void readBackingTrack()
    {
        const auto* track = root_.getChildByName("BackingTrack");
        if (track == nullptr || childText(*track, "Enabled") == "false")
            return;
        if (childText(*track, "Source") != "Local")
        {
            warnings_.lost("the online video used as the audio track");
            return;
        }

        const auto* assets = root_.getChildByName("Assets");
        const auto* asset = assets != nullptr ? assets->getChildByAttribute("id", childText(*track, "AssetId")) : nullptr;
        const auto audio = asset != nullptr ? locateAudio(*asset) : juce::File();
        if (audio == juce::File())
        {
            warnings_.add("The audio track could not be found");
            return;
        }
        score_.backingAudioPath = audio.getFullPathName().toStdString();
        readSyncPoints(childText(*track, "FramePadding").getDoubleValue());
    }

    juce::File locateAudio(const juce::XmlElement& asset) const
    {
        const auto embeddedPath = childText(asset, "EmbeddedFilePath");
        const auto name = juce::File::createLegalFileName(embeddedPath.fromLastOccurrenceOf("/", false, false));
        if (juce::File::createFileWithoutCheckingPath(name).hasFileExtension("mp3;ogg;wav;flac;m4a;aac;aif;aiff"))
            if (const auto data = loadAsset_(embeddedPath))
            {
                // Next to the audio unpacked from Rocksmith files.
                const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                        .getChildFile("ToanJam")
                                        .getChildFile(source_.file.getFileNameWithoutExtension());
                const auto target = folder.getChildFile(name);
                if (target.getSize() == static_cast<juce::int64>(data->getSize())
                    || (folder.createDirectory().wasOk() && target.replaceWithData(data->getData(), data->getSize())))
                    return target;
            }
        // Never follow a path from the file onto the network.
        const auto original = childText(asset, "OriginalFilePath");
        const auto isLocal = !original.startsWith("\\\\") && !original.startsWith("//");
        if (isLocal && juce::File::isAbsolutePath(original) && juce::File(original).existsAsFile())
            return juce::File(original);
        return {};
    }

    double secondsIn(int measureIndex) const
    {
        const auto quarters = static_cast<double>(score_.measures[static_cast<std::size_t>(measureIndex)].ticks()) / kTicksPerQuarter;
        return quarters * 60.0 / score_.tempoAt(measureIndex);
    }

    // Guitar Pro pins one pass of a measure; a Score hands points to the passes in order.
    void readSyncPoints(double framePadding)
    {
        struct Pin
        {
            double scoreSec = 0.0;
            double audioSec = 0.0;
            std::ptrdiff_t played = 0; // index into the playing order
            int tick = 0;
            double audioPerScoreSec = 1.0; // from here to the next pin
        };

        const auto order = playOrder(score_.measures);
        std::vector<double> starts; // score time of every played measure
        auto time = 0.0;
        for (const auto index : order)
        {
            starts.push_back(time);
            time += secondsIn(index);
        }

        std::vector<Pin> pins;
        forEachMasterAutomation("SyncPoint", [&](const juce::XmlElement& automation)
        {
            const auto* value = automation.getChildByName("Value");
            if (value == nullptr)
                return;
            const auto measureIndex = childInt(*value, "BarIndex", childInt(automation, "Bar"));
            auto passesBefore = childInt(*value, "BarOccurrence");
            const auto played = std::find_if(order.begin(), order.end(),
                                             [&](int index) { return index == measureIndex && passesBefore-- == 0; });
            if (played == order.end())
                return;
            const auto place = std::clamp(childText(automation, "Position").getDoubleValue(), 0.0, 1.0);
            const auto tempo = childText(*value, "ModifiedTempo").getDoubleValue();
            Pin pin;
            pin.scoreSec = starts[static_cast<std::size_t>(played - order.begin())] + place * secondsIn(measureIndex);
            pin.audioSec = (childText(*value, "FrameOffset").getDoubleValue() - framePadding) / kAudioFrameRate;
            pin.played = played - order.begin();
            pin.tick = juce::roundToInt(place * score_.measures[static_cast<std::size_t>(measureIndex)].ticks());
            pin.audioPerScoreSec = tempo > 0.0 ? score_.tempoAt(measureIndex) / tempo : 1.0;
            pins.push_back(pin);
        });
        if (pins.empty())
            return;
        std::stable_sort(pins.begin(), pins.end(), [](const Pin& a, const Pin& b) { return a.scoreSec < b.scoreSec; });

        // The recording keeps the speed of the last pin to the end, which one more pin expresses.
        const auto& last = pins.back();
        if (const auto rest = starts.back() - last.scoreSec; rest > 0.0)
            pins.push_back({ starts.back(), last.audioSec + rest * last.audioPerScoreSec, static_cast<std::ptrdiff_t>(order.size()) - 1, 0, 1.0 });

        const auto measureOf = [&](std::ptrdiff_t played) { return order[static_cast<std::size_t>(played)]; };
        for (std::size_t i = 0; i < pins.size(); ++i)
        {
            const auto& pin = pins[i];
            const auto& from = pins[i == 0 ? 0 : i - 1];
            // An earlier pass without a pin would claim this one, so give every pass up to here a point on the way.
            const auto end = order.begin() + pin.played;
            if (std::find(order.begin() + from.played, end, measureOf(pin.played)) != end)
                for (auto p = from.played; p <= pin.played; ++p)
                {
                    const auto start = starts[static_cast<std::size_t>(p)];
                    if (measureOf(p) != measureOf(pin.played) || start <= from.scoreSec || start >= pin.scoreSec)
                        continue;
                    const auto share = (start - from.scoreSec) / (pin.scoreSec - from.scoreSec);
                    score_.syncPoints.push_back({ measureOf(p), from.audioSec + share * (pin.audioSec - from.audioSec), 0 });
                }
            score_.syncPoints.push_back({ measureOf(pin.played), pin.audioSec, pin.tick });
        }
    }

    const juce::XmlElement& root_;
    const ImportSource& source_;
    const AssetLoader& loadAsset_;
    Warnings& warnings_;
    const ElementMap bars_, voices_, beats_, notes_;
    std::unordered_map<int, Duration> rhythms_;
    std::vector<Staff> staves_;
    std::vector<std::vector<int>> masterBars_; // bar ids per measure, one per staff
    std::size_t beatCount_ = 0;
    Score score_;
};
} // namespace

Score readGpif(const juce::String& xml, const ImportSource& source, const AssetLoader& loadAsset, Warnings& warnings)
{
    const auto root = parseXml(xml);
    if (!root->hasTagName("GPIF"))
        throw FormatError("The file holds no score");
    return GpifReader(*root, source, loadAsset, warnings).read();
}

ScoreMeta readGpifMeta(const juce::String& start)
{
    return { firstElementText(start, "Title"), firstElementText(start, "Artist") };
}

} // namespace toanjam::formats
