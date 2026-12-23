// Guitar Pro 3, 4 and 5 files. The layout follows PyGuitarPro (LGPL-3.0, Sviatoslav
// Abakumov) and TuxGuitar (LGPL-2.1, Julian Gabriel Casadesus and contributors).

#include <algorithm>
#include <array>
#include <cmath>

#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"
#include "ingest/ByteReader.h"

namespace toanjam::formats
{

namespace
{
constexpr std::size_t kVersionBytes = 31;
constexpr int kDrumChannel = 9;

// "FICHIER GUITAR PRO v5.10" gives 510; zero when it is something else.
int versionOf(Bytes bytes)
{
    if (bytes.size() < kVersionBytes || bytes[0] > 30)
        return 0;
    const auto text = juce::String(decodeText(bytes.subspan(1, bytes[0])));
    if (!text.startsWith("FICHIER GUITAR"))
        return 0;
    const auto number = text.fromLastOccurrenceOf(" ", false, false).substring(1);
    return juce::roundToInt(number.getDoubleValue() * 100.0);
}

class GuitarProReader
{
public:
    GuitarProReader(Bytes bytes, Warnings& warnings)
        : in_(bytes)
        , warnings_(warnings)
        , version_(versionOf(bytes))
    {
        if (version_ < 300)
            throw FormatError("Guitar Pro 1 and 2 files are not supported");
        in_.skip(kVersionBytes);
    }

    ScoreMeta readMeta()
    {
        const auto title = readText();
        readText(); // subtitle
        return { juce::String::fromUTF8(title.c_str()), juce::String::fromUTF8(readText().c_str()) };
    }

    Score read()
    {
        readInfo();
        const auto swing = version_ < 500 && in_.readU8() != 0;
        if (version_ >= 400)
            readLyrics();
        if (version_ >= 500)
            skipPageSetup();

        score_.initialTempoBpm = in_.readI32LE();
        if (version_ > 500)
            in_.skip(1); // hide tempo
        songKey_ = version_ >= 500 ? in_.readI8() : in_.readI32LE();
        if (version_ >= 400)
            in_.skip(version_ >= 500 ? 4 : 1); // octave
        for (auto& channel : channels_)
            readChannel(channel);
        if (version_ >= 500)
            readDirections();

        const auto measureCount = in_.readI32LE();
        const auto trackCount = in_.readI32LE();
        checkScoreSize(measureCount, trackCount);
        for (int i = 0; i < measureCount; ++i)
            readMeasureHeader(i, swing);
        for (int i = 0; i < trackCount; ++i)
            readTrack(i);
        if (version_ >= 500)
            in_.skip(version_ == 500 ? 2 : 1);

        for (measure_ = 0; measure_ < measureCount; ++measure_)
            for (auto& track : score_.tracks)
                readMeasure(track);

        for (auto& track : score_.tracks)
        {
            resolveTiedFrets(track);
            moveHammersToTargets(track);
            if (track.percussion)
                makePercussion(track);
            track.role = guessRole(track);
        }
        extendAlternateEndings(score_.measures);
        applyTempoChanges();
        return std::move(score_);
    }

private:
    struct Channel
    {
        int program = 0;
        int volume = 16; // 0-16, as is pan
        int pan = 8;
    };

    struct BeatEffects
    {
        std::uint32_t techniques = 0;
        HarmonicType harmonic = HarmonicType::none;
        std::vector<CurvePoint> tremoloBar;
    };

    struct TempoChange
    {
        int measure = 0;
        int tick = 0;
        int bpm = 0;
    };

    std::string readFixedText(int size, int length)
    {
        if (size < 0)
            size = length;
        const auto bytes = in_.readBytes(static_cast<std::size_t>(size));
        return decodeText(Bytes(bytes).first(std::min<std::size_t>(bytes.size(), static_cast<std::size_t>(length))));
    }

    // An int holding the size plus one, a byte holding the length, then the text.
    std::string readText()
    {
        const auto size = in_.readI32LE() - 1;
        const auto length = in_.readU8();
        return readFixedText(size, length);
    }

    void readInfo()
    {
        score_.title = readText();
        const auto subtitle = readText();
        score_.artist = readText();
        score_.album = readText();
        const auto words = readText();
        const auto music = version_ >= 500 ? readText() : words;
        const auto copyright = readText();
        const auto tabbedBy = readText();
        const auto instructions = readText();
        score_.author = words == music || music.empty() ? words : words.empty() ? music : words + ", " + music;

        const auto lineCount = in_.readI32LE();
        for (int i = 0; i < lineCount; ++i)
        {
            if (i > 0)
                score_.comments += '\n';
            score_.comments += readText();
        }
        appendLine(score_.comments, "Subtitle", subtitle);
        appendLine(score_.comments, "Copyright", copyright);
        appendLine(score_.comments, "Tabbed by", tabbedBy);
        appendLine(score_.comments, "Instructions", instructions);
    }

    void readLyrics()
    {
        in_.skip(4); // track
        for (int i = 0; i < 5; ++i)
        {
            in_.skip(4); // first measure
            const auto length = in_.readI32LE();
            if (length < 0)
                throw FormatError("The file is damaged");
            appendLine(score_.comments, "Lyrics", readFixedText(length, length));
        }
    }

    void skipPageSetup()
    {
        if (version_ > 500)
            in_.skip(19); // master volume and equaliser
        in_.skip(30);
        for (int i = 0; i < 11; ++i) // ten page texts and the tempo name
            readText();
    }

    void readChannel(Channel& channel)
    {
        channel.program = std::max(0, in_.readI32LE());
        channel.volume = in_.readI8();
        channel.pan = in_.readI8();
        in_.skip(6); // chorus, reverb, phaser, tremolo and padding
    }

    void readDirections()
    {
        for (int i = 0; i < 19; ++i)
            if (in_.readI16LE() > 0)
                warnings_.lost("jumps such as D.S. and Coda");
        in_.skip(4); // master reverb
    }

    void readMeasureHeader(int index, bool swing)
    {
        if (version_ >= 500 && index > 0)
            in_.skip(1);
        const auto flags = in_.readU8();
        MeasureHeader header;
        if (index > 0)
        {
            const auto& previous = score_.measures.back();
            header.numerator = previous.numerator;
            header.denominator = previous.denominator;
            header.keySignature = previous.keySignature;
            header.minorKey = previous.minorKey;
        }
        else
        {
            header.keySignature = songKey_;
        }

        const auto numerator = (flags & 0x01) != 0 ? in_.readI8() : header.numerator;
        const auto denominator = (flags & 0x02) != 0 ? in_.readI8() : header.denominator;
        setTimeSignature(header, numerator, denominator);
        header.repeatOpen = (flags & 0x04) != 0;
        if (flags & 0x08)
            header.repeatCloseCount = std::max(1, in_.readU8() + (version_ >= 500 ? 0 : 1));
        if ((flags & 0x10) && version_ < 500)
            header.alternateEndings = endingsUpTo(in_.readU8());
        if (flags & 0x20)
        {
            header.label = trimmed(readText());
            in_.skip(4); // colour
        }
        if (flags & 0x40)
        {
            header.keySignature = in_.readI8();
            header.minorKey = in_.readI8() == 1;
        }
        if (version_ >= 500)
        {
            if (flags & 0x03)
                in_.skip(4); // beaming
            header.alternateEndings = in_.readU8();
            const auto feel = in_.readU8();
            header.tripletFeel = feel == 1 ? TripletFeel::eighth : feel == 2 ? TripletFeel::sixteenth : TripletFeel::none;
        }
        else if (swing)
        {
            header.tripletFeel = TripletFeel::eighth;
        }
        score_.measures.push_back(std::move(header));
    }

    // Guitar Pro 3 and 4 store the highest pass of an ending; earlier endings hold the rest.
    std::uint32_t endingsUpTo(int highest) const
    {
        std::uint32_t taken = 0;
        for (auto it = score_.measures.rbegin(); it != score_.measures.rend(); ++it)
        {
            taken |= it->alternateEndings;
            if (it->repeatOpen)
                break;
        }
        return ((1u << std::min(highest, 31)) - 1u) & ~taken;
    }

    void readTrack(int index)
    {
        if (version_ == 500 || (version_ > 500 && index == 0))
            in_.skip(1);
        const auto flags = in_.readU8();
        ScoreTrack track;
        track.percussion = (flags & 0x01) != 0;
        track.muted = version_ >= 500 && (flags & 0x20) != 0;
        const auto nameLength = in_.readU8();
        track.name = trimmed(readFixedText(40, nameLength));

        const auto stringCount = in_.readI32LE();
        if (stringCount < 1 || stringCount > 7)
            throw FormatError("The file is damaged");
        track.tuningMidi.assign(static_cast<std::size_t>(stringCount), 0);
        for (int i = 0; i < 7; ++i)
        {
            const auto pitch = in_.readI32LE();
            if (i < stringCount)
                track.tuningMidi[static_cast<std::size_t>(stringCount - 1 - i)] = pitch;
        }

        in_.skip(4); // port
        const auto channelIndex = in_.readI32LE() - 1;
        in_.skip(8); // effect channel, fret count
        if (channelIndex >= 0 && channelIndex < static_cast<int>(channels_.size()))
        {
            const auto& channel = channels_[static_cast<std::size_t>(channelIndex)];
            track.midiProgram = channel.program;
            track.volume = static_cast<float>(channel.volume) / 16.0f;
            track.pan = static_cast<float>(channel.pan - 8) / 8.0f;
            track.percussion = track.percussion || channelIndex % 16 == kDrumChannel;
        }
        track.capo = in_.readI32LE();
        const auto red = in_.readU8();
        const auto green = in_.readU8();
        const auto blue = in_.readU8();
        in_.skip(1);
        track.colourArgb = juce::Colour(red, green, blue).getARGB();

        auto clef = track.tuningMidi.front() < 35 ? Clef::bass : Clef::treble;
        if (version_ >= 500)
        {
            in_.skip(5); // display flags, accentuation, bank, humanise
            clef = in_.readI32LE() == 12 ? Clef::bass : Clef::treble;
            in_.skip(version_ == 500 ? 35 : 40);
            if (version_ > 500)
            {
                readText();
                readText();
            }
        }
        if (track.percussion)
            clef = Clef::percussion;
        track.measures.resize(score_.measures.size());
        for (auto& measure : track.measures)
            measure.clef = clef;
        score_.tracks.push_back(std::move(track));
    }

    void readMeasure(ScoreTrack& track)
    {
        auto& measure = track.measures[static_cast<std::size_t>(measure_)];
        const auto voiceCount = version_ >= 500 ? std::size_t { 2 } : std::size_t { 1 };
        for (std::size_t v = 0; v < voiceCount; ++v)
        {
            tick_ = 0;
            std::vector<Beat> annotations;
            auto& voice = measure.voices[v];
            const auto beatCount = in_.readI32LE();
            for (int i = 0; i < beatCount; ++i)
                readBeat(track, voice, annotations);
            keepAnnotations(voice, std::move(annotations));
        }
        if (version_ >= 500 && !in_.eof())
            in_.skip(1); // line break
    }

    // An unwritten measure can still carry text or a chord name, which needs a rest to sit on.
    void keepAnnotations(Voice& voice, std::vector<Beat> annotations)
    {
        if (annotations.empty())
            return;
        if (!voice.beats.empty() || annotations.size() > 1)
            warnings_.lost("text on empty beats");
        if (!voice.beats.empty())
            return;
        appendRests(voice, 0, score_.measures[static_cast<std::size_t>(measure_)].ticks());
        voice.beats.front().text = std::move(annotations.front().text);
        voice.beats.front().chord = std::move(annotations.front().chord);
    }

    void readBeat(ScoreTrack& track, Voice& voice, std::vector<Beat>& annotations)
    {
        const auto flags = in_.readU8();
        const auto isEmpty = (flags & 0x40) != 0 && in_.readU8() == 0;

        Beat beat;
        beat.duration = readDuration(flags);
        const auto strings = static_cast<int>(track.tuningMidi.size());
        BeatEffects effects;
        if (flags & 0x02)
            beat.chord = readChord(strings);
        if (flags & 0x04)
            beat.text = readText();
        if (flags & 0x08)
            effects = readBeatEffects(beat);
        if (flags & 0x10)
            readMixChange(track);

        const auto played = in_.readU8();
        for (int bit = 6; bit >= 0; --bit)
        {
            const auto fromHighest = 6 - bit;
            if ((played & (1 << bit)) != 0 && fromHighest < strings)
                readNote(beat, strings - 1 - fromHighest, effects);
        }
        if (version_ >= 500)
        {
            const auto display = in_.readU16LE();
            if (display & 0x0800)
                in_.skip(1); // beaming
            if (display & 0x0170)
                warnings_.lost("octave marks (8va)");
        }
        if (beat.notes.empty() && !effects.tremoloBar.empty())
            warnings_.lost("tremolo bar on rests");

        if (isEmpty)
        {
            if (!beat.text.empty() || beat.chord)
                annotations.push_back(std::move(beat));
            return;
        }
        tick_ += beat.duration.ticks();
        voice.beats.push_back(std::move(beat));
    }

    Duration readDuration(int flags)
    {
        const auto value = in_.readI8();
        if (value < -2 || value > 6)
            throw FormatError("The file is damaged");
        const auto dots = (flags & 0x01) != 0 ? 1 : 0;
        const auto notes = (flags & 0x20) != 0 ? in_.readI32LE() : 1;
        if (notes < 1 || notes > 64)
            throw FormatError("The file is damaged");
        auto space = 1;
        while (space * 2 < notes)
            space *= 2;
        return makeDuration(1 << (value + 2), dots, notes, space);
    }

    ScoreChord readChord(int strings)
    {
        ScoreChord chord;
        chord.frets.assign(static_cast<std::size_t>(strings), -1);
        const auto readFrets = [&](int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const auto fret = in_.readI32LE();
                if (i < strings)
                    chord.frets[static_cast<std::size_t>(strings - 1 - i)] = std::max(-1, fret);
            }
        };

        if (in_.readU8() == 0)
        {
            chord.name = readText();
            chord.baseFret = in_.readI32LE();
            if (chord.baseFret != 0)
                readFrets(6);
        }
        else if (version_ < 400)
        {
            in_.skip(25); // spelling: sharps, root, type, extension, bass, tonality, added note
            chord.name = readFixedText(34, in_.readU8());
            chord.baseFret = in_.readI32LE();
            readFrets(6);
            in_.skip(36); // barres and omissions
        }
        else
        {
            in_.skip(16);
            const auto length = in_.readU8();
            chord.name = readFixedText(22, length);
            in_.skip(3); // altered fifth, ninth, eleventh
            chord.baseFret = in_.readI32LE();
            readFrets(7);
            in_.skip(24); // barres, omissions
            chord.fingers.assign(static_cast<std::size_t>(strings), -1);
            for (int i = 0; i < 7; ++i)
            {
                const auto finger = in_.readI8();
                if (i < strings)
                    chord.fingers[static_cast<std::size_t>(strings - 1 - i)] = std::max<int>(-1, finger);
            }
            in_.skip(1); // shown
            if (std::all_of(chord.fingers.begin(), chord.fingers.end(), [](int finger) { return finger < 0; }))
                chord.fingers.clear();
        }
        chord.name = trimmed(chord.name);
        chord.baseFret = std::max(1, chord.baseFret);
        return chord;
    }

    BeatEffects readBeatEffects(Beat& beat)
    {
        BeatEffects effects;
        const auto flags = in_.readU8();
        const auto more = version_ >= 400 ? in_.readU8() : std::uint8_t { 0 };
        if ((flags & 0x02) || (version_ < 400 && (flags & 0x01)))
            effects.techniques |= Technique::vibrato;
        if (flags & 0x10)
            effects.techniques |= Technique::fadeIn;
        if (version_ < 400 && (flags & 0x0c))
            effects.harmonic = (flags & 0x04) != 0 ? HarmonicType::natural : HarmonicType::artificial;

        if (flags & 0x20)
        {
            const auto type = in_.readU8();
            if (type == 1)
                effects.techniques |= Technique::tap;
            else if (type == 2)
                effects.techniques |= Technique::slap;
            else if (type == 3)
                effects.techniques |= Technique::pop;
            if (version_ < 400)
            {
                const auto depth = in_.readI32LE();
                if (type == 0)
                    effects.tremoloBar = { { 0.0f, 0.0f }, { 0.5f, static_cast<float>(-depth) / 50.0f }, { 1.0f, 0.0f } };
            }
        }
        if (more & 0x04)
            effects.tremoloBar = readCurve();
        if (flags & 0x40)
        {
            const auto first = in_.readI8();
            const auto second = in_.readI8();
            const auto down = version_ >= 500 ? second : first;
            const auto up = version_ >= 500 ? first : second;
            if (up > 0)
                beat.stroke = Stroke::up;
            else if (down > 0)
                beat.stroke = Stroke::down;
        }
        if (more & 0x01)
            warnings_.lost("rasgueado");
        if (more & 0x02)
        {
            const auto direction = in_.readI8();
            if (beat.stroke == Stroke::none && direction > 0)
                beat.stroke = direction == 1 ? Stroke::pickUp : Stroke::pickDown;
        }
        return effects;
    }

    std::vector<CurvePoint> readCurve()
    {
        in_.skip(5); // preset and overall depth
        std::vector<CurvePoint> curve;
        const auto count = in_.readI32LE();
        for (int i = 0; i < count; ++i)
        {
            const auto position = static_cast<float>(in_.readI32LE()) / 60.0f;
            const auto value = static_cast<float>(in_.readI32LE()) / 50.0f;
            in_.skip(1); // vibrato
            curve.push_back({ position, value });
        }
        return curve;
    }

    void readMixChange(ScoreTrack& track)
    {
        const auto program = in_.readI8();
        if (version_ >= 500)
            in_.skip(16); // sampled instrument
        const auto volume = in_.readI8();
        const auto pan = in_.readI8();
        std::array<int, 4> effects;
        for (auto& effect : effects)
            effect = in_.readI8();
        if (version_ >= 500)
            readText(); // tempo name
        const auto tempo = in_.readI32LE();

        in_.skip((volume >= 0 ? 1u : 0u) + (pan >= 0 ? 1u : 0u));
        for (const auto effect : effects)
            in_.skip(effect >= 0 ? 1 : 0);
        if (tempo >= 0)
            in_.skip(version_ > 500 ? 2 : 1);
        if (version_ >= 400)
            in_.skip(1); // which changes apply to every track
        if (version_ >= 500)
            in_.skip(1); // wah
        if (version_ > 500)
        {
            readText();
            readText();
        }

        if (tempo > 0)
            tempoChanges_.push_back({ measure_, tick_, tempo });
        if (measure_ == 0 && tick_ == 0)
        {
            if (program >= 0)
                track.midiProgram = program;
            if (volume >= 0)
                track.volume = static_cast<float>(volume) / 16.0f;
            if (pan >= 0)
                track.pan = static_cast<float>(pan - 8) / 8.0f;
        }
        else if (program >= 0 || volume >= 0 || pan >= 0)
        {
            warnings_.lost("instrument, volume and pan changes during the song");
        }
    }

    void readNote(Beat& beat, int stringIndex, const BeatEffects& effects)
    {
        const auto flags = in_.readU8();
        ScoreNote note;
        note.stringIndex = stringIndex;
        note.techniques = effects.techniques;
        note.harmonic = effects.harmonic;
        note.tremoloBar = effects.tremoloBar;
        if ((flags & 0x02) && version_ >= 500)
            note.techniques |= Technique::heavyAccent;
        if (flags & 0x04)
            note.techniques |= Technique::ghostNote;
        if (flags & 0x40)
            note.techniques |= Technique::accent;

        if (flags & 0x20)
        {
            const auto type = in_.readU8();
            note.tied = type == 2;
            if (type == 3)
                note.techniques |= Technique::mute;
        }
        if ((flags & 0x01) && version_ < 500)
            in_.skip(2); // duration of its own
        const auto velocity = velocityOf((flags & 0x10) != 0 ? in_.readI8() : 6);
        if (beat.notes.empty())
            beat.velocity = velocity;
        else if (velocity != beat.velocity)
            warnings_.lost("different dynamics within a chord");
        if (flags & 0x20)
        {
            const auto fret = in_.readI8();
            note.fret = fret >= 0 && fret < 100 ? fret : 0;
        }
        if (flags & 0x80)
        {
            note.leftHandFinger = std::max<int>(-1, in_.readI8());
            if (in_.readI8() >= 0)
                warnings_.lost("right hand fingering");
        }
        if (version_ >= 500)
            in_.skip((flags & 0x01) != 0 ? 9 : 1); // length in percent, accidental swap
        if (flags & 0x08)
            readNoteEffects(note);
        flagDetails(note);
        beat.notes.push_back(std::move(note));
    }

    void readNoteEffects(ScoreNote& note)
    {
        const auto flags = in_.readU8();
        const auto more = version_ >= 400 ? in_.readU8() : std::uint8_t { 0 };
        if (flags & 0x02)
            note.techniques |= Technique::hammerOn; // marks the origin until moveHammersToTargets
        if (flags & 0x08)
            note.techniques |= Technique::letRing;
        if (more & 0x01)
            note.techniques |= Technique::staccato;
        if (more & 0x02)
            note.techniques |= Technique::palmMute;
        if (more & 0x40)
            note.techniques |= Technique::vibrato;

        if (flags & 0x01)
            note.bend = readCurve();
        if (flags & 0x10)
            note.grace = readGrace();
        if (version_ < 400 && (flags & 0x04))
            note.slide = SlideType::shift;
        if (more & 0x04)
        {
            const auto speed = in_.readU8();
            note.tremoloPickingDenominator = speed == 1 ? 8 : speed == 2 ? 16 : 32;
        }
        if (more & 0x08)
            note.slide = readSlide();
        if (more & 0x10)
            note.harmonic = readHarmonic();
        if (more & 0x20)
        {
            note.trillFret = std::max<int>(0, in_.readI8());
            note.trillDenominator = 8 << std::clamp<int>(in_.readI8(), 1, 3);
        }
    }

    GraceNote readGrace()
    {
        GraceNote grace;
        const auto fret = in_.readU8();
        in_.skip(1); // dynamic
        const auto transition = in_.readU8();
        const auto length = in_.readU8();
        grace.fret = fret == 255 ? 0 : fret;
        grace.dead = fret == 255;
        grace.denominator = 128 >> std::clamp<int>(length, 1, 3);
        if (transition == 1)
            grace.slide = SlideType::legato;
        else if (transition == 2)
            warnings_.lost("bends from grace notes");
        grace.hammer = transition == 3;
        if (version_ >= 500)
        {
            const auto flags = in_.readU8();
            grace.dead = (flags & 0x01) != 0;
            grace.onBeat = (flags & 0x02) != 0;
        }
        return grace;
    }

    SlideType readSlide()
    {
        if (version_ < 500)
        {
            switch (in_.readI8())
            {
                case -2: return SlideType::intoFromAbove;
                case -1: return SlideType::intoFromBelow;
                case 1: return SlideType::shift;
                case 2: return SlideType::legato;
                case 3: return SlideType::outDown;
                case 4: return SlideType::outUp;
                default: return SlideType::none;
            }
        }
        constexpr std::array<SlideType, 6> types { SlideType::shift,         SlideType::legato,
                                                   SlideType::outDown,       SlideType::outUp,
                                                   SlideType::intoFromBelow, SlideType::intoFromAbove };
        const auto flags = in_.readU8() & 0x3f;
        if ((flags & (flags - 1)) != 0)
            warnings_.lost("second slide on the same note");
        for (std::size_t i = 0; i < types.size(); ++i)
            if (flags & (1 << i))
                return types[i];
        return SlideType::none;
    }

    HarmonicType readHarmonic()
    {
        const auto type = in_.readI8();
        if (version_ >= 500 && type == 2)
        {
            in_.skip(2); // sounding note
            if (in_.readU8() != 1)
                warnings_.lost("touch point of artificial harmonics");
            return HarmonicType::artificial;
        }
        if (version_ >= 500 && type == 3)
            in_.skip(1); // tapped fret
        switch (type)
        {
            case 1: return HarmonicType::natural;
            case 3: return HarmonicType::tapped;
            case 4: return HarmonicType::pinch;
            case 5: return HarmonicType::semi;
            case 15:
            case 17: warnings_.lost("touch point of artificial harmonics"); return HarmonicType::artificial;
            case 22: return HarmonicType::artificial;
            default: return HarmonicType::none;
        }
    }

    void applyTempoChanges()
    {
        std::stable_sort(tempoChanges_.begin(), tempoChanges_.end(), [](const TempoChange& a, const TempoChange& b)
        {
            return a.measure != b.measure ? a.measure < b.measure : a.tick < b.tick;
        });
        for (const auto& change : tempoChanges_)
        {
            const auto length = score_.measures[static_cast<std::size_t>(change.measure)].ticks();
            if (change.tick != 0)
                warnings_.add("Tempo changes inside a measure were moved to the nearest bar line");
            setTempo(score_, change.measure + (change.tick * 2 >= length ? 1 : 0), change.bpm);
        }
    }

    ingest::ByteReader in_;
    Warnings& warnings_;
    const int version_;
    Score score_;
    int songKey_ = 0;
    std::array<Channel, 64> channels_ {};
    std::vector<TempoChange> tempoChanges_;
    int measure_ = 0;
    int tick_ = 0;
};
} // namespace

bool looksLikeGuitarPro(Bytes bytes) { return versionOf(bytes) > 0; }

Score readGuitarPro(Bytes bytes, Warnings& warnings) { return GuitarProReader(bytes, warnings).read(); }

ScoreMeta readGuitarProMeta(Bytes start)
{
    Warnings ignored;
    return GuitarProReader(start, ignored).readMeta();
}

} // namespace toanjam::formats
