#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "formats/FretChooser.h"
#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"
#include "formats/UntrustedText.h"

namespace toanjam::formats
{

namespace
{
using Xml = juce::XmlElement;
constexpr int kUnknownPitch = -1;
constexpr int kTrillAbove = 1000; // a trill mark that names no fret
constexpr std::size_t kMaxVoiceNames = 200; // over a whole staff; programs may number them on from bar to bar

// The first child with a name whose attribute has a value.
const Xml* findChild(const Xml& parent, const char* name, const char* attribute, const juce::String& value)
{
    for (const auto* child : parent.getChildWithTagNameIterator(name))
        if (child->getStringAttribute(attribute) == value)
            return child;
    return nullptr;
}

bool has(const Xml& parent, const char* child) { return parent.getChildByName(child) != nullptr; }

// Reads <prefix-step>, <prefix-alter> and <prefix-octave>.
int readPitch(const Xml& element, const char* step, const char* alter, const char* octave)
{
    const auto letter = childText(element, step);
    const auto index = juce::String("C D EF G A B").indexOf(letter);
    if (letter.length() != 1 || index < 0)
        return kUnknownPitch;
    const auto pitch = (childInt(element, octave, 4) + 1) * 12 + index + childInt(element, alter);
    return pitch >= 0 && pitch < 128 ? pitch : kUnknownPitch;
}

int velocityFromDynamics(const Xml& dynamics, int current)
{
    static const juce::StringArray names { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff" };
    for (const auto* child : dynamics.getChildIterator())
        if (const auto index = names.indexOf(child->getTagName()); index >= 0)
            return velocityOf(index + 1);
    return current;
}

// A beat still being gathered, with the sounding pitch of every note.
struct RawBeat
{
    int start = 0;
    Beat beat;
    std::vector<int> pitches;
    std::vector<int> gracePitches; // where a grace note came without a fret
};

using RawVoice = std::vector<RawBeat>;

struct RawStaff
{
    std::vector<int> tuning;
    int capo = 0;
    bool isTab = false;
    bool isDrums = false;
    std::vector<Clef> clefs;                         // per measure
    std::vector<std::map<std::string, RawVoice>> measures; // by voice name
    std::vector<std::string> voiceNames;             // in order of appearance
    std::size_t noteCount = 0;
};

struct PartInfo
{
    juce::String name;
    int program = 27;
    bool isDrums = false;
    float volume = 1.0f;
    float pan = 0.0f;
    std::map<juce::String, int> drumKeys; // by instrument id
};

class MusicXmlReader
{
public:
    MusicXmlReader(const Xml& root, Warnings& warnings)
        : root_(root)
        , warnings_(warnings)
    {
    }

    Score read()
    {
        readInfo();
        const auto parts = collectParts();
        std::size_t measureCount = 0;
        for (const auto& part : parts)
            measureCount = std::max(measureCount, part.measures.size());
        checkScoreSize(static_cast<std::int64_t>(measureCount), static_cast<std::int64_t>(parts.size()));
        score_.measures.resize(measureCount);

        for (const auto& part : parts)
            readPart(part);
        checkScoreSize(static_cast<std::int64_t>(measureCount), static_cast<std::int64_t>(score_.tracks.size()));
        for (auto& track : score_.tracks)
        {
            resolveTiedFrets(track);
            moveHammersToTargets(track);
            track.role = guessRole(track);
        }
        extendAlternateEndings(score_.measures);
        for (const auto& [measure, bpm] : tempos_)
            setTempo(score_, measure, bpm);
        return std::move(score_);
    }

private:
    struct Part
    {
        juce::String id;
        std::vector<const Xml*> measures;
    };

    void readInfo()
    {
        if (const auto* work = root_.getChildByName("work"))
            score_.title = childText(*work, "work-title").toStdString();
        if (score_.title.empty())
            score_.title = childText(root_, "movement-title").toStdString();
        const auto* identification = root_.getChildByName("identification");
        if (identification == nullptr)
            return;
        for (const auto* creator : identification->getChildWithTagNameIterator("creator"))
        {
            const auto type = creator->getStringAttribute("type");
            const auto name = creator->getAllSubText().trim().toStdString();
            if (type == "artist")
                score_.artist = name;
            else if (score_.author.empty())
                score_.author = name;
            else if (score_.author != name)
                score_.author += ", " + name;
        }
        if (const auto* miscellaneous = identification->getChildByName("miscellaneous"))
        {
            if (const auto* album = findChild(*miscellaneous, "miscellaneous-field", "name", "album"))
                score_.album = album->getAllSubText().toStdString();
            if (const auto* comments = findChild(*miscellaneous, "miscellaneous-field", "name", "comments"))
                score_.comments = comments->getAllSubText().toStdString();
        }
        appendLine(score_.comments, "Copyright", childText(*identification, "rights").toStdString());
    }

    // Handles both layouts: measures inside parts, or parts inside measures.
    std::vector<Part> collectParts() const
    {
        std::vector<Part> parts;
        const auto partFor = [&](const juce::String& id) -> Part&
        {
            const auto found = std::find_if(parts.begin(), parts.end(), [&](const Part& part) { return part.id == id; });
            return found != parts.end() ? *found : parts.emplace_back(Part { id, {} });
        };
        if (root_.hasTagName("score-partwise"))
        {
            for (const auto* element : root_.getChildWithTagNameIterator("part"))
            {
                auto& part = partFor(element->getStringAttribute("id"));
                for (const auto* measure : element->getChildWithTagNameIterator("measure"))
                    part.measures.push_back(measure);
            }
            return parts;
        }
        for (const auto* measure : root_.getChildWithTagNameIterator("measure"))
            for (const auto* part : measure->getChildWithTagNameIterator("part"))
                partFor(part->getStringAttribute("id")).measures.push_back(part);
        return parts;
    }

    PartInfo readListing(const juce::String& id) const
    {
        PartInfo info;
        const auto* list = root_.getChildByName("part-list");
        const auto* listing = list != nullptr ? findChild(*list, "score-part", "id", id) : nullptr;
        if (listing == nullptr)
            return info;
        info.name = childText(*listing, "part-name");
        for (const auto* midi : listing->getChildWithTagNameIterator("midi-instrument"))
        {
            info.program = childInt(*midi, "midi-program", info.program + 1) - 1;
            info.isDrums = info.isDrums || childInt(*midi, "midi-channel") == 10;
            if (has(*midi, "volume"))
                info.volume = childText(*midi, "volume").getFloatValue() / 100.0f;
            info.pan = childText(*midi, "pan").getFloatValue() / 90.0f;
            if (has(*midi, "midi-unpitched"))
                info.drumKeys[midi->getStringAttribute("id")] = childInt(*midi, "midi-unpitched") - 1;
        }
        return info;
    }

    // ---- one part ----

    void readPart(const Part& part)
    {
        info_ = readListing(part.id);
        staves_.clear();
        divisions_ = 1;
        transpose_ = 0;
        velocity_ = velocityOf(6);
        feel_ = TripletFeel::none;
        endings_ = 0;
        isFirstPart_ = score_.tracks.empty();

        MeasureHeader header; // what carries over from measure to measure
        for (std::size_t i = 0; i < part.measures.size(); ++i)
            readMeasure(*part.measures[i], i, header);

        // An instrument written both as notation and as tab holds everything twice.
        const auto hasTab = std::any_of(staves_.begin(), staves_.end(),
                                        [](const auto& entry) { return entry.second.isTab && entry.second.noteCount > 0; });
        auto number = 0;
        for (auto& [staffNumber, staff] : staves_)
        {
            if ((hasTab && !staff.isTab) || (staves_.size() > 1 && staff.noteCount == 0))
                continue;
            auto track = makeTrack(staff);
            if (++number > 1)
                track.name += " (" + std::to_string(number) + ")";
            score_.tracks.push_back(std::move(track));
        }
        if (number == 0 && !staves_.empty())
            score_.tracks.push_back(makeTrack(staves_.begin()->second));
    }

    RawStaff& staffFor(int number, std::size_t measure)
    {
        auto& staff = staves_[std::clamp(number, 1, 16)];
        if (staff.measures.size() <= measure)
        {
            staff.clefs.resize(measure + 1, staff.clefs.empty() ? Clef::treble : staff.clefs.back());
            staff.measures.resize(measure + 1);
        }
        return staff;
    }

    int ticksOf(const Xml& element) const
    {
        const auto duration = childText(element, "duration").getDoubleValue();
        return juce::roundToInt(std::clamp(duration * kTicksPerQuarter / divisions_, 0.0, 1.0e6));
    }

    void readMeasure(const Xml& measure, std::size_t index, MeasureHeader& carried)
    {
        index_ = index;
        cursor_ = 0;
        words_.clear();
        chord_.reset();
        graces_.clear();
        carried.repeatOpen = false;
        carried.repeatCloseCount = 0;
        carried.label.clear();
        header_ = &carried;
        staffFor(1, index);
        for (auto& [number, staff] : staves_)
            staffFor(number, index);

        for (const auto* element : measure.getChildIterator())
        {
            const auto& name = element->getTagName();
            if (name == "note")
                readNote(*element);
            else if (name == "backup")
                cursor_ = std::max(0, cursor_ - ticksOf(*element));
            else if (name == "forward")
                cursor_ += ticksOf(*element);
            else if (name == "attributes")
                readAttributes(*element);
            else if (name == "direction")
                readDirection(*element);
            else if (name == "sound")
                readSound(*element);
            else if (name == "harmony")
                chord_ = readHarmony(*element);
            else if (name == "barline")
                readBarline(*element);
        }
        if (index == 0 && isFirstPart_)
        {
            startsWithPickup_ = measure.getStringAttribute("implicit") == "yes" && cursor_ < carried.ticks();
            pickupTicks_ = cursor_;
        }
        carried.tripletFeel = feel_;
        carried.alternateEndings = endings_;
        if (endingStops_)
            endings_ = 0;
        endingStops_ = false;
        if (isFirstPart_)
            score_.measures[index] = carried;
    }

    void readAttributes(const Xml& attributes)
    {
        if (has(attributes, "divisions"))
            divisions_ = std::max(1.0e-3, childText(attributes, "divisions").getDoubleValue());
        if (const auto* key = attributes.getChildByName("key"))
        {
            header_->keySignature = childInt(*key, "fifths");
            header_->minorKey = childText(*key, "mode") == "minor";
        }
        if (const auto* time = attributes.getChildByName("time"); time != nullptr && has(*time, "beats"))
        {
            auto numerator = 0;
            for (const auto beats : parseInts(childText(*time, "beats"), "+"))
                numerator += std::clamp(beats, 0, 64);
            setTimeSignature(*header_, numerator, childInt(*time, "beat-type", 4));
        }
        for (const auto* clef : attributes.getChildWithTagNameIterator("clef"))
        {
            auto& staff = staffFor(clef->getIntAttribute("number", 1), index_);
            const auto sign = childText(*clef, "sign");
            staff.isTab = staff.isTab || sign == "TAB";
            staff.isDrums = staff.isDrums || sign == "percussion";
            staff.clefs.back() = sign == "F" ? Clef::bass
                                 : sign == "C" ? (childInt(*clef, "line", 3) == 4 ? Clef::tenor : Clef::alto)
                                 : sign == "percussion" ? Clef::percussion
                                                        : Clef::treble;
        }
        for (const auto* details : attributes.getChildWithTagNameIterator("staff-details"))
        {
            auto& staff = staffFor(details->getIntAttribute("number", 1), index_);
            std::map<int, int> tuning;
            for (const auto* line : details->getChildWithTagNameIterator("staff-tuning"))
                if (const auto pitch = readPitch(*line, "tuning-step", "tuning-alter", "tuning-octave"); pitch != kUnknownPitch)
                    tuning[line->getIntAttribute("line")] = pitch;
            if (!tuning.empty())
                staff.tuning.clear();
            for (const auto& [line, pitch] : tuning)
                staff.tuning.push_back(pitch);
            staff.capo = childInt(*details, "capo", staff.capo);
        }
        if (const auto* transpose = attributes.getChildByName("transpose"))
            transpose_ = std::clamp(childInt(*transpose, "chromatic") + 12 * childInt(*transpose, "octave-change"), -48, 48);
    }

    void readDirection(const Xml& direction)
    {
        for (const auto* type : direction.getChildWithTagNameIterator("direction-type"))
            for (const auto* element : type->getChildIterator())
            {
                const auto& name = element->getTagName();
                if (name == "rehearsal")
                {
                    if (!header_->label.empty())
                        header_->label += " ";
                    header_->label += element->getAllSubText().trim().toStdString();
                }
                else if (name == "words" && !isSwingText(direction))
                    words_ = (words_ + " " + element->getAllSubText().trim()).trim();
                else if (name == "dynamics")
                    velocity_ = velocityFromDynamics(*element, velocity_);
                else if (name == "metronome" && !hasTempoSound(direction))
                    readMetronome(*element);
                else if (name == "segno" || name == "coda")
                    warnings_.lost("jumps such as D.S. and Coda");
                else if (name == "wedge")
                    warnings_.lost("crescendos");
            }
        if (const auto* sound = direction.getChildByName("sound"))
            readSound(*sound);
    }

    static bool isSwingText(const Xml& direction)
    {
        const auto* sound = direction.getChildByName("sound");
        return sound != nullptr && has(*sound, "swing");
    }

    static bool hasTempoSound(const Xml& direction)
    {
        const auto* sound = direction.getChildByName("sound");
        return sound != nullptr && sound->hasAttribute("tempo");
    }

    void readMetronome(const Xml& metronome)
    {
        static const juce::StringArray units { "whole", "half", "quarter", "eighth", "16th", "32nd", "64th" };
        const auto unit = units.indexOf(childText(metronome, "beat-unit"));
        const auto perMinute = childText(metronome, "per-minute").retainCharacters("0123456789.").getDoubleValue();
        if (unit >= 0 && perMinute > 0.0)
            addTempo(perMinute * 4.0 / (1 << unit) * (has(metronome, "beat-unit-dot") ? 1.5 : 1.0));
    }

    void readSound(const Xml& sound)
    {
        if (sound.hasAttribute("tempo"))
            addTempo(sound.getDoubleAttribute("tempo"));
        for (const auto* jump : { "dacapo", "dalsegno", "tocoda", "fine" })
            if (sound.hasAttribute(jump))
                warnings_.lost("jumps such as D.S. and Coda");
        if (const auto* swing = sound.getChildByName("swing"))
        {
            const auto isStraight = has(*swing, "straight") || childInt(*swing, "first", 1) == childInt(*swing, "second", 1);
            feel_ = isStraight ? TripletFeel::none
                    : childText(*swing, "swing-type") == "16th" ? TripletFeel::sixteenth
                                                                : TripletFeel::eighth;
        }
    }

    void addTempo(double bpm)
    {
        if (!isFirstPart_)
            return;
        if (cursor_ > 0)
            warnings_.add("Tempo changes inside a measure were moved to the nearest bar line");
        tempos_[static_cast<int>(index_) + (cursor_ * 2 >= header_->ticks() ? 1 : 0)] = bpm;
    }

    void readBarline(const Xml& barline)
    {
        if (const auto* repeat = barline.getChildByName("repeat"))
        {
            if (repeat->getStringAttribute("direction") == "forward")
                header_->repeatOpen = true;
            else
                header_->repeatCloseCount = std::max(1, repeat->getIntAttribute("times", 2));
        }
        if (const auto* ending = barline.getChildByName("ending"))
        {
            if (ending->getStringAttribute("type") == "start")
            {
                endings_ = 0;
                for (const auto pass : parseInts(ending->getStringAttribute("number"), ", "))
                    if (pass >= 1 && pass <= 32)
                        endings_ |= 1u << (pass - 1);
            }
            else
            {
                endingStops_ = true;
            }
        }
    }

    static ScoreChord readHarmony(const Xml& harmony)
    {
        ScoreChord chord;
        juce::String name;
        if (const auto* root = harmony.getChildByName("root"))
            if (const auto* step = root->getChildByName("root-step"))
            {
                name = step->getStringAttribute("text", step->getAllSubText().trim());
                name += juce::String::repeatedString("#", juce::jlimit(0, 2, childInt(*root, "root-alter")));
                name += juce::String::repeatedString("b", juce::jlimit(0, 2, -childInt(*root, "root-alter")));
            }
        if (const auto* kind = harmony.getChildByName("kind"))
            name += kind->getStringAttribute("text", kindText(kind->getAllSubText().trim()));
        if (const auto* bass = harmony.getChildByName("bass"))
        {
            const auto alter = childInt(*bass, "bass-alter");
            name += "/" + childText(*bass, "bass-step") + (alter > 0 ? "#" : alter < 0 ? "b" : "");
        }
        chord.name = name.toStdString();

        if (const auto* frame = harmony.getChildByName("frame"))
        {
            const auto strings = std::clamp(childInt(*frame, "frame-strings", 6), 1, 16);
            chord.baseFret = std::max(1, childInt(*frame, "first-fret", 1));
            chord.frets.assign(static_cast<std::size_t>(strings), -1);
            std::vector<int> fingers(static_cast<std::size_t>(strings), -1);
            auto hasFingers = false;
            for (const auto* note : frame->getChildWithTagNameIterator("frame-note"))
            {
                const auto string = strings - childInt(*note, "string");
                if (string < 0 || string >= strings)
                    continue;
                chord.frets[static_cast<std::size_t>(string)] = childInt(*note, "fret");
                if (has(*note, "fingering"))
                {
                    fingers[static_cast<std::size_t>(string)] = childInt(*note, "fingering", -1);
                    hasFingers = true;
                }
            }
            if (hasFingers)
                chord.fingers = std::move(fingers);
        }
        return chord;
    }

    static juce::String kindText(const juce::String& kind)
    {
        static const std::map<juce::String, const char*> texts {
            { "major", "" },          { "minor", "m" },           { "augmented", "aug" },      { "diminished", "dim" },
            { "dominant", "7" },      { "major-seventh", "maj7" }, { "minor-seventh", "m7" },   { "diminished-seventh", "dim7" },
            { "augmented-seventh", "aug7" }, { "half-diminished", "m7b5" }, { "major-minor", "m(maj7)" }, { "major-sixth", "6" },
            { "minor-sixth", "m6" },  { "dominant-ninth", "9" },  { "major-ninth", "maj9" },   { "minor-ninth", "m9" },
            { "dominant-11th", "11" }, { "dominant-13th", "13" }, { "suspended-second", "sus2" }, { "suspended-fourth", "sus4" },
            { "power", "5" } };
        const auto found = texts.find(kind);
        return found != texts.end() ? found->second : "";
    }

    // ---- notes ----

    void readNote(const Xml& element)
    {
        const auto length = ticksOf(element);
        if (has(element, "cue"))
        {
            cursor_ += has(element, "chord") ? 0 : length;
            return;
        }
        auto& staff = staffFor(childInt(element, "staff", 1), index_);
        const auto voiceName = childText(element, "voice").toStdString();
        if (std::find(staff.voiceNames.begin(), staff.voiceNames.end(), voiceName) == staff.voiceNames.end())
        {
            if (staff.voiceNames.size() == kMaxVoiceNames)
                throw FormatError("The file is damaged");
            staff.voiceNames.push_back(voiceName);
        }
        auto& voice = staff.measures[index_][voiceName];

        if (const auto* rest = element.getChildByName("rest"))
        {
            if (rest->getStringAttribute("measure") == "yes" && words_.isEmpty() && !chord_)
            {
                cursor_ += length; // an empty measure
                return;
            }
            startBeat(element, voice, length);
            return;
        }

        auto details = readNoteDetails(element, staff);
        auto& note = details.note;
        if (has(element, "grace"))
        {
            readGrace(element, note, details.pitch);
            return;
        }
        if (++noteCount_ > kMaxBeats)
            throw FormatError("The file is too large");
        const auto joins = has(element, "chord") && !voice.empty();
        if (!joins)
            startBeat(element, voice, length);
        auto& target = voice.back();
        if (!joins && element.hasAttribute("dynamics"))
            target.beat.velocity = juce::roundToInt(element.getDoubleAttribute("dynamics") * 0.9);
        if (const auto stroke = readStroke(element); stroke != Stroke::none)
            target.beat.stroke = stroke;

        auto gracePitch = kUnknownPitch;
        const auto grace = std::find_if(graces_.begin(), graces_.end(), [&](const PendingGrace& pending)
        {
            return pending.stringIndex == note.stringIndex;
        });
        if (grace != graces_.end())
        {
            note.grace = grace->grace;
            if (grace->stringIndex < 0)
                gracePitch = grace->pitch;
            graces_.erase(grace);
        }
        ++staff.noteCount;
        target.beat.notes.push_back(std::move(note));
        target.pitches.push_back(details.pitch);
        target.gracePitches.push_back(gracePitch);
    }

    void startBeat(const Xml& element, RawVoice& voice, int length)
    {
        RawBeat raw;
        raw.start = cursor_;
        raw.beat.duration = readDuration(element, length);
        raw.beat.velocity = velocity_;
        raw.beat.text = words_.toStdString();
        raw.beat.chord = std::move(chord_);
        words_.clear();
        chord_.reset();
        cursor_ += length;
        voice.push_back(std::move(raw));
    }

    static Duration readDuration(const Xml& element, int length)
    {
        static const juce::StringArray types { "whole", "half", "quarter", "eighth", "16th", "32nd", "64th", "128th", "256th" };
        const auto type = types.indexOf(childText(element, "type"));
        if (type >= 0)
        {
            auto dots = 0;
            for ([[maybe_unused]] const auto* dot : element.getChildWithTagNameIterator("dot"))
                ++dots;
            const auto* tuplet = element.getChildByName("time-modification");
            const auto notes = tuplet != nullptr ? std::clamp(childInt(*tuplet, "actual-notes", 1), 1, 64) : 1;
            const auto space = tuplet != nullptr ? std::clamp(childInt(*tuplet, "normal-notes", 1), 1, 64) : 1;
            return makeDuration(1 << type, std::min(dots, 2), notes, space);
        }
        if (const auto exact = exactDuration(length))
            return *exact;
        const auto pieces = durationsFor(0, length);
        return pieces.empty() ? Duration { 64 } : pieces.front();
    }

    struct NoteDetails
    {
        ScoreNote note;
        int pitch = kUnknownPitch;
    };

    NoteDetails readNoteDetails(const Xml& element, RawStaff& staff)
    {
        NoteDetails result;
        auto& note = result.note;
        note.stringIndex = -1;
        if (const auto* pitch = element.getChildByName("pitch"))
        {
            result.pitch = readPitch(*pitch, "step", "alter", "octave");
            if (result.pitch != kUnknownPitch)
                result.pitch = std::clamp(result.pitch + transpose_, 0, 127);
        }
        else if (has(element, "unpitched"))
        {
            staff.isDrums = true;
            result.pitch = drumKey(element);
        }

        if (const auto* head = element.getChildByName("notehead"))
        {
            if (head->getAllSubText().trim() == "x" && !has(element, "unpitched"))
                note.techniques |= Technique::mute;
            if (head->getStringAttribute("parentheses") == "yes")
                note.techniques |= Technique::ghostNote;
        }
        for (const auto* tie : element.getChildWithTagNameIterator("tie"))
            note.tied = note.tied || tie->getStringAttribute("type") == "stop";
        for (const auto* notations : element.getChildWithTagNameIterator("notations"))
            readNotations(*notations, note, staff);
        if (const auto* play = element.getChildByName("play"); play != nullptr && childText(*play, "mute") == "palm")
            note.techniques |= Technique::palmMute;
        if (has(element, "lyric"))
            warnings_.lost("lyrics");
        flagDetails(note);
        return result;
    }

    int drumKey(const Xml& element)
    {
        const auto* instrument = element.getChildByName("instrument");
        const auto found = info_.drumKeys.find(instrument != nullptr ? instrument->getStringAttribute("id") : juce::String());
        if (found != info_.drumKeys.end())
            return std::clamp(found->second, 0, 127);
        if (info_.drumKeys.size() == 1)
            return std::clamp(info_.drumKeys.begin()->second, 0, 127);
        warnings_.add("Some drum notes do not say which drum they are and became a snare");
        return 38;
    }

    static Stroke readStroke(const Xml& element)
    {
        for (const auto* notations : element.getChildWithTagNameIterator("notations"))
        {
            if (const auto* arpeggio = notations->getChildByName("arpeggiate"))
                return arpeggio->getStringAttribute("direction") == "down" ? Stroke::up : Stroke::down;
            for (const auto* technical : notations->getChildWithTagNameIterator("technical"))
            {
                if (has(*technical, "down-bow"))
                    return Stroke::pickDown;
                if (has(*technical, "up-bow"))
                    return Stroke::pickUp;
            }
        }
        return Stroke::none;
    }

    static bool isStart(const Xml& element) { return element.getStringAttribute("type") == "start"; }

    void readNotations(const Xml& notations, ScoreNote& note, const RawStaff& staff)
    {
        for (const auto* element : notations.getChildIterator())
        {
            const auto& name = element->getTagName();
            if (name == "tied")
            {
                if (element->getStringAttribute("type") == "let-ring")
                    note.techniques |= Technique::letRing;
                else if (element->getStringAttribute("type") == "stop")
                    note.tied = true;
            }
            else if (name == "slide" && isStart(*element))
                note.slide = SlideType::legato;
            else if (name == "glissando" && isStart(*element))
                note.slide = SlideType::shift;
            else if (name == "slur" && isStart(*element))
                note.techniques |= Technique::legato;
            else if (name == "other-notation" && element->getAllSubText().trim() == "legato")
                note.techniques |= Technique::legato;
            else if (name == "fermata")
                warnings_.lost("fermatas");
            else if (name == "ornaments")
                readOrnaments(*element, note);
            else if (name == "articulations")
                readArticulations(*element, note);
            else if (name == "technical")
                readTechnical(*element, note, staff);
        }
    }

    void readOrnaments(const Xml& ornaments, ScoreNote& note)
    {
        for (const auto* element : ornaments.getChildIterator())
        {
            const auto& name = element->getTagName();
            const auto text = element->getAllSubText().trim();
            if (name == "trill-mark")
            {
                if (note.trillFret < 0)
                    note.trillFret = kTrillAbove;
            }
            else if (name == "other-ornament" && text.startsWith("trill to fret "))
            {
                note.trillFret = text.substring(14).getIntValue();
                note.trillDenominator = text.fromLastOccurrenceOf("/", false, false).getIntValue();
            }
            else if (name == "wavy-line")
                note.techniques |= Technique::vibrato;
            else if (name == "tremolo")
                note.tremoloPickingDenominator = 4 << std::clamp(text.getIntValue(), 1, 3);
            else if (name == "turn" || name == "mordent" || name == "inverted-mordent" || name == "inverted-turn")
                warnings_.lost("turns and mordents");
        }
    }

    static void readArticulations(const Xml& articulations, ScoreNote& note)
    {
        for (const auto* element : articulations.getChildIterator())
        {
            const auto& name = element->getTagName();
            const auto text = element->getAllSubText().trim();
            if (name == "accent") note.techniques |= Technique::accent;
            else if (name == "strong-accent") note.techniques |= Technique::heavyAccent;
            else if (name == "staccato" || name == "staccatissimo") note.techniques |= Technique::staccato;
            else if (name == "scoop") note.slide = SlideType::intoFromBelow;
            else if (name == "plop") note.slide = SlideType::intoFromAbove;
            else if (name == "doit") note.slide = SlideType::outUp;
            else if (name == "falloff") note.slide = SlideType::outDown;
            else if (text == "fade in") note.techniques |= Technique::fadeIn;
            else if (text == "fade out") note.techniques |= Technique::fadeOut;
        }
    }

    void readTechnical(const Xml& technical, ScoreNote& note, const RawStaff& staff)
    {
        std::vector<const Xml*> bends;
        for (const auto* element : technical.getChildIterator())
        {
            const auto& name = element->getTagName();
            const auto text = element->getAllSubText().trim();
            if (name == "string")
            {
                const auto strings = staff.tuning.empty() ? std::size_t { 6 } : staff.tuning.size();
                note.stringIndex = static_cast<int>(strings) - text.getIntValue();
            }
            else if (name == "fret") note.fret = text.getIntValue();
            else if (name == "fingering") note.leftHandFinger = text.getIntValue();
            else if (name == "tap") note.techniques |= Technique::tap;
            else if ((name == "hammer-on" || name == "pull-off") && isStart(*element))
                note.techniques |= Technique::hammerOn; // until moveHammersToTargets
            else if (name == "bend") bends.push_back(element);
            else if (name == "harmonic" && note.harmonic == HarmonicType::none)
                note.harmonic = has(*element, "artificial") ? HarmonicType::artificial : HarmonicType::natural;
            else if (text == "tapped harmonic") note.harmonic = HarmonicType::tapped;
            else if (text == "pinch harmonic") note.harmonic = HarmonicType::pinch;
            else if (text == "semi harmonic") note.harmonic = HarmonicType::semi;
            else if (text == "slap") note.techniques |= Technique::slap;
            else if (text == "pop") note.techniques |= Technique::pop;
        }
        readBends(bends, false, note.bend);
        readBends(bends, true, note.tremoloBar);
    }

    // Untimed bends share the note evenly between them.
    static void readBends(const std::vector<const Xml*>& bends, bool withBar, std::vector<CurvePoint>& curve)
    {
        std::vector<const Xml*> steps;
        for (const auto* bend : bends)
            if (has(*bend, "with-bar") == withBar)
                steps.push_back(bend);
        if (steps.empty())
            return;

        auto level = 0.0f;
        if (has(*steps.front(), "pre-bend"))
        {
            level = childText(*steps.front(), "bend-alter").getFloatValue();
            steps.erase(steps.begin());
        }
        curve.push_back({ 0.0f, level });
        const auto addPoint = [&](float position)
        {
            const auto isNew = position > curve.back().position + 1.0e-4f || level != curve.back().semitones;
            if (isNew)
                curve.push_back({ position, level });
        };
        for (std::size_t i = 0; i < steps.size(); ++i)
        {
            const auto isTimed = steps[i]->hasAttribute("first-beat") && steps[i]->hasAttribute("last-beat");
            const auto share = 1.0f / static_cast<float>(steps.size());
            const auto from = isTimed ? static_cast<float>(steps[i]->getDoubleAttribute("first-beat")) / 100.0f : share * static_cast<float>(i);
            const auto to = isTimed ? static_cast<float>(steps[i]->getDoubleAttribute("last-beat")) / 100.0f : from + share * 0.5f;
            addPoint(from);
            const auto target = childText(*steps[i], "bend-alter").getFloatValue();
            // Some programs give a release the size of the bend it undoes.
            level = has(*steps[i], "release") && std::abs(target) >= std::abs(level) ? 0.0f : target;
            addPoint(to);
        }
        addPoint(1.0f);
    }

    struct PendingGrace
    {
        int stringIndex = -1;
        int pitch = kUnknownPitch;
        GraceNote grace;
    };

    void readGrace(const Xml& element, const ScoreNote& note, int pitch)
    {
        if (has(element, "chord") == false && !graces_.empty())
        {
            warnings_.lost("runs of several grace notes");
            graces_.clear();
        }
        GraceNote grace;
        grace.fret = note.fret;
        grace.denominator = std::max(16, readDuration(element, 0).denominator);
        grace.onBeat = element.getChildByName("grace")->hasAttribute("steal-time-following");
        grace.dead = hasTechnique(note.techniques, Technique::mute);
        grace.slide = note.slide;
        grace.hammer = hasTechnique(note.techniques, Technique::hammerOn);
        graces_.push_back({ note.stringIndex, pitch, grace });
    }

    // ---- turning a staff into a track ----

    ScoreTrack makeTrack(RawStaff& staff)
    {
        ScoreTrack track;
        track.name = info_.name.toStdString();
        track.midiProgram = info_.program;
        track.volume = info_.volume;
        track.pan = info_.pan;
        track.capo = staff.capo;
        track.percussion = staff.isDrums || info_.isDrums;
        if (track.percussion)
            assignDrums(staff, track);
        else
            assignStrings(staff, track);
        forEachBeat(staff, [](RawBeat& raw)
        {
            for (auto& note : raw.beat.notes)
                if (note.trillFret == kTrillAbove)
                    note.trillFret = note.fret + 2;
        });

        track.measures.resize(score_.measures.size());
        for (std::size_t m = 0; m < staff.measures.size(); ++m)
        {
            auto& measure = track.measures[m];
            measure.clef = track.percussion ? Clef::percussion : staff.clefs[m];
            for (std::size_t i = 0; i < staff.voiceNames.size(); ++i)
            {
                const auto found = staff.measures[m].find(staff.voiceNames[i]);
                if (found == staff.measures[m].end() || found->second.empty())
                    continue;
                auto slot = i;
                if (i >= 2)
                    slot = measure.voices[0].beats.empty() ? 0 : measure.voices[1].beats.empty() ? 1 : 2;
                if (slot >= 2)
                {
                    warnings_.lost("third and fourth voices");
                    continue;
                }
                std::vector<PlacedBeat> placed;
                for (auto& raw : found->second)
                    placed.push_back({ raw.start, std::move(raw.beat) });
                std::stable_sort(placed.begin(), placed.end(), [](const PlacedBeat& a, const PlacedBeat& b) { return a.start < b.start; });
                const auto ticks = score_.measures[m].ticks();
                if (m == 0 && startsWithPickup_)
                    for (const auto shift = std::max(0, ticks - pickupTicks_); auto& beat : placed)
                        beat.start += shift;
                // Only the first voice is expected to spell out its rests.
                measure.voices[slot] = joinBeats(std::move(placed), slot == 0 ? 0 : ticks);
            }
        }
        for (auto m = staff.measures.size(); m < track.measures.size(); ++m)
            track.measures[m].clef = staff.clefs.empty() ? Clef::treble : staff.clefs.back();
        if (track.percussion)
            makePercussion(track);
        return track;
    }

    template <typename Visit>
    static void forEachBeat(RawStaff& staff, Visit visit)
    {
        for (const auto& name : staff.voiceNames)
            for (auto& measure : staff.measures)
                if (const auto voice = measure.find(name); voice != measure.end())
                    for (auto& raw : voice->second)
                        visit(raw);
    }

    static void assignDrums(RawStaff& staff, ScoreTrack& track)
    {
        track.tuningMidi.clear();
        forEachBeat(staff, [](RawBeat& raw)
        {
            for (std::size_t i = 0; i < raw.beat.notes.size(); ++i)
            {
                raw.beat.notes[i].stringIndex = -1; // until makePercussion
                raw.beat.notes[i].fret = std::max(0, raw.pitches[i]);
            }
        });
    }

    void assignStrings(RawStaff& staff, ScoreTrack& track)
    {
        const auto needsString = [](const ScoreNote& note) { return note.stringIndex < 0; };
        std::vector<RawBeat*> open;
        std::vector<std::vector<int>> groups;
        auto lowest = 127;
        auto highest = 0;
        auto usesStrings = false;
        forEachBeat(staff, [&](RawBeat& raw)
        {
            std::vector<int> group;
            for (std::size_t i = 0; i < raw.beat.notes.size(); ++i)
            {
                const auto& note = raw.beat.notes[i];
                usesStrings = usesStrings || !needsString(note);
                if (raw.pitches[i] == kUnknownPitch)
                    continue;
                lowest = std::min(lowest, raw.pitches[i]);
                highest = std::max(highest, raw.pitches[i]);
                if (needsString(note) && !note.tied)
                    group.push_back(raw.pitches[i]);
            }
            if (std::any_of(raw.beat.notes.begin(), raw.beat.notes.end(), needsString))
            {
                open.push_back(&raw);
                groups.push_back(std::move(group));
            }
        });

        track.tuningMidi = staff.tuning;
        if (track.tuningMidi.empty())
            track.tuningMidi = usesStrings || lowest > highest ? ScoreTrack().tuningMidi
                                                               : chooseTuning(guessRole(track) == TrackRole::bass, lowest, highest);
        auto tuning = track.tuningMidi;
        for (auto& pitch : tuning)
            pitch += track.capo;
        auto moved = 0;
        for (auto& group : groups)
            for (auto& pitch : group)
            {
                const auto before = pitch;
                while (pitch < tuning.front())
                    pitch += 12;
                while (pitch > tuning.back() + 24)
                    pitch -= 12;
                moved += pitch != before ? 1 : 0;
            }
        if (moved > 0)
            warnings_.add(juce::String(moved) + " notes out of reach were moved by octaves");

        const auto fingerings = chooseFingerings(groups, tuning);
        std::map<int, Fingering> sounding; // where a tied note continues
        for (std::size_t g = 0; g < open.size(); ++g)
        {
            auto& raw = *open[g];
            std::size_t next = 0;
            for (std::size_t i = 0; i < raw.beat.notes.size(); ++i)
            {
                auto& note = raw.beat.notes[i];
                const auto pitch = raw.pitches[i];
                if (pitch == kUnknownPitch || !needsString(note))
                    continue;
                if (note.tied)
                {
                    const auto before = sounding.find(pitch);
                    if (before != sounding.end())
                    {
                        note.stringIndex = before->second.stringIndex;
                        note.fret = before->second.fret;
                    }
                    else
                    {
                        note.tied = false;
                        placePitch(raw.beat, track, pitch, note);
                    }
                    continue;
                }
                const auto& fingering = fingerings[g][next++];
                note.stringIndex = fingering.stringIndex;
                note.fret = fingering.fret;
                if (note.grace && raw.gracePitches[i] != kUnknownPitch)
                    note.grace->fret = std::max(0, note.fret + raw.gracePitches[i] - pitch);
                sounding[pitch] = fingering;
            }
        }
    }

    const Xml& root_;
    Warnings& warnings_;
    Score score_;
    std::map<int, double> tempos_; // by measure
    std::size_t noteCount_ = 0;
    bool startsWithPickup_ = false;
    int pickupTicks_ = 0;

    // State of the part being read.
    PartInfo info_;
    std::map<int, RawStaff> staves_;
    double divisions_ = 1.0;
    int transpose_ = 0;
    int velocity_ = 95;
    TripletFeel feel_ = TripletFeel::none;
    std::uint32_t endings_ = 0;
    bool endingStops_ = false;
    bool isFirstPart_ = true;

    // State of the measure being read.
    std::size_t index_ = 0;
    int cursor_ = 0;
    MeasureHeader* header_ = nullptr;
    juce::String words_;
    std::optional<ScoreChord> chord_;
    std::vector<PendingGrace> graces_;
};
} // namespace

bool looksLikeMusicXml(const juce::String& start) { return start.contains("<score-partwise") || start.contains("<score-timewise"); }

Score readMusicXml(const juce::String& xml, Warnings& warnings)
{
    const auto root = parseXml(xml);
    if (!root->hasTagName("score-partwise") && !root->hasTagName("score-timewise"))
        throw FormatError("The file holds no score");
    return MusicXmlReader(*root, warnings).read();
}

ScoreMeta readMusicXmlMeta(const juce::String& start)
{
    const auto title = firstElementText(start, "work-title");
    const auto creatorOf = [&](const char* type)
    {
        const auto from = start.indexOf("<creator type=\"" + juce::String(type) + "\"");
        return from < 0 ? juce::String() : firstElementText(start.substring(from), "creator");
    };
    const auto artist = creatorOf("artist");
    return { title.isNotEmpty() ? title : firstElementText(start, "movement-title"),
             artist.isNotEmpty() ? artist : creatorOf("composer") };
}

} // namespace toanjam::formats
