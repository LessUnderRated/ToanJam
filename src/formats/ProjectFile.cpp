// The native .toanjam project: versioned JSON holding every field of a Score. Values that
// match a fresh object are left out, and unknown fields are ignored when reading.

#include <array>
#include <charconv>
#include <cmath>

#include "formats/Readers.h"
#include "formats/UntrustedText.h"

namespace toanjam::formats
{

namespace
{
constexpr int kFormatVersion = 1;
constexpr const char* kFormatName = "ToanJam project";

template <typename Enum>
struct Names;

template <> struct Names<TrackRole> { static constexpr std::array values { "lead", "rhythm", "bass", "other" }; };
template <> struct Names<Clef> { static constexpr std::array values { "treble", "bass", "alto", "tenor", "percussion" }; };
template <> struct Names<TripletFeel> { static constexpr std::array values { "none", "eighth", "sixteenth" }; };
template <> struct Names<Stroke> { static constexpr std::array values { "none", "down", "up", "pickDown", "pickUp" }; };
template <> struct Names<HarmonicType>
{
    static constexpr std::array values { "none", "natural", "artificial", "tapped", "pinch", "semi" };
};
template <> struct Names<SlideType>
{
    static constexpr std::array values { "none", "shift", "legato", "intoFromBelow", "intoFromAbove", "outDown", "outUp" };
};

// In bit order.
constexpr std::array kTechniqueNames {
    "bend",      "hammerOn", "pullOff",   "slide",       "palmMute", "harmonic", "vibrato",
    "tap",       "mute",     "accent",    "unpitchedSlide", "chord", "pinchHarmonic", "tremoloPicking",
    "slap",      "pop",      "letRing",   "staccato",    "ghostNote", "heavyAccent", "trill",
    "fadeIn",    "fadeOut",  "tremoloBar", "linkNext",   "legato"
};

// ---- writing ----

// Prints numbers with the fewest digits that read back exactly, and small objects on one line.
class JsonPrinter
{
public:
    juce::String print(const juce::var& value)
    {
        write(value, 0);
        text_ << "\n";
        return text_.toString();
    }

private:
    static bool isSmall(const juce::var& value)
    {
        const auto isPlain = [](const juce::var& v) { return !v.isObject() && !v.isArray(); };
        if (const auto* array = value.getArray())
            return std::all_of(array->begin(), array->end(), [&](const juce::var& v) { return isPlain(v) || (array->size() < 4 && isSmall(v)); });
        if (const auto* object = value.getDynamicObject())
            return std::all_of(object->getProperties().begin(), object->getProperties().end(), [&](const auto& p)
            {
                return isPlain(p.value) || (p.value.isArray() && isSmall(p.value) && p.value.size() < 12);
            });
        return true;
    }

    void newLine(int indent) { text_ << "\n" << juce::String::repeatedString(" ", indent); }

    void writeString(const juce::String& string)
    {
        text_ << "\"";
        for (const auto* c = string.toRawUTF8(); *c != 0; ++c)
        {
            if (*c == '"' || *c == '\\')
                text_ << '\\' << *c;
            else if (*c == '\n')
                text_ << "\\n";
            else if (static_cast<unsigned char>(*c) < 0x20)
                text_ << "\\u" << juce::String::toHexString(static_cast<int>(*c)).paddedLeft('0', 4);
            else
                text_ << *c;
        }
        text_ << "\"";
    }

    void write(const juce::var& value, int indent)
    {
        if (const auto* object = value.getDynamicObject())
        {
            const auto& properties = object->getProperties();
            writeAll(properties.size(), "{", "}", isSmall(value), indent, [&](int i, int inner)
            {
                writeString(properties.getName(i).toString());
                text_ << ": ";
                write(properties.getValueAt(i), inner);
            });
        }
        else if (const auto* array = value.getArray())
        {
            writeAll(array->size(), "[", "]", isSmall(value), indent, [&](int i, int inner) { write(array->getReference(i), inner); });
        }
        else if (value.isDouble())
        {
            const auto number = std::isfinite(static_cast<double>(value)) ? static_cast<double>(value) : 0.0;
            std::array<char, 32> buffer;
            auto* const last = buffer.data() + buffer.size();
            auto* end = std::to_chars(buffer.data(), last, number).ptr;
            // JUCE's parser counts the zeros after the point as digits and loses real ones.
            if (std::abs(number) < 0.1 && end - buffer.data() > 16)
                end = std::to_chars(buffer.data(), last, number, std::chars_format::scientific).ptr;
            text_.write(buffer.data(), static_cast<std::size_t>(end - buffer.data()));
        }
        else if (value.isString())
        {
            writeString(value.toString());
        }
        else if (value.isBool())
        {
            text_ << (static_cast<bool>(value) ? "true" : "false");
        }
        else if (value.isVoid() || value.isUndefined())
        {
            text_ << "null";
        }
        else
        {
            text_ << value.toString();
        }
    }

    template <typename WriteItem>
    void writeAll(int count, const char* open, const char* close, bool onOneLine, int indent, WriteItem writeItem)
    {
        text_ << open;
        for (int i = 0; i < count; ++i)
        {
            if (i > 0)
                text_ << (onOneLine ? ", " : ",");
            if (!onOneLine)
                newLine(indent + 1);
            writeItem(i, indent + 1);
        }
        if (!onOneLine && count > 0)
            newLine(indent);
        text_ << close;
    }

    juce::MemoryOutputStream text_;
};

// The double that prints like the float does: 0.3, not 0.30000001192092896.
juce::var fromFloat(float value)
{
    std::array<char, 32> buffer;
    const auto end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value).ptr;
    auto result = 0.0;
    std::from_chars(buffer.data(), end, result);
    return static_cast<float>(result) == value ? result : static_cast<double>(value);
}

juce::var fromText(const std::string& text) { return juce::String::fromUTF8(text.data(), static_cast<int>(text.size())); }

template <typename T, typename Convert>
juce::var fromList(const std::vector<T>& items, Convert convert)
{
    juce::Array<juce::var> result;
    result.ensureStorageAllocated(static_cast<int>(items.size()));
    for (const auto& item : items)
        result.add(convert(item));
    return result;
}

juce::var fromInts(const std::vector<int>& values)
{
    return fromList(values, [](int value) { return juce::var(value); });
}

class ObjectWriter
{
public:
    template <typename T>
    ObjectWriter& set(const char* name, const T& value)
    {
        object_->setProperty(name, value);
        return *this;
    }

    // Writes the value only where it says something.
    template <typename T>
    ObjectWriter& setUnless(const char* name, const T& value, const T& usual)
    {
        return value == usual ? *this : set(name, value);
    }

    ObjectWriter& setText(const char* name, const std::string& text)
    {
        return text.empty() ? *this : set(name, fromText(text));
    }

    template <typename Enum>
    ObjectWriter& setEnum(const char* name, Enum value, Enum usual)
    {
        return value == usual ? *this : set(name, juce::String(Names<Enum>::values[static_cast<std::size_t>(value)]));
    }

    juce::var get() const { return object_.get(); }

private:
    juce::DynamicObject::Ptr object_ { new juce::DynamicObject() };
};

juce::var fromCurve(const std::vector<CurvePoint>& curve)
{
    return fromList(curve, [](const CurvePoint& point)
    {
        return juce::var(juce::Array<juce::var> { fromFloat(point.position), fromFloat(point.semitones) });
    });
}

juce::var fromTechniques(std::uint32_t mask)
{
    juce::Array<juce::var> names;
    for (std::size_t bit = 0; bit < 32; ++bit)
        if (mask & (1u << bit))
            names.add(bit < kTechniqueNames.size() ? juce::var(kTechniqueNames[bit]) : juce::var(static_cast<int>(bit)));
    return names;
}

juce::var fromGrace(const GraceNote& grace)
{
    const GraceNote usual;
    return ObjectWriter()
        .set("fret", grace.fret)
        .setUnless("denominator", grace.denominator, usual.denominator)
        .setUnless("onBeat", grace.onBeat, usual.onBeat)
        .setUnless("dead", grace.dead, usual.dead)
        .setEnum("slide", grace.slide, usual.slide)
        .setUnless("hammer", grace.hammer, usual.hammer)
        .get();
}

juce::var fromNote(const ScoreNote& note)
{
    const ScoreNote usual;
    ObjectWriter out;
    out.set("string", note.stringIndex).set("fret", note.fret).setUnless("tied", note.tied, usual.tied);
    if (note.techniques != 0)
        out.set("techniques", fromTechniques(note.techniques));
    if (!note.bend.empty())
        out.set("bend", fromCurve(note.bend));
    if (!note.tremoloBar.empty())
        out.set("tremoloBar", fromCurve(note.tremoloBar));
    out.setEnum("harmonic", note.harmonic, usual.harmonic).setEnum("slide", note.slide, usual.slide);
    if (note.grace)
        out.set("grace", fromGrace(*note.grace));
    return out.setUnless("slideOutFret", note.slideOutFret, usual.slideOutFret)
        .setUnless("trillFret", note.trillFret, usual.trillFret)
        .setUnless("trillDenominator", note.trillDenominator, usual.trillDenominator)
        .setUnless("tremoloPicking", note.tremoloPickingDenominator, usual.tremoloPickingDenominator)
        .setUnless("finger", note.leftHandFinger, usual.leftHandFinger)
        .get();
}

juce::var fromBeat(const Beat& beat)
{
    const Beat usual;
    ObjectWriter out;
    out.set("duration", beat.duration.denominator)
        .setUnless("dots", beat.duration.dots, usual.duration.dots);
    if (beat.duration.tupletNotes != 1 || beat.duration.tupletSpace != 1)
        out.set("tuplet", fromInts({ beat.duration.tupletNotes, beat.duration.tupletSpace }));
    out.setUnless("velocity", beat.velocity, usual.velocity)
        .setEnum("stroke", beat.stroke, usual.stroke)
        .setText("text", beat.text);
    if (beat.chord)
    {
        ObjectWriter chord;
        chord.set("name", fromText(beat.chord->name)).set("frets", fromInts(beat.chord->frets));
        if (!beat.chord->fingers.empty())
            chord.set("fingers", fromInts(beat.chord->fingers));
        out.set("chord", chord.set("baseFret", beat.chord->baseFret).get());
    }
    if (!beat.notes.empty())
        out.set("notes", fromList(beat.notes, fromNote));
    return out.get();
}

juce::var fromTrackMeasure(const TrackMeasure& measure)
{
    juce::Array<juce::var> voices;
    const auto used = !measure.voices[1].beats.empty() ? 2u : !measure.voices[0].beats.empty() ? 1u : 0u;
    for (std::size_t i = 0; i < used; ++i)
        voices.add(fromList(measure.voices[i].beats, fromBeat));
    ObjectWriter out;
    out.setEnum("clef", measure.clef, Clef::treble);
    if (!voices.isEmpty())
        out.set("voices", voices);
    return out.get();
}

juce::var fromHeader(const MeasureHeader& header)
{
    const MeasureHeader usual;
    ObjectWriter out;
    out.set("time", fromInts({ header.numerator, header.denominator }));
    if (header.tempoBpm)
        out.set("tempo", *header.tempoBpm);
    out.setUnless("key", header.keySignature, usual.keySignature)
        .setUnless("minor", header.minorKey, usual.minorKey)
        .setEnum("tripletFeel", header.tripletFeel, usual.tripletFeel)
        .setUnless("repeatOpen", header.repeatOpen, usual.repeatOpen)
        .setUnless("repeatClose", header.repeatCloseCount, usual.repeatCloseCount);
    if (header.alternateEndings != 0)
    {
        std::vector<int> passes;
        for (int i = 0; i < 32; ++i)
            if (header.alternateEndings & (1u << i))
                passes.push_back(i + 1);
        out.set("endings", fromInts(passes));
    }
    return out.setText("label", header.label).get();
}

juce::var fromTrack(const ScoreTrack& track)
{
    const ScoreTrack usual;
    return ObjectWriter()
        .set("name", fromText(track.name))
        .setEnum("role", track.role, usual.role)
        .set("tuning", fromInts(track.tuningMidi))
        .setUnless("capo", track.capo, usual.capo)
        .set("program", track.midiProgram)
        .setUnless("percussion", track.percussion, usual.percussion)
        .set("colour", juce::String::toHexString(static_cast<int>(track.colourArgb)).paddedLeft('0', 8))
        .set("volume", fromFloat(track.volume))
        .set("pan", fromFloat(track.pan))
        .setUnless("muted", track.muted, usual.muted)
        .set("measures", fromList(track.measures, fromTrackMeasure))
        .get();
}

// Portable when the audio travels with the project, absolute otherwise.
juce::String storedAudioPath(const std::string& path, const juce::File& folder)
{
    const auto text = juce::String::fromUTF8(path.c_str());
    if (!juce::File::isAbsolutePath(text) || !juce::File(text).isAChildOf(folder))
        return text;
    return juce::File(text).getRelativePathFrom(folder).replaceCharacter('\\', '/');
}

// ---- reading ----

const juce::var& at(const juce::var& list, int index)
{
    static const juce::var nothing;
    const auto* array = list.getArray();
    return array != nullptr && index < array->size() ? array->getReference(index) : nothing;
}

template <typename Enum>
Enum toEnum(const juce::var& value, Enum fallback)
{
    const auto& names = Names<Enum>::values;
    const auto text = value.toString();
    for (std::size_t i = 0; i < names.size(); ++i)
        if (text == names[i])
            return static_cast<Enum>(i);
    return fallback;
}

int toInt(const juce::var& value, int fallback)
{
    return value.isInt() || value.isInt64() || value.isDouble() ? static_cast<int>(juce::jlimit(-2.0e9, 2.0e9, static_cast<double>(value)))
                                                                : fallback;
}

double toDouble(const juce::var& value, double fallback)
{
    return value.isInt() || value.isInt64() || value.isDouble() ? static_cast<double>(value) : fallback;
}

bool toBool(const juce::var& value, bool fallback) { return value.isBool() ? static_cast<bool>(value) : fallback; }
std::string toText(const juce::var& value) { return value.isString() ? value.toString().toStdString() : std::string(); }

template <typename Convert>
auto toList(const juce::var& value, Convert convert)
{
    std::vector<decltype(convert(value))> result;
    if (const auto* array = value.getArray())
    {
        result.reserve(static_cast<std::size_t>(array->size()));
        for (const auto& item : *array)
            result.push_back(convert(item));
    }
    return result;
}

std::vector<int> toInts(const juce::var& value)
{
    return toList(value, [](const juce::var& item) { return toInt(item, 0); });
}

std::vector<CurvePoint> toCurve(const juce::var& value)
{
    return toList(value, [](const juce::var& point)
    {
        return CurvePoint { static_cast<float>(toDouble(at(point, 0), 0.0)), static_cast<float>(toDouble(at(point, 1), 0.0)) };
    });
}

std::uint32_t toTechniques(const juce::var& value)
{
    std::uint32_t mask = 0;
    if (const auto* names = value.getArray())
        for (const auto& name : *names)
        {
            const auto known = std::find(kTechniqueNames.begin(), kTechniqueNames.end(), name.toString().toStdString());
            const auto bit = known != kTechniqueNames.end() ? static_cast<int>(known - kTechniqueNames.begin()) : toInt(name, -1);
            if (bit >= 0 && bit < 32)
                mask |= 1u << bit;
        }
    return mask;
}

GraceNote toGrace(const juce::var& value)
{
    const GraceNote usual;
    return { toInt(value["fret"], usual.fret),           toInt(value["denominator"], usual.denominator),
             toBool(value["onBeat"], usual.onBeat),      toBool(value["dead"], usual.dead),
             toEnum(value["slide"], usual.slide),        toBool(value["hammer"], usual.hammer) };
}

ScoreNote toNote(const juce::var& value)
{
    ScoreNote note;
    note.stringIndex = toInt(value["string"], note.stringIndex);
    note.fret = toInt(value["fret"], note.fret);
    note.tied = toBool(value["tied"], note.tied);
    note.techniques = toTechniques(value["techniques"]);
    note.bend = toCurve(value["bend"]);
    note.tremoloBar = toCurve(value["tremoloBar"]);
    note.harmonic = toEnum(value["harmonic"], note.harmonic);
    note.slide = toEnum(value["slide"], note.slide);
    note.slideOutFret = toInt(value["slideOutFret"], note.slideOutFret);
    if (value["grace"].isObject())
        note.grace = toGrace(value["grace"]);
    note.trillFret = toInt(value["trillFret"], note.trillFret);
    note.trillDenominator = toInt(value["trillDenominator"], note.trillDenominator);
    note.tremoloPickingDenominator = toInt(value["tremoloPicking"], note.tremoloPickingDenominator);
    note.leftHandFinger = toInt(value["finger"], note.leftHandFinger);
    return note;
}

Beat toBeat(const juce::var& value)
{
    Beat beat;
    const auto& tuplet = value["tuplet"];
    beat.duration = { toInt(value["duration"], 4), toInt(value["dots"], 0), toInt(at(tuplet, 0), 1), toInt(at(tuplet, 1), 1) };
    beat.velocity = toInt(value["velocity"], beat.velocity);
    beat.stroke = toEnum(value["stroke"], beat.stroke);
    beat.text = toText(value["text"]);
    if (const auto& chord = value["chord"]; chord.isObject())
        beat.chord = ScoreChord { toText(chord["name"]), toInts(chord["frets"]), toInts(chord["fingers"]), toInt(chord["baseFret"], 1) };
    beat.notes = toList(value["notes"], toNote);
    return beat;
}

TrackMeasure toTrackMeasure(const juce::var& value)
{
    TrackMeasure measure;
    measure.clef = toEnum(value["clef"], measure.clef);
    const auto& voices = value["voices"];
    for (std::size_t i = 0; i < measure.voices.size(); ++i)
        measure.voices[i].beats = toList(at(voices, static_cast<int>(i)), toBeat);
    return measure;
}

MeasureHeader toHeader(const juce::var& value)
{
    MeasureHeader header;
    const auto& time = value["time"];
    header.numerator = toInt(at(time, 0), header.numerator);
    header.denominator = toInt(at(time, 1), header.denominator);
    if (value.hasProperty("tempo"))
        header.tempoBpm = toDouble(value["tempo"], 0.0);
    header.keySignature = toInt(value["key"], header.keySignature);
    header.minorKey = toBool(value["minor"], header.minorKey);
    header.tripletFeel = toEnum(value["tripletFeel"], header.tripletFeel);
    header.repeatOpen = toBool(value["repeatOpen"], header.repeatOpen);
    header.repeatCloseCount = toInt(value["repeatClose"], header.repeatCloseCount);
    for (const auto pass : toInts(value["endings"]))
        if (pass >= 1 && pass <= 32)
            header.alternateEndings |= 1u << (pass - 1);
    header.label = toText(value["label"]);
    return header;
}

ScoreTrack toTrack(const juce::var& value)
{
    ScoreTrack track;
    track.name = toText(value["name"]);
    track.role = toEnum(value["role"], track.role);
    track.tuningMidi = toInts(value["tuning"]);
    track.capo = toInt(value["capo"], track.capo);
    track.midiProgram = toInt(value["program"], track.midiProgram);
    track.percussion = toBool(value["percussion"], track.percussion);
    if (value["colour"].isString())
        track.colourArgb = static_cast<std::uint32_t>(value["colour"].toString().getHexValue32());
    track.volume = static_cast<float>(toDouble(value["volume"], track.volume));
    track.pan = static_cast<float>(toDouble(value["pan"], track.pan));
    track.muted = toBool(value["muted"], track.muted);
    track.measures = toList(value["measures"], toTrackMeasure);
    return track;
}
} // namespace

bool looksLikeProject(const juce::String& start) { return start.trimStart().startsWithChar('{') && start.contains(kFormatName); }

Score readProject(const juce::String& json, const juce::File& folder, juce::var& extras, Warnings& warnings)
{
    const auto root = parseJson(json);
    if (toInt(root["version"], 0) > kFormatVersion)
        warnings.add("The project was saved by a newer version of ToanJam, so parts of it may be missing");

    Score score;
    score.title = toText(root["title"]);
    score.artist = toText(root["artist"]);
    score.album = toText(root["album"]);
    score.author = toText(root["author"]);
    score.comments = toText(root["comments"]);
    score.initialTempoBpm = toDouble(root["tempo"], score.initialTempoBpm);
    if (const auto& audio = root["backingAudio"]; audio.isString())
    {
        const auto path = audio.toString();
        score.backingAudioPath = (juce::File::isAbsolutePath(path) ? path : folder.getChildFile(path).getFullPathName()).toStdString();
    }
    score.syncPoints = toList(root["syncPoints"], [](const juce::var& point)
    {
        return SyncPoint { toInt(point["measure"], -1), toDouble(point["seconds"], 0.0), toInt(point["tick"], 0) };
    });
    score.measures = toList(root["measures"], toHeader);
    score.tracks = toList(root["tracks"], toTrack);
    extras = root["app"];
    return score;
}

ScoreMeta readProjectMeta(const juce::String& start)
{
    // Both come before anything of variable size, so the start of the file is enough.
    const auto valueOf = [&](const char* name) -> juce::String
    {
        const auto after = start.fromFirstOccurrenceOf("\"" + juce::String(name) + "\": \"", false, false);
        auto end = 0;
        while (end < after.length() && after[end] != '"')
            end += after[end] == '\\' ? 2 : 1;
        juce::var text;
        const auto quoted = "\"" + after.substring(0, end) + "\"";
        auto p = quoted.getCharPointer();
        return after.isNotEmpty() && juce::JSON::parseQuotedString(p, text).wasOk() ? text.toString() : juce::String();
    };
    return { valueOf("title"), valueOf("artist") };
}

juce::MemoryBlock writeProject(const Score& score, const juce::File& folder, const juce::var& extras)
{
    ObjectWriter out;
    out.set("format", kFormatName)
        .set("version", kFormatVersion)
        .set("title", fromText(score.title))
        .set("artist", fromText(score.artist))
        .setText("album", score.album)
        .setText("author", score.author)
        .setText("comments", score.comments)
        .set("tempo", score.initialTempoBpm);
    if (score.backingAudioPath)
        out.set("backingAudio", storedAudioPath(*score.backingAudioPath, folder));
    if (!score.syncPoints.empty())
        out.set("syncPoints", fromList(score.syncPoints, [](const SyncPoint& point)
        {
            return ObjectWriter()
                .set("measure", point.measureIndex)
                .setUnless("tick", point.tick, 0)
                .set("seconds", point.audioSec)
                .get();
        }));
    if (!extras.isVoid())
        out.set("app", extras);
    out.set("measures", fromList(score.measures, fromHeader)).set("tracks", fromList(score.tracks, fromTrack));

    const auto text = JsonPrinter().print(out.get());
    return { text.toRawUTF8(), text.getNumBytesAsUTF8() };
}

} // namespace toanjam::formats
