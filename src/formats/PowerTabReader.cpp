// Power Tab 1.7 files: a guitar score and a bass score, each laid out in systems of staves
// that guitars join and leave. The layout and symbol meanings follow Power Tab Editor 2
// (GPL-3.0, Cameron White and Jon Rosander).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "formats/ByteReader.h"
#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"

namespace toanjam::formats
{

namespace
{
constexpr std::uint16_t kVersion17 = 4;
constexpr std::size_t kMaxStaves = 32; // in one system; the program itself stops at three

// Where something sits: system, then position within it.
using Place = std::pair<int, int>;

struct ChordId
{
    std::uint16_t key = 0;
    std::uint8_t formula = 0;
    std::uint16_t additions = 0;

    auto operator<=>(const ChordId&) const = default;
};

struct Guitar
{
    std::string name;
    int program = 0;
    int volume = 104;
    int pan = 64;
    int capo = 0;
    std::vector<int> tuning; // low to high
};

struct Diagram
{
    int topFret = 0;
    std::vector<int> frets; // low to high
};

struct RawNote
{
    int string = 0; // 0 = highest
    int fret = 0;
    int flags = 0;
    std::vector<std::uint32_t> symbols;
};

struct Position
{
    int index = 0;
    int beaming = 0;
    std::uint32_t data = 0;
    std::vector<std::uint32_t> symbols;
    std::vector<RawNote> notes;
};

struct Staff
{
    bool isBass = false;
    std::array<std::vector<Position>, 2> voices;
};

struct Barline
{
    int position = 0;
    int type = 0;
    int repeatCount = 0;
    std::uint8_t key = 0;
    std::uint32_t time = 0;
    std::string label;
};

struct Slash
{
    int index = 0;
    int beaming = 0;
    std::uint32_t data = 0;
};

struct System
{
    int bottom = 0;
    int spacing = 20;
    std::vector<Barline> bars; // from the opening to the closing one
    std::map<int, ChordId> chords;
    std::vector<Slash> slashes;
    std::vector<Staff> staves;
};

struct GuitarIn
{
    Place place;
    int staff = 0;
    int staffGuitars = 0;
    int slashGuitars = 0;
};

struct TempoMarker
{
    Place place;
    std::uint32_t data = 0;
};

struct Text
{
    int x = 0;
    int y = 0;
    std::string text;
};

struct PowerTabScore
{
    std::vector<Guitar> guitars;
    std::map<ChordId, Diagram> diagrams;
    std::vector<Text> texts;
    std::vector<GuitarIn> guitarIns;
    std::vector<TempoMarker> tempos;
    std::map<int, std::map<Place, int>> dynamics; // volume by staff and place
    std::map<Place, std::uint32_t> endings;
    std::vector<System> systems;
};

std::optional<std::uint32_t> findSymbol(const std::vector<std::uint32_t>& symbols, char type)
{
    for (const auto symbol : symbols)
        if (symbol >> 24 == static_cast<std::uint32_t>(type))
            return symbol;
    return std::nullopt;
}

std::string keyName(int key, int variation)
{
    constexpr std::array<std::array<const char*, 12>, 3> names { {
        { "B#", "B##", "C##", "D#", "D##", "E#", "E##", "F##", "G#", "G##", "A#", "A##" },
        { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" },
        { "Dbb", "Db", "Ebb", "Fbb", "Fb", "Gbb", "Gb", "Abb", "Ab", "Bbb", "Cbb", "Cb" },
    } };
    return names[static_cast<std::size_t>(std::min(variation, 2))][static_cast<std::size_t>(std::min(key, 11))];
}

std::string chordName(const ChordId& id)
{
    constexpr std::array suffixes { "", "m", "+", "dim", "5", "6", "m6", "7", "maj7", "m7", "+7", "dim7", "m(maj7)", "m7b5", "", "" };
    constexpr std::array extended { "", "", "", "", "", "", "", "", "maj", "m", "+", "dim", "m(maj)", "m" };
    constexpr std::array<std::pair<int, const char*>, 13> additions { {
        { 0x4000, "sus2" }, { 0x8000, "sus4" }, { 0x08, "add2" }, { 0x10, "add4" }, { 0x20, "add6" }, { 0x40, "add9" },
        { 0x80, "add11" }, { 0x2000, "b13" }, { 0x1000, "#11" }, { 0x400, "b9" }, { 0x800, "#9" }, { 0x100, "b5" }, { 0x200, "#5" },
    } };
    if (id.formula & 0x10)
        return "N.C.";
    const auto formula = static_cast<std::size_t>(id.formula & 0x0f);
    auto name = keyName(id.key >> 8 & 0x0f, id.key >> 12 & 0x03);
    const auto* extension = id.additions & 0x04 ? "13" : id.additions & 0x02 ? "11" : id.additions & 0x01 ? "9" : nullptr;
    if (extension != nullptr && formula >= 7 && formula < extended.size())
        name += std::string(extended[formula]) + extension + (formula == 13 ? "b5" : "");
    else
        name += suffixes[formula];
    for (const auto& [flag, text] : additions)
        if (id.additions & flag)
            name += text;
    if ((id.key >> 8 & 0x3f) != (id.key & 0x3f))
        name += "/" + keyName(id.key & 0x0f, id.key >> 4 & 0x03);
    return id.formula & 0x20 ? "(" + name + ")" : name;
}

class PowerTabParser
{
public:
    PowerTabParser(Bytes bytes, Warnings& warnings)
        : in_(bytes)
        , warnings_(warnings)
    {
        in_.skip(4); // marker
        if (in_.readU16LE() != kVersion17)
            throw FormatError("Only Power Tab 1.7 files are supported");
    }

    void readTitle(Score& score)
    {
        isLesson_ = in_.readU8() == 1;
        if (!isLesson_)
            in_.skip(1); // which scores are used
        score.title = readText();
        score.artist = readText(); // a lesson's subtitle
        if (isLesson_)
            std::swap(score.artist, lessonSubtitle_);
    }

    void readHeader(Score& score)
    {
        readTitle(score);
        auto& comments = score.comments;
        if (isLesson_)
        {
            in_.skip(3); // style and level
            score.author = readText();
            appendLine(comments, {}, lessonSubtitle_);
            appendLine(comments, {}, readText());
            appendLine(comments, "Copyright", readText());
            return;
        }

        const auto release = in_.readU8();
        if (release == 0)
        {
            in_.skip(1);
            score.album = readText();
            in_.skip(3); // year, live
        }
        else if (release == 1)
        {
            score.album = readText();
            in_.skip(1);
        }
        else if (release == 2)
        {
            score.album = readText();
            in_.skip(6); // date
        }
        if (in_.readU8() == 0)
        {
            const auto composer = readText();
            const auto lyricist = readText();
            score.author = lyricist.empty() || lyricist == composer ? composer : composer.empty() ? lyricist : composer + ", " + lyricist;
        }
        else
        {
            score.author = "Traditional";
        }
        appendLine(comments, "Arranged by", readText());
        const auto guitarBy = readText();
        const auto bassBy = readText();
        appendLine(comments, "Tabbed by", guitarBy == bassBy ? guitarBy : guitarBy.empty() ? bassBy : guitarBy + (bassBy.empty() ? "" : ", " + bassBy));
        appendLine(comments, "Copyright", readText());
        appendLine(comments, "Lyrics", readText());
        appendLine(comments, {}, readText()); // notes on the guitar score
        appendLine(comments, {}, readText()); // and on the bass score
    }

    PowerTabScore readScore()
    {
        PowerTabScore score;
        readObjects([&] { readGuitar(score); });
        readObjects([&] { readDiagram(score); });
        readObjects([&] { readFloatingText(score); });
        readObjects([&]
        {
            GuitarIn in;
            in.place.first = in_.readU16LE();
            in.staff = in_.readU8();
            in.place.second = in_.readU8();
            in.slashGuitars = in_.readU8();
            in.staffGuitars = in_.readU8();
            score.guitarIns.push_back(in);
        });
        readObjects([&]
        {
            TempoMarker marker;
            marker.place = readPlace();
            marker.data = in_.readU32LE();
            readText(); // description
            score.tempos.push_back(marker);
        });
        readObjects([&]
        {
            const auto system = in_.readU16LE();
            const auto staff = in_.readU8();
            const auto position = in_.readU8();
            in_.skip(1); // for rhythm slashes
            const auto volume = in_.readU8();
            if (volume <= 127)
                score.dynamics[staff][{ system, position }] = volume;
        });
        readObjects([&]
        {
            const auto place = readPlace();
            score.endings[place] = in_.readU32LE() >> 16;
        });
        readObjects([&] { readSystem(score); });
        return score;
    }

private:
    // MFC writes a class name before the first object of each kind, and a tag before the rest.
    template <typename ReadObject>
    void readObjects(ReadObject readObject)
    {
        auto count = static_cast<std::uint32_t>(in_.readU16LE());
        if (count == 0xffff)
            count = in_.readU32LE();
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto tag = in_.readU16LE();
            if (tag == 0x7fff)
                in_.skip(4);
            if (tag == 0xffff)
            {
                in_.skip(2); // schema
                in_.skip(in_.readU16LE());
            }
            readObject();
        }
    }

    std::string readText()
    {
        std::uint32_t length = in_.readU8();
        if (length == 0xff)
            length = in_.readU16LE();
        if (length == 0xffff)
            length = in_.readU32LE();
        return trimmed(decodeText(in_.read(length)));
    }

    Place readPlace()
    {
        const int system = in_.readU16LE();
        const int position = in_.readU8();
        return { system, position };
    }

    std::vector<std::uint32_t> readSymbols()
    {
        std::vector<std::uint32_t> symbols(in_.readU8());
        for (auto& symbol : symbols)
            symbol = in_.readU32LE();
        return symbols;
    }

    ChordId readChordId()
    {
        ChordId id;
        id.key = in_.readU16LE();
        id.formula = in_.readU8();
        id.additions = in_.readU16LE();
        in_.skip(1); // hand position
        return id;
    }

    void readGuitar(PowerTabScore& score)
    {
        Guitar guitar;
        in_.skip(1); // number
        guitar.name = readText();
        guitar.program = in_.readU8();
        guitar.volume = in_.readU8();
        guitar.pan = in_.readU8();
        in_.skip(4); // effects
        guitar.capo = in_.readU8();
        readText(); // name of the tuning
        in_.skip(1);
        guitar.tuning.resize(in_.readU8());
        for (auto& pitch : guitar.tuning)
            pitch = in_.readU8();
        std::reverse(guitar.tuning.begin(), guitar.tuning.end());
        score.guitars.push_back(std::move(guitar));
    }

    void readDiagram(PowerTabScore& score)
    {
        const auto id = readChordId();
        Diagram diagram;
        diagram.topFret = in_.readU8();
        diagram.frets.resize(in_.readU8());
        for (auto& fret : diagram.frets)
        {
            const auto value = in_.readU8();
            fret = value > 30 ? -1 : value;
        }
        std::reverse(diagram.frets.begin(), diagram.frets.end());
        score.diagrams.emplace(id, std::move(diagram));
    }

    void readFloatingText(PowerTabScore& score)
    {
        Text text;
        text.text = readText();
        text.x = in_.readI32LE();
        text.y = in_.readI32LE();
        in_.skip(9);  // rest of the rectangle, flags
        readText();   // font
        in_.skip(15); // size, weight, three switches, colour
        score.texts.push_back(std::move(text));
    }

    Barline readBarline()
    {
        Barline bar;
        bar.position = in_.readU8();
        const auto data = in_.readU8();
        bar.type = data >> 5;
        bar.repeatCount = data & 0x1f;
        bar.key = in_.readU8();
        bar.time = in_.readU32LE();
        in_.skip(1); // metronome pulses
        const auto letter = in_.readU8();
        bar.label = readText();
        if (letter >= 'A' && letter <= 'Z')
            bar.label = std::string(1, static_cast<char>(letter)) + (bar.label.empty() ? "" : ": " + bar.label);
        return bar;
    }

    void readSystem(PowerTabScore& score)
    {
        System system;
        in_.skip(12);
        system.bottom = in_.readI32LE();
        const auto ending = in_.readU8();
        system.spacing = std::max<int>(1, in_.readU8());
        in_.skip(3); // spacing around rhythm slashes

        system.bars.push_back(readBarline());
        readObjects([&]
        {
            in_.skip(1);
            in_.skip(2u * in_.readU8());
            warnings_.lost("jumps such as D.S. and Coda");
        });
        readObjects([&]
        {
            const auto position = in_.readU8();
            system.chords[position] = readChordId();
        });
        readObjects([&]
        {
            Slash slash;
            slash.index = in_.readU8();
            slash.beaming = in_.readU8();
            slash.data = in_.readU32LE();
            system.slashes.push_back(slash);
        });
        readObjects([&] { system.staves.push_back(readStaff()); });
        readObjects([&] { system.bars.push_back(readBarline()); });
        if (system.staves.size() > kMaxStaves)
            throw FormatError("The file is damaged");
        std::stable_sort(system.bars.begin() + 1, system.bars.end(), [](const Barline& a, const Barline& b) { return a.position < b.position; });
        std::stable_sort(system.slashes.begin(), system.slashes.end(), [](const Slash& a, const Slash& b) { return a.index < b.index; });

        Barline last;
        last.position = 256;
        last.type = ending >> 5;
        last.repeatCount = ending & 0x1f;
        system.bars.push_back(std::move(last));
        score.systems.push_back(std::move(system));
    }

    Staff readStaff()
    {
        Staff staff;
        staff.isBass = in_.readU8() >> 4 == 1;
        in_.skip(4); // spacing
        for (auto& voice : staff.voices)
            readObjects([&]
            {
                Position position;
                position.index = in_.readU8();
                position.beaming = in_.readU16LE();
                position.data = in_.readU32LE();
                position.symbols = readSymbols();
                readObjects([&]
                {
                    RawNote note;
                    const auto data = in_.readU8();
                    note.string = data >> 5;
                    note.fret = data & 0x1f;
                    note.flags = in_.readU16LE();
                    note.symbols = readSymbols();
                    position.notes.push_back(std::move(note));
                });
                voice.push_back(std::move(position));
            });
        for (auto& voice : staff.voices)
            std::stable_sort(voice.begin(), voice.end(), [](const Position& a, const Position& b) { return a.index < b.index; });
        return staff;
    }

    ByteReader in_;
    Warnings& warnings_;
    bool isLesson_ = false;
    std::string lessonSubtitle_;
};

// Turns one of the two scores into measures and tracks.
class PowerTabConverter
{
public:
    PowerTabConverter(const PowerTabScore& source, Warnings& warnings)
        : source_(source)
        , warnings_(warnings)
    {
    }

    Score convert()
    {
        findSpans();
        makeTracks();
        for (std::size_t i = 0; i < spans_.size(); ++i)
        {
            assignGuitars(spans_[i]);
            for (std::size_t g = 0; g < score_.tracks.size(); ++g)
                fillMeasure(score_.tracks[g], playing_[g], spans_[i]);
        }
        addTexts();
        for (auto& track : score_.tracks)
        {
            resolveTiedFrets(track);
            moveHammersToTargets(track);
        }
        extendAlternateEndings(score_.measures);
        readTempos();
        return std::move(score_);
    }

private:
    static constexpr int kSilent = -1;
    static constexpr int kSlashes = -2;

    // The positions between two bar lines. A rest of several measures widens it to that many.
    struct Span
    {
        int system = 0;
        int from = 0;
        int to = 0;
        std::size_t firstMeasure = 0;
        std::size_t measureCount = 1;
    };

    template <typename Item>
    static std::span<const Item> itemsIn(const std::vector<Item>& items, const Span& span)
    {
        const auto isBefore = [](const Item& item, int index) { return item.index < index; };
        const auto first = std::lower_bound(items.begin(), items.end(), span.from, isBefore);
        return { first, std::lower_bound(first, items.end(), span.to, isBefore) };
    }

    void findSpans()
    {
        for (std::size_t s = 0; s < source_.systems.size(); ++s)
        {
            const auto& system = source_.systems[s];
            for (std::size_t b = 0; b + 1 < system.bars.size(); ++b)
            {
                Span span { static_cast<int>(s), system.bars[b].position, system.bars[b + 1].position, score_.measures.size(), 1 };
                for (const auto& staff : system.staves)
                    for (const auto& position : itemsIn(staff.voices[0], span))
                        if (const auto rest = findSymbol(position.symbols, 'j'))
                            span.measureCount = std::max<std::size_t>(span.measureCount, *rest & 0xff);
                addHeaders(system.bars[b], system.bars[b + 1], span);
                spans_.push_back(span);
            }
        }
        for (const auto& [place, passes] : source_.endings)
            if (const auto* span = spanAt(place))
            {
                score_.measures[span->firstMeasure].alternateEndings = passes & 0xff;
                if (passes >> 8)
                    warnings_.lost("jumps such as D.S. and Coda");
            }
    }

    void addHeaders(const Barline& left, const Barline& right, const Span& span)
    {
        MeasureHeader header;
        if (left.time & 0x400000)
            setTimeSignature(header, 4, 4);
        else if (left.time & 0x800000)
            setTimeSignature(header, 2, 2);
        else
            setTimeSignature(header, static_cast<int>(left.time >> 27) + 1, 1 << (left.time >> 24 & 0x07));
        const auto accidentals = left.key & 0x0f;
        header.keySignature = accidentals <= 7 ? accidentals : 7 - accidentals;
        header.minorKey = (left.key & 0x40) != 0;
        if (left.type == 2)
            warnings_.lost("free time");
        for (std::size_t i = 0; i < span.measureCount; ++i)
            score_.measures.push_back(header);
        auto& first = score_.measures[span.firstMeasure];
        first.repeatOpen = left.type == 3;
        first.label = left.label;
        if (right.type == 4)
            score_.measures.back().repeatCloseCount = std::max(2, right.repeatCount);
        checkScoreSize(static_cast<std::int64_t>(score_.measures.size()), static_cast<std::int64_t>(source_.guitars.size()));
    }

    const Span* spanAt(const Place& place) const
    {
        const auto after = std::upper_bound(spans_.begin(), spans_.end(), place, [](const Place& p, const Span& span)
        {
            return p < Place { span.system, span.from };
        });
        return after == spans_.begin() || (after - 1)->system != place.first ? nullptr : &*(after - 1);
    }

    void makeTracks()
    {
        for (const auto& guitar : source_.guitars)
        {
            ScoreTrack track;
            track.name = guitar.name;
            track.midiProgram = guitar.program > 127 ? 0 : guitar.program;
            track.volume = static_cast<float>(guitar.volume) / 127.0f;
            track.pan = std::clamp(static_cast<float>(guitar.pan - 64) / 63.0f, -1.0f, 1.0f);
            track.capo = guitar.capo;
            if (!guitar.tuning.empty() && guitar.tuning.size() <= heldBends_.size())
                track.tuningMidi = guitar.tuning;
            track.role = guessRole(track);
            track.measures.resize(score_.measures.size());
            score_.tracks.push_back(std::move(track));
        }
        playing_.assign(score_.tracks.size(), kSilent);
    }

    // Follows the "guitar in" marks up to the end of a span.
    void assignGuitars(const Span& span)
    {
        const auto end = Place { span.system, span.to };
        for (; nextGuitarIn_ < source_.guitarIns.size() && source_.guitarIns[nextGuitarIn_].place < end; ++nextGuitarIn_)
        {
            const auto& in = source_.guitarIns[nextGuitarIn_];
            const auto replace = [&](int guitars, int part)
            {
                if (guitars == 0)
                    return;
                std::replace(playing_.begin(), playing_.end(), part, kSilent);
                for (std::size_t g = 0; g < playing_.size() && g < 8; ++g)
                    if (guitars & (1 << g))
                        playing_[g] = part;
            };
            replace(in.staffGuitars, in.staff);
            replace(in.slashGuitars, kSlashes);
        }

        // Music nobody was asked to play goes to the guitar with the same number.
        const auto& staves = source_.systems[static_cast<std::size_t>(span.system)].staves;
        for (std::size_t s = 0; s < staves.size(); ++s)
        {
            const auto part = static_cast<int>(s);
            const auto positions = itemsIn(staves[s].voices[0], span);
            const auto hasNotes = std::any_of(positions.begin(), positions.end(), [](const Position& p) { return !p.notes.empty(); });
            if (!hasNotes || std::find(playing_.begin(), playing_.end(), part) != playing_.end())
                continue;
            if (s < playing_.size() && playing_[s] == kSilent)
                playing_[s] = part;
            else
                warnings_.lost("staves without a guitar");
        }
    }

    void fillMeasure(ScoreTrack& track, int part, const Span& span)
    {
        const auto& system = source_.systems[static_cast<std::size_t>(span.system)];
        auto& measure = track.measures[span.firstMeasure];
        const auto isStaff = part >= 0 && part < static_cast<int>(system.staves.size());
        const auto isBass = isStaff ? system.staves[static_cast<std::size_t>(part)].isBass : track.tuningMidi.back() < 55;
        for (std::size_t i = 0; i < span.measureCount; ++i)
            track.measures[span.firstMeasure + i].clef = isBass ? Clef::bass : Clef::treble;
        if (span.measureCount > 1)
            return; // only rests

        if (part == kSlashes)
            measure.voices[0] = readSlashes(track, itemsIn(system.slashes, span), span.system);
        else if (isStaff)
            for (const auto v : { 1u, 0u }) // the first voice last, as chord names go by its positions
                measure.voices[v] = readVoice(track, itemsIn(system.staves[static_cast<std::size_t>(part)].voices[v], span),
                                              { span.system, part });

        // A whole rest fills any measure.
        for (auto& voice : measure.voices)
            if (voice.beats.size() == 1 && voice.beats[0].isRest() && voice.beats[0].duration.denominator == 1)
                voice.beats.clear();
        nameChords(measure, system, span);
    }

    Voice readVoice(const ScoreTrack& track, std::span<const Position> positions, std::pair<int, int> systemAndStaff)
    {
        Voice voice;
        beatPositions_.clear();
        std::vector<ScoreNote> graces;
        auto tupletNotes = 1;
        auto tupletSpace = 1;
        for (const auto& position : positions)
        {
            Beat beat;
            for (const auto& raw : position.notes)
                beat.notes.push_back(readNote(track, position, raw));
            if (position.data & 0x10000)
            {
                if (!graces.empty())
                    warnings_.lost("runs of several grace notes");
                graces = std::move(beat.notes);
                continue;
            }

            if (position.data & 0x200000)
            {
                tupletNotes = (position.beaming >> 3 & 0x0f) + 1;
                tupletSpace = (position.beaming & 0x07) + 1;
            }
            beat.duration = readDuration(position.data >> 24, position.data & 0x03, tupletNotes, tupletSpace);
            if (position.data & 0x800000)
                tupletNotes = tupletSpace = 1;

            beat.velocity = velocityAt({ systemAndStaff.first, position.index }, systemAndStaff.second);
            beat.stroke = position.data & 0x20    ? Stroke::up
                          : position.data & 0x40  ? Stroke::down
                          : position.data & 0x80  ? Stroke::pickUp
                          : position.data & 0x100 ? Stroke::pickDown
                                                  : Stroke::none;
            if (position.data & 0x100000)
                warnings_.lost("fermatas");
            for (const auto& grace : graces)
                attachGrace(grace, beat);
            graces.clear();
            voice.beats.push_back(std::move(beat));
            beatPositions_.push_back(position.index);
        }
        return voice;
    }

    static Duration readDuration(std::uint32_t type, std::uint32_t dots, int tupletNotes, int tupletSpace)
    {
        if (type == 0 || type > 64 || (type & (type - 1)) != 0)
            throw FormatError("The file is damaged");
        return makeDuration(static_cast<int>(type), dots == 2 ? 2 : dots == 1 ? 1 : 0, tupletNotes, tupletSpace);
    }

    int velocityAt(const Place& place, int staff) const
    {
        const auto marks = source_.dynamics.find(staff);
        if (marks == source_.dynamics.end())
            return velocityOf(6);
        const auto after = marks->second.upper_bound(place);
        return after == marks->second.begin() ? velocityOf(6) : velocityOf(std::prev(after)->second / 13);
    }

    void attachGrace(const ScoreNote& grace, Beat& beat)
    {
        const auto target = std::find_if(beat.notes.begin(), beat.notes.end(),
                                         [&](const ScoreNote& note) { return note.stringIndex == grace.stringIndex; });
        if (target == beat.notes.end())
        {
            warnings_.lost("grace notes on another string than the note they lead to");
            return;
        }
        GraceNote result;
        result.fret = grace.fret;
        result.dead = hasTechnique(grace.techniques, Technique::mute);
        result.slide = grace.slide;
        result.hammer = hasTechnique(grace.techniques, Technique::hammerOn);
        target->grace = result;
    }

    ScoreNote readNote(const ScoreTrack& track, const Position& position, const RawNote& raw)
    {
        constexpr std::array<std::pair<std::uint32_t, Technique>, 9> positionFlags { {
            { 0x08, Technique::vibrato }, { 0x10, Technique::vibrato }, { 0x200, Technique::staccato }, { 0x400, Technique::accent },
            { 0x800, Technique::heavyAccent }, { 0x2000, Technique::palmMute }, { 0x4000, Technique::tap }, { 0x80000, Technique::letRing },
            { 0x1000, Technique::tremoloPicking } } };

        ScoreNote note;
        note.stringIndex = static_cast<int>(track.tuningMidi.size()) - 1 - raw.string;
        note.fret = raw.fret;
        for (const auto& [flag, technique] : positionFlags)
            if (position.data & flag)
                note.techniques |= technique;
        if (position.data & 0x1000)
            note.tremoloPickingDenominator = 32;

        note.tied = (raw.flags & 0x01) != 0;
        if (raw.flags & 0x02)
            note.techniques |= Technique::mute;
        if (raw.flags & 0x18)
        {
            if ((raw.flags & 0x20) == 0)
                note.techniques |= Technique::hammerOn; // until moveHammersToTargets
            else if (raw.flags & 0x08)
                note.techniques |= Technique::tap;
            else
                warnings_.lost("pull-offs to nowhere");
        }
        if (raw.flags & 0xf00)
            warnings_.lost("octave marks (8va)");
        if (raw.flags & 0x40)
            note.harmonic = HarmonicType::natural;
        if (raw.flags & 0x80)
            note.techniques |= Technique::ghostNote;

        if (const auto swell = findSymbol(position.symbols, 'a'))
            note.techniques |= (*swell & 0xff) >= (*swell >> 8 & 0xff) ? Technique::fadeIn : Technique::fadeOut;
        if (const auto bar = findSymbol(position.symbols, 'c'))
            note.tremoloBar = tremoloBarCurve(*bar >> 16 & 0xff, static_cast<float>(*bar & 0xff) / 2.0f);
        if (const auto slide = findSymbol(raw.symbols, 'd'))
            note.slide = readSlide(*slide);
        readBend(note, findSymbol(raw.symbols, 'e'));
        if (findSymbol(raw.symbols, 'f'))
            note.harmonic = HarmonicType::tapped;
        if (const auto trill = findSymbol(raw.symbols, 'g'))
            note.trillFret = static_cast<int>(*trill & 0xff);
        if (findSymbol(raw.symbols, 'h'))
            note.harmonic = HarmonicType::artificial;
        flagDetails(note);
        return note;
    }

    void readBend(ScoreNote& note, std::optional<std::uint32_t> symbol)
    {
        if (note.stringIndex < 0)
            return;
        auto& held = heldBends_[static_cast<std::size_t>(note.stringIndex)];
        const auto before = note.tied ? held : 0.0f;
        held = 0.0f;
        if (!symbol)
            return;
        const auto type = *symbol >> 20 & 0x0f;
        auto bent = static_cast<float>(*symbol >> 4 & 0x0f) / 2.0f;
        if (type >= 6 && bent == 0.0f)
            bent = before; // a release only says where it goes
        note.bend = bendCurve(type, bent, static_cast<float>(*symbol & 0x0f) / 2.0f);
        held = note.bend.back().semitones;
        if (std::all_of(note.bend.begin(), note.bend.end(), [](const CurvePoint& point) { return point.semitones == 0.0f; }))
            note.bend.clear();
    }

    SlideType readSlide(std::uint32_t symbol)
    {
        const auto out = symbol >> 8 & 0xff;
        const auto into = symbol >> 16 & 0xff;
        constexpr std::array types { SlideType::none, SlideType::shift, SlideType::legato, SlideType::outDown, SlideType::outUp };
        if (out > 0 && out < types.size())
        {
            if (into == 1 || into == 2)
                warnings_.lost("second slide on the same note");
            return types[out];
        }
        return into == 1 ? SlideType::intoFromBelow : into == 2 ? SlideType::intoFromAbove : SlideType::none;
    }

    static std::vector<CurvePoint> tremoloBarCurve(std::uint32_t type, float depth)
    {
        switch (type)
        {
            case 0: return { { 0.0f, 0.0f }, { 0.5f, -depth }, { 1.0f, 0.0f } };  // dip
            case 1: return { { 0.0f, 0.0f }, { 0.75f, -depth }, { 1.0f, 0.0f } }; // dive and release
            case 2: return { { 0.0f, 0.0f }, { 1.0f, -depth } };                  // dive and hold
            case 3: return { { 0.0f, -depth }, { 1.0f, 0.0f } };                  // release
            case 4: return { { 0.0f, 0.0f }, { 0.75f, depth }, { 1.0f, 0.0f } };  // return and release
            case 5: return { { 0.0f, 0.0f }, { 1.0f, depth } };                   // return and hold
            default: return { { 0.0f, 0.0f }, { 0.5f, depth }, { 1.0f, 0.0f } };  // inverted dip
        }
    }

    static std::vector<CurvePoint> bendCurve(std::uint32_t type, float bent, float released)
    {
        switch (type)
        {
            case 0:
            case 2: return { { 0.0f, 0.0f }, { 0.5f, bent }, { 1.0f, bent } };     // bend, bend and hold
            case 1: return { { 0.0f, 0.0f }, { 0.5f, bent }, { 1.0f, released } }; // bend and release
            case 3:
            case 5: return { { 0.0f, bent }, { 1.0f, bent } };                     // pre-bend, and hold
            case 4:
            case 6: return { { 0.0f, bent }, { 1.0f, released } };                 // pre-bend and release, gradual release
            default: return { { 0.0f, bent }, { 0.1f, released }, { 1.0f, released } }; // immediate release
        }
    }

    // Rhythm slashes strum the chord written above them.
    Voice readSlashes(const ScoreTrack& track, std::span<const Slash> slashes, int system)
    {
        Voice voice;
        beatPositions_.clear();
        auto inTriplet = false;
        for (const auto& slash : slashes)
        {
            Beat beat;
            inTriplet = inTriplet || (slash.beaming & 0x20) != 0;
            beat.duration = readDuration(1u << (slash.data >> 21 & 0x07), slash.data & 0x03, inTriplet ? 3 : 1, inTriplet ? 2 : 1);
            if (slash.beaming & 0x80)
                inTriplet = false;
            if ((slash.data & 0x04) == 0)
                beat.notes = strum(track, slash, system);
            beat.stroke = slash.data & 0x200   ? Stroke::up
                          : slash.data & 0x400 ? Stroke::down
                          : slash.data & 0x80  ? Stroke::pickUp
                          : slash.data & 0x100 ? Stroke::pickDown
                                               : Stroke::none;
            voice.beats.push_back(std::move(beat));
            beatPositions_.push_back(slash.index);
        }
        return voice;
    }

    std::vector<ScoreNote> strum(const ScoreTrack& track, const Slash& slash, int system)
    {
        std::vector<ScoreNote> notes;
        const auto addNote = [&](int stringIndex, int fret)
        {
            ScoreNote note;
            note.stringIndex = stringIndex;
            note.fret = fret;
            note.tied = (slash.data & 0x08) != 0;
            if (slash.data & 0x10)
                note.techniques |= Technique::mute;
            if (slash.data & 0x20)
                note.techniques |= Technique::staccato;
            if (slash.data & 0x2000)
                note.techniques |= Technique::accent;
            if (slash.data & 0x4000)
                note.techniques |= Technique::heavyAccent;
            note.slide = slash.data & 0x8000    ? SlideType::intoFromAbove
                         : slash.data & 0x10000 ? SlideType::intoFromBelow
                         : slash.data & 0x20000 ? SlideType::outDown
                         : slash.data & 0x40000 ? SlideType::outUp
                                                : SlideType::none;
            flagDetails(note);
            notes.push_back(std::move(note));
        };

        const auto strings = static_cast<int>(track.tuningMidi.size());
        if (slash.data & 0x40)
        {
            addNote(strings - 1 - static_cast<int>(slash.data >> 24 & 0x07), static_cast<int>(slash.data >> 27));
            return notes;
        }
        const auto chord = currentChord({ system, slash.index });
        const auto diagram = chord ? source_.diagrams.find(*chord) : source_.diagrams.end();
        if (diagram == source_.diagrams.end())
        {
            warnings_.lost("rhythm slashes without a chord diagram");
            return notes;
        }
        const auto& frets = diagram->second.frets;
        for (std::size_t i = 0; i < frets.size(); ++i)
            if (frets[i] >= 0)
                addNote(strings - static_cast<int>(frets.size() - i), frets[i]);
        return notes;
    }

    std::optional<ChordId> currentChord(Place place) const
    {
        for (; place.first >= 0; --place.first, place.second = 256)
        {
            const auto& chords = source_.systems[static_cast<std::size_t>(place.first)].chords;
            const auto after = chords.upper_bound(place.second);
            if (after != chords.begin())
                return std::prev(after)->second;
        }
        return std::nullopt;
    }

    // Puts the chord names of a span on the first track that plays there.
    void nameChords(TrackMeasure& measure, const System& system, const Span& span)
    {
        auto& beats = measure.voices[0].beats;
        if (beats.empty() || beats.size() != beatPositions_.size() || !named_.insert(span.firstMeasure).second)
            return;
        for (auto it = system.chords.lower_bound(span.from); it != system.chords.end() && it->first < span.to; ++it)
        {
            const auto at = std::lower_bound(beatPositions_.begin(), beatPositions_.end(), it->first) - beatPositions_.begin();
            auto& beat = beats[std::min(static_cast<std::size_t>(at), beats.size() - 1)];
            if (beat.chord)
            {
                warnings_.lost("chord changes during a held note");
                continue;
            }
            ScoreChord chord;
            chord.name = chordName(it->second);
            if (const auto diagram = source_.diagrams.find(it->second); diagram != source_.diagrams.end())
            {
                chord.frets = diagram->second.frets;
                chord.baseFret = std::max(1, diagram->second.topFret);
            }
            beat.chord = std::move(chord);
        }
    }

    // Floating text has page coordinates; find the system and roughly the measure it is above.
    void addTexts()
    {
        for (const auto& text : source_.texts)
        {
            if (text.text.empty() || source_.systems.empty())
                continue;
            auto s = std::size_t { 0 };
            while (s + 1 < source_.systems.size() && source_.systems[s].bottom <= text.y)
                ++s;
            constexpr int clefWidth = 22;
            const auto position = std::clamp((text.x - clefWidth) / source_.systems[s].spacing - 1, 0, 255);
            const auto* span = spanAt({ static_cast<int>(s), position });
            auto isPlaced = false;
            for (auto& track : score_.tracks)
            {
                auto& beats = track.measures[span == nullptr ? 0 : span->firstMeasure].voices[0].beats;
                if (span == nullptr || beats.empty())
                    continue;
                const auto offset = static_cast<std::size_t>(position - span->from) * beats.size();
                auto& beat = beats[std::min(offset / static_cast<std::size_t>(std::max(1, std::min(span->to, 60) - span->from)), beats.size() - 1)];
                if (!beat.text.empty())
                    beat.text += " / ";
                beat.text += text.text;
                isPlaced = true;
                break;
            }
            if (!isPlaced)
                warnings_.lost("text above silent measures");
        }
    }

    void readTempos()
    {
        constexpr std::array<double, 10> quarters { 2.0, 3.0, 1.0, 1.5, 0.5, 0.75, 0.25, 0.375, 0.125, 0.1875 };
        for (const auto& marker : source_.tempos)
        {
            const auto type = marker.data >> 27 & 0x03;
            const auto* span = spanAt(marker.place);
            if (span == nullptr)
                continue;
            const auto measure = span->firstMeasure;
            if (type >= 2)
            {
                warnings_.lost("gradual and relative tempo changes");
                continue;
            }
            const auto& system = source_.systems[static_cast<std::size_t>(span->system)];
            const auto isInside = std::any_of(system.staves.begin(), system.staves.end(), [&](const Staff& staff)
            {
                const auto positions = itemsIn(staff.voices[0], *span);
                return !positions.empty() && positions.front().index < marker.place.second;
            });
            if (isInside)
                warnings_.add("Tempo changes inside a measure were moved to the nearest bar line");
            const auto unit = std::min<std::size_t>(marker.data >> 23 & 0x0f, quarters.size() - 1);
            setTempo(score_, static_cast<int>(measure), (marker.data & 0xffff) * quarters[unit]);

            const auto feel = marker.data >> 16 & 0x07;
            if (feel == 0)
                continue;
            for (auto m = measure; m < score_.measures.size(); ++m)
                score_.measures[m].tripletFeel = feel == 1 ? TripletFeel::eighth : feel == 2 ? TripletFeel::sixteenth : TripletFeel::none;
        }
    }

    const PowerTabScore& source_;
    Warnings& warnings_;
    Score score_;
    std::vector<Span> spans_;
    std::vector<int> playing_; // staff, slashes or nothing, per guitar
    std::size_t nextGuitarIn_ = 0;
    std::vector<int> beatPositions_; // of the voice just read
    std::array<float, 16> heldBends_ {}; // semitones, by string
    std::set<std::size_t> named_;    // measures whose chord names are placed
};

bool hasNotes(const Score& score)
{
    for (const auto& track : score.tracks)
        for (const auto& measure : track.measures)
            for (const auto& voice : measure.voices)
                if (std::any_of(voice.beats.begin(), voice.beats.end(), [](const Beat& beat) { return !beat.isRest(); }))
                    return true;
    return false;
}
} // namespace

bool looksLikePowerTab(Bytes bytes) { return bytes.size() > 6 && std::memcmp(bytes.data(), "ptab", 4) == 0; }

Score readPowerTab(Bytes bytes, Warnings& warnings)
{
    PowerTabParser parser(bytes, warnings);
    Score info;
    parser.readHeader(info);
    const auto guitarSource = parser.readScore();
    const auto bassSource = parser.readScore();
    auto score = PowerTabConverter(guitarSource, warnings).convert();
    auto bass = PowerTabConverter(bassSource, warnings).convert();

    // The bass score has measures of its own, meant to run alongside the guitar score's.
    if (score.tracks.empty())
        std::swap(score, bass);
    if (!bass.tracks.empty())
    {
        if (bass.measures.size() != score.measures.size() && hasNotes(bass))
            warnings.add("The guitar and bass scores have different lengths and may not line up");
        const auto longest = std::max(score.measures.size(), bass.measures.size());
        for (auto i = score.measures.size(); i < longest; ++i)
            score.measures.push_back(bass.measures[i]);
        for (auto& track : bass.tracks)
            score.tracks.push_back(std::move(track));
        for (auto& track : score.tracks)
            track.measures.resize(longest);
    }
    score.title = std::move(info.title);
    score.artist = std::move(info.artist);
    score.album = std::move(info.album);
    score.author = std::move(info.author);
    score.comments = std::move(info.comments);
    return score;
}

ScoreMeta readPowerTabMeta(Bytes start)
{
    Warnings ignored;
    Score score;
    PowerTabParser(start, ignored).readTitle(score);
    return { juce::String::fromUTF8(score.title.c_str()), juce::String::fromUTF8(score.artist.c_str()) };
}

} // namespace toanjam::formats
