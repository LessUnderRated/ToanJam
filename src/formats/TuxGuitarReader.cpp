// TuxGuitar files: the binary format of versions 1.0 to 1.5 and the zipped XML of 2.x. The
// layouts follow TuxGuitar itself (LGPL-2.1, Julian Gabriel Casadesus and contributors).

#include <algorithm>
#include <array>
#include <map>

#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"
#include "formats/UntrustedText.h"
#include "ingest/ByteReader.h"

namespace toanjam::formats
{

namespace
{
constexpr int kDrumBank = 128;
constexpr int kDrumChannel = 9;

struct Channel
{
    int program = 25;
    int volume = 127;
    int balance = 64;
    bool isDrums = false;
};

int keyFromIndex(int index) { return index <= 7 ? index : 7 - index; } // flats follow the sharps

Clef clefFromIndex(int index)
{
    return index == 2 ? Clef::bass : index == 3 ? Clef::tenor : index == 4 ? Clef::alto : Clef::treble;
}

HarmonicType harmonicFromIndex(int index)
{
    constexpr std::array types { HarmonicType::none,  HarmonicType::natural, HarmonicType::artificial, HarmonicType::tapped,
                                 HarmonicType::pinch, HarmonicType::semi };
    return index > 0 && index < static_cast<int>(types.size()) ? types[static_cast<std::size_t>(index)] : HarmonicType::none;
}

// What both versions share: a song under construction.
class TuxGuitarSong
{
public:
    explicit TuxGuitarSong(Warnings& warnings)
        : warnings_(warnings)
    {
    }

protected:
    // The parts of one measure, placed by tick.
    struct PlacedVoices
    {
        std::array<std::vector<PlacedBeat>, 2> voices;
    };

    // Text, chord and stroke belong to a moment; they go to the first voice that plays then.
    static void addMoment(PlacedVoices& placed, int start, const Beat& shared, std::array<std::optional<Beat>, 2> voices)
    {
        auto isShared = false;
        for (std::size_t v = 0; v < 2; ++v)
        {
            if (!voices[v])
                continue;
            if (!isShared)
            {
                voices[v]->text = shared.text;
                voices[v]->chord = shared.chord;
                isShared = true;
            }
            voices[v]->stroke = shared.stroke;
            placed.voices[v].push_back({ start, std::move(*voices[v]) });
        }
    }

    void finishMeasure(TrackMeasure& measure, PlacedVoices placed, int ticks)
    {
        for (std::size_t v = 0; v < 2; ++v)
        {
            beatCount_ += placed.voices[v].size();
            if (beatCount_ > kMaxBeats)
                throw FormatError("The file is too large");
            measure.voices[v] = joinBeats(std::move(placed.voices[v]), v == 0 ? 0 : ticks);
        }
    }

    // Strings arrive from the highest down. An offset is a capo, or a tuning down when negative.
    static void setUpStrings(ScoreTrack& track, std::vector<int> tuning, int offset, const Channel& channel)
    {
        std::reverse(tuning.begin(), tuning.end());
        if (offset < 0)
            for (auto& pitch : tuning)
                pitch += offset;
        track.tuningMidi = std::move(tuning);
        track.capo = std::max(0, offset);
        track.midiProgram = channel.program;
        track.volume = static_cast<float>(channel.volume) / 127.0f;
        track.pan = std::clamp(static_cast<float>(channel.balance - 64) / 63.0f, -1.0f, 1.0f);
        track.percussion = channel.isDrums;
        const auto strings = static_cast<int>(track.tuningMidi.size());
        for (auto& measure : track.measures)
            for (auto& voice : measure.voices)
                for (auto& beat : voice.beats)
                    for (auto& note : beat.notes)
                        note.stringIndex = strings - note.stringIndex; // numbered from one at the highest
    }

    void addNote(Beat& beat, ScoreNote note, int velocity)
    {
        if (beat.notes.empty())
            beat.velocity = velocity;
        else if (beat.velocity != velocity)
            warnings_.lost("different dynamics within a chord");
        flagDetails(note);
        beat.notes.push_back(std::move(note));
    }

    void applyTransition(GraceNote& grace, int transition)
    {
        if (transition == 1)
            grace.slide = SlideType::legato;
        else if (transition == 2)
            warnings_.lost("bends from grace notes");
        else if (transition == 3)
            grace.hammer = true;
    }

    Score finish()
    {
        for (auto& track : score_.tracks)
        {
            resolveTiedFrets(track);
            moveHammersToTargets(track);
            if (track.percussion)
            {
                makePercussion(track);
                for (auto& measure : track.measures)
                    measure.clef = Clef::percussion;
            }
            track.role = guessRole(track);
        }
        extendAlternateEndings(score_.measures);
        return std::move(score_);
    }

    Warnings& warnings_;
    Score score_;
    std::map<int, Channel> channels_;

private:
    std::size_t beatCount_ = 0;
};

// ---- 1.0 to 1.5 ----

const juce::String kBinaryHeading = "TuxGuitar File Format - ";

class BinaryReader final : private TuxGuitarSong
{
public:
    BinaryReader(Bytes bytes, Warnings& warnings)
        : TuxGuitarSong(warnings)
        , in_(bytes)
    {
        const auto version = juce::String::fromUTF8(readText().c_str()).fromFirstOccurrenceOf(kBinaryHeading, false, false);
        minor_ = version.fromFirstOccurrenceOf(".", false, false).getIntValue();
        if (!version.startsWith("1.") || minor_ > 5)
            throw FormatError("This version of TuxGuitar is not supported");
    }

    ScoreMeta readMeta()
    {
        const auto title = readText();
        return { juce::String::fromUTF8(title.c_str()), juce::String::fromUTF8(readText().c_str()) };
    }

    Score read()
    {
        score_.title = readText();
        score_.artist = readText();
        score_.album = readText();
        score_.author = readText();
        if (minor_ >= 2)
        {
            const auto date = readText();
            const auto copyright = readText();
            const auto writer = readText();
            const auto transcriber = readText();
            score_.comments = readLongText();
            appendLine(score_.comments, "Date", date);
            appendLine(score_.comments, "Copyright", copyright);
            appendLine(score_.comments, "Tabbed by", writer);
            appendLine(score_.comments, "Transcribed by", transcriber);
        }
        if (minor_ >= 3)
            for (auto count = in_.readU8(); count > 0; --count)
                readChannel();

        const auto measureCount = in_.readU16BE();
        checkScoreSize(measureCount, 0);
        for (int i = 0; i < measureCount; ++i)
            readHeader(i);
        const auto trackCount = in_.readU8();
        checkScoreSize(measureCount, trackCount);
        for (int i = 0; i < trackCount; ++i)
            readTrack(i == 0);
        return finish();
    }

private:
    std::string readCharacters(std::size_t count)
    {
        std::vector<juce::juce_wchar> text;
        for (std::size_t i = 0; i < count; ++i)
        {
            juce::juce_wchar c = in_.readU16BE();
            if (c >= 0xd800 && c < 0xdc00 && i + 1 < count)
            {
                c = 0x10000 + ((c - 0xd800) << 10) + ((in_.readU16BE() - 0xdc00) & 0x3ff);
                ++i;
            }
            text.push_back(c >= 0xd800 && c < 0xe000 ? juce::juce_wchar { 0xfffd } : c);
        }
        text.push_back(0);
        return juce::String(juce::CharPointer_UTF32(text.data())).toStdString();
    }

    std::string readText() { return readCharacters(in_.readU8()); }

    std::string readLongText()
    {
        const auto count = in_.readU32BE();
        if (count > in_.remaining() / 2)
            throw FormatError("The file is damaged or incomplete");
        return readCharacters(count);
    }

    void readChannel()
    {
        const auto id = in_.readU16BE();
        Channel channel;
        channel.isDrums = in_.readU8() == kDrumBank;
        channel.program = in_.readU8();
        channel.volume = in_.readU8();
        channel.balance = in_.readU8();
        in_.skip(4); // chorus, reverb, phaser, tremolo
        readText();
        for (auto count = in_.readU16BE(); count > 0; --count)
        {
            readText();
            readLongText();
        }
        channels_[id] = channel;
    }

    // Until 1.2 every track described its own channel.
    Channel readTrackChannel(bool& isMuted)
    {
        if (minor_ == 0)
            isMuted = (in_.readU8() & 0x02) != 0;
        Channel channel;
        channel.isDrums = in_.readU8() == kDrumChannel;
        in_.skip(1); // effect channel
        channel.program = in_.readU8();
        channel.volume = in_.readU8();
        channel.balance = in_.readU8();
        in_.skip(4);
        return channel;
    }

    void readHeader(int index)
    {
        const auto flags = in_.readU8();
        MeasureHeader header;
        if (index > 0)
        {
            const auto& previous = score_.measures.back();
            header.numerator = previous.numerator;
            header.denominator = previous.denominator;
            header.tripletFeel = previous.tripletFeel;
        }
        if (flags & 0x01)
        {
            const auto numerator = in_.readU8();
            setTimeSignature(header, numerator, readDuration().denominator);
        }
        const auto tempo = (flags & 0x02) != 0 ? int { in_.readU16BE() } : 0;
        header.repeatOpen = (flags & 0x04) != 0;
        if (flags & 0x08)
            header.repeatCloseCount = std::max(1, in_.readU16BE() + 1);
        if (flags & 0x10)
            header.alternateEndings = in_.readU8();
        if (flags & 0x20)
        {
            header.label = readText();
            in_.skip(3); // colour
        }
        if (flags & 0x40)
        {
            const auto feel = in_.readU8();
            header.tripletFeel = feel == 2 ? TripletFeel::eighth : feel == 3 ? TripletFeel::sixteenth : TripletFeel::none;
        }
        score_.measures.push_back(std::move(header));
        if (tempo > 0)
            setTempo(score_, index, tempo);
    }

    void readTrack(bool isFirst)
    {
        const auto flags = in_.readU8();
        ScoreTrack track;
        track.name = readText();
        track.muted = minor_ >= 1 && (flags & 0x02) != 0;
        const auto channel = minor_ >= 3 ? channels_[in_.readU16BE()] : readTrackChannel(track.muted);

        auto clef = Clef::treble;
        auto key = 0;
        for (auto& header : score_.measures)
        {
            auto& measure = track.measures.emplace_back();
            const auto changes = in_.readU8();
            finishMeasure(measure, minor_ == 0 ? readSingleVoice() : readVoices(), header.ticks());
            if (changes & 0x01)
                clef = clefFromIndex(in_.readU8());
            if (changes & 0x02)
                key = keyFromIndex(in_.readU8());
            measure.clef = clef;
            if (isFirst)
                header.keySignature = key;
        }

        std::vector<int> tuning(in_.readU8());
        for (auto& pitch : tuning)
            pitch = in_.readI8();
        const auto offset = in_.readI8() - 24;
        const auto red = in_.readU8();
        const auto green = in_.readU8();
        const auto blue = in_.readU8();
        track.colourArgb = juce::Colour(red, green, blue).getARGB();
        if (flags & (minor_ == 0 ? 0x01 : 0x04))
        {
            in_.skip(2); // first measure
            appendLine(score_.comments, "Lyrics", readLongText());
        }
        setUpStrings(track, std::move(tuning), offset, channel);
        score_.tracks.push_back(std::move(track));
    }

    PlacedVoices readSingleVoice()
    {
        PlacedVoices placed;
        Duration duration;
        auto velocity = velocityOf(6);
        auto start = 0;
        for (auto flags = 0x01; flags & 0x01;)
        {
            flags = in_.readU8();
            if (flags & 0x02)
                duration = readDuration();
            Beat beat;
            beat.duration = duration;
            if (flags & 0x04)
                readNotes(beat, velocity);
            if (flags & 0x08)
                beat.chord = readChord();
            if (flags & 0x10)
                beat.text = readText();
            const auto shared = beat;
            addMoment(placed, start, shared, { std::move(beat), std::nullopt });
            start += duration.ticks();
        }
        return placed;
    }

    PlacedVoices readVoices()
    {
        struct VoiceState
        {
            int flags = 0;
            int start = 0;
            Duration duration;
            int velocity = velocityOf(6);
        };
        PlacedVoices placed;
        std::array<VoiceState, 2> states;
        auto now = 0;
        for (auto flags = 0x01; flags & 0x01;)
        {
            flags = in_.readU8();
            // The next moment is where the first voice still ahead of this one goes on.
            auto next = -1;
            for (const auto& state : states)
                if (state.start > now && (next < 0 || state.start < next))
                    next = state.start;
            now = std::max(now, next);

            std::array<std::optional<Beat>, 2> beats;
            for (std::size_t v = 0; v < 2; ++v)
            {
                auto& state = states[v];
                const auto shift = static_cast<int>(v) * 2;
                if ((flags & (0x10 << shift)) == 0)
                    continue;
                if (flags & (0x20 << shift))
                    state.flags = in_.readU8();
                if (state.flags & 0x02)
                    state.duration = readDuration();
                auto& beat = beats[v].emplace();
                beat.duration = state.duration;
                if (state.flags & 0x01)
                    readNotes(beat, state.velocity);
                state.start += state.duration.ticks();
            }

            Beat shared;
            if (flags & 0x02)
            {
                const auto direction = in_.readI8();
                in_.skip(1); // speed
                shared.stroke = direction > 0 ? Stroke::up : direction < 0 ? Stroke::down : Stroke::none;
            }
            if (flags & 0x04)
                shared.chord = readChord();
            if (flags & 0x08)
                shared.text = readText();
            addMoment(placed, now, shared, std::move(beats));
        }
        return placed;
    }

    Duration readDuration()
    {
        const auto flags = in_.readU8();
        const auto value = in_.readU8();
        auto notes = 1;
        auto space = 1;
        if (flags & 0x04)
        {
            notes = in_.readU8();
            space = in_.readU8();
        }
        if (value == 0 || value > 64 || notes == 0 || notes > 64 || space == 0 || space > 64)
            throw FormatError("The file is damaged");
        return makeDuration(value, (flags & 0x02) != 0 ? 2 : (flags & 0x01) != 0 ? 1 : 0, notes, space);
    }

    ScoreChord readChord()
    {
        ScoreChord chord;
        chord.frets.resize(in_.readU8());
        chord.name = readText();
        chord.baseFret = std::max<int>(1, in_.readI8());
        for (auto& fret : chord.frets)
            fret = in_.readI8();
        std::reverse(chord.frets.begin(), chord.frets.end());
        return chord;
    }

    void readNotes(Beat& beat, int& velocity)
    {
        for (auto flags = 0x01; flags & 0x01;)
        {
            flags = in_.readU8();
            ScoreNote note;
            note.fret = in_.readI8();
            note.stringIndex = in_.readI8();
            note.tied = (flags & 0x02) != 0;
            if (flags & 0x08)
                velocity = in_.readU8();
            if (flags & 0x04)
                readEffects(note);
            addNote(beat, std::move(note), velocity);
        }
    }

    void readEffects(ScoreNote& note)
    {
        const auto flags = in_.readU24BE();
        if (flags & 0x01)
            note.bend = readCurve(0, 2.0f);
        if (flags & 0x02)
            note.tremoloBar = readCurve(12, 1.0f);
        if (flags & 0x04)
        {
            const auto type = in_.readU8();
            note.harmonic = harmonicFromIndex(type);
            if (type != 1)
                in_.skip(1); // touch point
        }
        if (flags & 0x08)
        {
            GraceNote grace;
            const auto graceFlags = in_.readU8();
            grace.dead = (graceFlags & 0x01) != 0;
            grace.onBeat = (graceFlags & 0x02) != 0;
            grace.fret = in_.readU8();
            grace.denominator = 128 >> std::clamp<int>(in_.readU8(), 1, 3);
            in_.skip(1); // dynamic
            applyTransition(grace, in_.readU8());
            note.grace = grace;
        }
        if (flags & 0x10)
        {
            note.trillFret = in_.readU8();
            note.trillDenominator = in_.readU8();
        }
        if (flags & 0x20)
            note.tremoloPickingDenominator = in_.readU8();

        constexpr std::array techniques { Technique::vibrato,  Technique::mute,     Technique::slide,     Technique::hammerOn,
                                          Technique::ghostNote, Technique::accent,  Technique::heavyAccent, Technique::palmMute,
                                          Technique::staccato, Technique::tap,      Technique::slap,      Technique::pop,
                                          Technique::fadeIn,   Technique::letRing };
        for (std::size_t i = 0; i < techniques.size(); ++i)
            if (flags & (0x40u << i))
                note.techniques |= techniques[i];
        if (flags & 0x100)
            note.slide = SlideType::shift;
    }

    std::vector<CurvePoint> readCurve(int zero, float unitsPerSemitone)
    {
        std::vector<CurvePoint> curve(in_.readU8());
        for (auto& point : curve)
        {
            point.position = static_cast<float>(in_.readU8()) / 12.0f;
            point.semitones = static_cast<float>(in_.readI8() - zero) / unitsPerSemitone;
        }
        return curve;
    }

    ingest::ByteReader in_;
    int minor_ = 0;
};

// ---- 2.x ----

class XmlReader final : private TuxGuitarSong
{
public:
    XmlReader(const juce::XmlElement& song, Warnings& warnings)
        : TuxGuitarSong(warnings)
        , song_(song)
    {
    }

    Score read()
    {
        const auto text = [&](const char* name) { return childText(song_, name).toStdString(); };
        score_.title = text("name");
        score_.artist = text("artist");
        score_.album = text("album");
        score_.author = text("author");
        score_.comments = text("comments");
        appendLine(score_.comments, "Date", text("date"));
        appendLine(score_.comments, "Copyright", text("copyright"));
        appendLine(score_.comments, "Tabbed by", text("writer"));
        appendLine(score_.comments, "Transcribed by", text("transcriber"));
        for (const auto* element : song_.getChildWithTagNameIterator("TGChannel"))
        {
            Channel channel;
            channel.isDrums = childInt(*element, "bank") == kDrumBank;
            channel.program = childInt(*element, "program");
            channel.volume = childInt(*element, "volume", channel.volume);
            channel.balance = childInt(*element, "balance", channel.balance);
            channels_[childInt(*element, "id")] = channel;
        }
        for (const auto* element : song_.getChildWithTagNameIterator("TGMeasureHeader"))
            readHeader(*element);
        checkScoreSize(static_cast<std::int64_t>(score_.measures.size()), song_.getNumChildElements() > 0 ? 1 : 0);
        for (const auto* element : song_.getChildWithTagNameIterator("TGTrack"))
        {
            checkScoreSize(static_cast<std::int64_t>(score_.measures.size()), static_cast<std::int64_t>(score_.tracks.size()) + 1);
            readTrack(*element);
        }
        return finish();
    }

private:
    static bool has(const juce::XmlElement& element, const char* child) { return element.getChildByName(child) != nullptr; }

    void readHeader(const juce::XmlElement& element)
    {
        MeasureHeader header;
        if (!score_.measures.empty())
        {
            header.numerator = score_.measures.back().numerator;
            header.denominator = score_.measures.back().denominator;
        }
        if (const auto* time = element.getChildByName("timeSignature"))
            setTimeSignature(header, time->getIntAttribute("numerator", 4), time->getIntAttribute("denominator", 4));
        header.repeatOpen = has(element, "repeatOpen");
        if (has(element, "repeatClose"))
            header.repeatCloseCount = std::clamp(childInt(element, "repeatClose"), 0, 99) + 1;
        if (const auto* endings = element.getChildByName("repeatAlternative"))
            for (const auto* ending : endings->getChildWithTagNameIterator("alternative"))
                if (const auto pass = ending->getAllSubText().getIntValue(); pass >= 1 && pass <= 32)
                    header.alternateEndings |= 1u << (pass - 1);
        header.label = childText(element, "marker").toStdString();
        const auto feel = childText(element, "tripletFeel");
        header.tripletFeel = feel == "eighth" ? TripletFeel::eighth : feel == "sixteenth" ? TripletFeel::sixteenth : TripletFeel::none;
        score_.measures.push_back(std::move(header));

        if (const auto* tempo = element.getChildByName("tempo"))
        {
            const auto base = std::clamp(tempo->getIntAttribute("base", 4), 1, 64);
            const auto dotted = tempo->getStringAttribute("dotted") == "true" ? 1.5 : 1.0;
            setTempo(score_, static_cast<int>(score_.measures.size()) - 1, tempo->getAllSubText().getDoubleValue() * 4.0 / base * dotted);
        }
    }

    void readTrack(const juce::XmlElement& element)
    {
        ScoreTrack track;
        track.name = childText(element, "name").toStdString();
        track.muted = childText(element, "soloMute") == "mute";
        if (const auto* colour = element.getChildByName("color"))
            track.colourArgb = juce::Colour(static_cast<juce::uint8>(colour->getIntAttribute("R")),
                                            static_cast<juce::uint8>(colour->getIntAttribute("G")),
                                            static_cast<juce::uint8>(colour->getIntAttribute("B"))).getARGB();
        appendLine(score_.comments, "Lyrics", childText(element, "TGLyric").toStdString());
        std::vector<int> tuning;
        for (const auto* string : element.getChildWithTagNameIterator("TGString"))
            tuning.push_back(string->getAllSubText().getIntValue());

        auto clef = Clef::treble;
        auto key = 0;
        juce::int64 measureStart = kPrecisePerQuarter; // TuxGuitar starts counting at one quarter
        for (const auto* measureElement : element.getChildWithTagNameIterator("TGMeasure"))
        {
            const auto index = track.measures.size();
            if (index == score_.measures.size())
                break;
            auto& header = score_.measures[index];
            auto& measure = track.measures.emplace_back();
            if (const auto text = childText(*measureElement, "clef"); text.isNotEmpty())
                clef = text == "bass" ? Clef::bass : text == "tenor" ? Clef::tenor : text == "alto" ? Clef::alto : Clef::treble;
            key = has(*measureElement, "keySignature") ? keyFromIndex(childInt(*measureElement, "keySignature")) : key;
            measure.clef = clef;
            if (score_.tracks.empty())
                header.keySignature = key;

            PlacedVoices placed;
            for (const auto* beat : measureElement->getChildWithTagNameIterator("TGBeat"))
                readBeat(*beat, placed, measureStart);
            finishMeasure(measure, std::move(placed), header.ticks());
            measureStart += header.ticks() * kPrecisePerTick;
        }
        setUpStrings(track, std::move(tuning), childInt(element, "offset"), channels_[childInt(element, "channelId")]);
        track.measures.resize(score_.measures.size());
        score_.tracks.push_back(std::move(track));
    }

    void readBeat(const juce::XmlElement& element, PlacedVoices& placed, juce::int64 measureStart)
    {
        Beat shared;
        shared.text = childText(element, "text").toStdString();
        if (const auto* chord = element.getChildByName("chord"))
            shared.chord = readChord(*chord);
        if (const auto* stroke = element.getChildByName("stroke"))
            shared.stroke = stroke->getStringAttribute("direction") == "up" ? Stroke::up : Stroke::down;
        else if (const auto pick = childText(element, "pickStroke"); pick.isNotEmpty())
            shared.stroke = pick == "up" ? Stroke::pickUp : Stroke::pickDown;

        std::array<std::optional<Beat>, 2> beats;
        std::size_t v = 0;
        for (const auto* voice : element.getChildWithTagNameIterator("voice"))
        {
            if (v == beats.size())
                break;
            const auto isEmpty = voice->hasAttribute("empty") ? voice->getStringAttribute("empty") == "true" : !has(*voice, "note");
            if (!isEmpty)
                beats[v] = readVoiceBeat(*voice);
            ++v;
        }
        const auto offset = childText(element, "preciseStart").getLargeIntValue() - measureStart;
        const auto start = static_cast<int>(juce::jlimit<juce::int64>(0, 1 << 20, offset / kPrecisePerTick));
        addMoment(placed, start, shared, std::move(beats));
    }

    static ScoreChord readChord(const juce::XmlElement& element)
    {
        ScoreChord chord;
        chord.name = childText(element, "name").toStdString();
        chord.baseFret = std::max(1, childInt(element, "firstFret", 1));
        for (const auto* string : element.getChildWithTagNameIterator("string"))
        {
            const auto fret = string->getAllSubText().trim();
            chord.frets.push_back(fret.isEmpty() ? -1 : fret.getIntValue());
        }
        std::reverse(chord.frets.begin(), chord.frets.end());
        return chord;
    }

    Beat readVoiceBeat(const juce::XmlElement& voice)
    {
        Beat beat;
        if (const auto* duration = voice.getChildByName("duration"))
        {
            const auto dots = duration->getStringAttribute("dotted");
            const auto* division = duration->getChildByName("divisionType");
            beat.duration = makeDuration(std::clamp(duration->getIntAttribute("value", 4), 1, 128),
                                         dots == "dotted" ? 1 : dots == "doubleDotted" ? 2 : 0,
                                         division != nullptr ? std::clamp(division->getIntAttribute("enters", 1), 1, 64) : 1,
                                         division != nullptr ? std::clamp(division->getIntAttribute("times", 1), 1, 64) : 1);
        }
        auto velocity = velocityOf(6);
        for (const auto* element : voice.getChildWithTagNameIterator("note"))
        {
            velocity = element->getIntAttribute("velocity", velocity);
            ScoreNote note;
            note.fret = element->getIntAttribute("value");
            note.stringIndex = element->getIntAttribute("string");
            note.tied = element->getStringAttribute("tiedNote") == "true";
            readEffects(*element, note);
            addNote(beat, std::move(note), velocity);
        }
        return beat;
    }

    void readEffects(const juce::XmlElement& element, ScoreNote& note)
    {
        constexpr std::array<std::pair<const char*, Technique>, 13> techniques { {
            { "vibrato", Technique::vibrato }, { "deadNote", Technique::mute }, { "hammer", Technique::hammerOn },
            { "ghostNote", Technique::ghostNote }, { "accentuatedNote", Technique::accent },
            { "heavyAccentuatedNote", Technique::heavyAccent }, { "palmMute", Technique::palmMute },
            { "staccato", Technique::staccato }, { "tapping", Technique::tap }, { "slapping", Technique::slap },
            { "popping", Technique::pop }, { "fadeIn", Technique::fadeIn }, { "letRing", Technique::letRing } } };
        for (const auto& [name, technique] : techniques)
            if (has(element, name))
                note.techniques |= technique;
        if (has(element, "slide"))
            note.slide = SlideType::shift;
        if (const auto* bend = element.getChildByName("bend"))
            note.bend = readCurve(*bend, 2.0f);
        if (const auto* bar = element.getChildByName("tremoloBar"))
            note.tremoloBar = readCurve(*bar, 1.0f);
        if (const auto* harmonic = element.getChildByName("harmonic"))
        {
            static const juce::StringArray types { "", "N.H", "A.H", "T.H", "P.H", "S.H" };
            note.harmonic = harmonicFromIndex(types.indexOf(harmonic->getStringAttribute("type")));
        }
        if (const auto* element2 = element.getChildByName("grace"))
        {
            static const juce::StringArray transitions { "none", "slide", "bend", "hammer" };
            GraceNote grace;
            grace.fret = element2->getIntAttribute("fret");
            grace.denominator = element2->getIntAttribute("duration", 32);
            grace.onBeat = element2->getStringAttribute("onBeat") == "true";
            grace.dead = element2->getStringAttribute("dead") == "true";
            applyTransition(grace, transitions.indexOf(element2->getStringAttribute("transition")));
            note.grace = grace;
        }
        if (const auto* trill = element.getChildByName("trill"))
        {
            note.trillFret = trill->getIntAttribute("fret");
            note.trillDenominator = trill->getIntAttribute("duration", 32);
        }
        if (const auto* picking = element.getChildByName("tremoloPicking"))
            note.tremoloPickingDenominator = picking->getIntAttribute("duration", 32);
    }

    static std::vector<CurvePoint> readCurve(const juce::XmlElement& element, float unitsPerSemitone)
    {
        std::vector<CurvePoint> curve;
        for (const auto* point : element.getChildWithTagNameIterator("point"))
            curve.push_back({ static_cast<float>(point->getIntAttribute("position")) / 12.0f,
                              static_cast<float>(point->getIntAttribute("value")) / unitsPerSemitone });
        return curve;
    }

    static constexpr juce::int64 kPrecisePerQuarter = 2882880;
    static constexpr juce::int64 kPrecisePerTick = kPrecisePerQuarter / kTicksPerQuarter;

    const juce::XmlElement& song_;
};
} // namespace

bool looksLikeTuxGuitar(Bytes bytes)
{
    // A length byte, then the heading in UTF-16.
    constexpr std::size_t compared = 9;
    if (bytes.size() < 1 + compared * 2)
        return false;
    for (std::size_t i = 0; i < compared; ++i)
        if (bytes[1 + i * 2] != 0 || bytes[2 + i * 2] != static_cast<std::uint8_t>("TuxGuitar"[i]))
            return false;
    return true;
}

Score readTuxGuitar(Bytes bytes, Warnings& warnings) { return BinaryReader(bytes, warnings).read(); }

ScoreMeta readTuxGuitarMeta(Bytes start)
{
    Warnings ignored;
    return BinaryReader(start, ignored).readMeta();
}

Score readTuxGuitarXml(const juce::String& xml, Warnings& warnings)
{
    const auto root = parseXml(xml);
    const auto* song = root->getChildByName("TGSong");
    if (!root->hasTagName("TuxGuitarFile") || song == nullptr)
        throw FormatError("The file holds no score");
    return XmlReader(*song, warnings).read();
}

ScoreMeta readTuxGuitarXmlMeta(const juce::String& start) { return { firstElementText(start, "name"), firstElementText(start, "artist") }; }

} // namespace toanjam::formats
