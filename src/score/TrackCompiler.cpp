#include "score/TrackCompiler.h"

#include "score/ChordTracker.h"
#include "score/Dynamics.h"
#include "score/HandPositions.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{

constexpr double kSameMomentSec = 1.0e-4;
constexpr double kDeadNoteSec = 0.08;
constexpr double kSlideInSec = 0.06;
constexpr double kBrushStepSec = 0.02;  // between neighbouring strings of a slow strum
constexpr int kSlideInFrets = 2;
constexpr int kSlideOutFrets = 5;
constexpr int kFastestStroke = 32;      // tremolo this fast is one held note, slower is counted out

// Techniques that mean nothing without the typed fields that describe them.
constexpr auto kNeedsDetail = Technique::bend | Technique::slide | Technique::unpitchedSlide | Technique::tremoloBar
    | Technique::trill | Technique::chord;

// A note as it will sound, before it knows its neighbours on the string.
struct Sound
{
    int stringIndex = 0;
    int fret = 0;
    int voice = 0;
    double startSec = 0.0;
    double endSec = 0.0;
    double delaySec = 0.0; // strums reach the later strings later
    double longestRingSec = 0.0;
    std::uint32_t techniques = 0;
    int dynamic = kDefaultDynamic;
    int chordId = -1;
    int finger = -1;
    SlideType slide = SlideType::none;
    int slideOutFret = -1;
    int slideTo = -1;
    int slideUnpitchTo = -1;
    int otherFret = -1;     // trills
    double strokeSec = 0.0; // trills and counted tremolo picking
    float maxBend = 0.0f;
    std::vector<BendPoint> bends;
};

float valueAt(const std::vector<CurvePoint>& curve, float position)
{
    if (curve.empty())
        return 0.0f;
    const auto after = std::find_if(curve.begin(), curve.end(), [&](const CurvePoint& p) { return p.position > position; });
    if (after == curve.begin())
        return after->semitones;
    if (after == curve.end())
        return curve.back().semitones;
    const auto& a = *(after - 1);
    return a.semitones + (after->semitones - a.semitones) * (position - a.position) / (after->position - a.position);
}

// Bends and the tremolo bar both move the pitch, so what is heard is their sum.
void addPitchCurve(Sound& sound, const ScoreNote& note, double startSec, double endSec)
{
    std::vector<float> positions;
    for (const auto* curve : { &note.bend, &note.tremoloBar })
        for (const auto& point : *curve)
            positions.push_back(std::clamp(point.position, 0.0f, 1.0f));
    std::sort(positions.begin(), positions.end());
    positions.erase(std::unique(positions.begin(), positions.end()), positions.end());

    for (const auto position : positions)
        sound.bends.push_back({ startSec + (endSec - startSec) * position,
                                valueAt(note.bend, position) + valueAt(note.tremoloBar, position) });
    for (const auto& point : note.bend)
        sound.maxBend = std::max(sound.maxBend, point.semitones);
    if (!note.bend.empty())
        sound.techniques |= Technique::bend;
    if (!note.tremoloBar.empty())
        sound.techniques |= Technique::tremoloBar;
}

std::uint32_t techniquesOf(const ScoreNote& note)
{
    auto techniques = note.techniques & ~kNeedsDetail;
    if (note.harmonic != HarmonicType::none)
        techniques |= Technique::harmonic;
    if (note.harmonic == HarmonicType::pinch)
        techniques |= Technique::pinchHarmonic;
    if (note.harmonic == HarmonicType::tapped)
        techniques |= Technique::tap;
    if (note.tremoloPickingDenominator >= kFastestStroke)
        techniques |= Technique::tremoloPicking;
    else if (note.tremoloPickingDenominator > 0)
        techniques &= ~static_cast<std::uint32_t>(Technique::tremoloPicking);
    return techniques;
}

// Shuffles straight pairs into long-short ones. Pairs that hold any other rhythm stay as written.
class Swing
{
public:
    Swing(TripletFeel feel, const std::vector<Beat>& beats)
        : pair_(feel == TripletFeel::none ? 0 : feel == TripletFeel::eighth ? kTicksPerQuarter : kTicksPerQuarter / 2)
    {
        if (pair_ == 0)
            return;
        auto tick = 0;
        for (const auto& beat : beats)
        {
            tick += beat.duration.ticks();
            if (tick % pair_ == 0)
                continue;
            const auto index = static_cast<std::size_t>(tick / pair_);
            if (index >= straight_.size())
                straight_.resize(index + 1, false);
            if (tick % pair_ != pair_ / 2)
                straight_[index] = true;
        }
    }

    double operator()(int tick) const
    {
        if (pair_ == 0 || tick % pair_ != pair_ / 2 || straight_[static_cast<std::size_t>(tick / pair_)])
            return tick;
        return tick / pair_ * pair_ + pair_ * 2.0 / 3.0;
    }

private:
    int pair_;
    std::vector<bool> straight_;
};

class TrackCompiler
{
public:
    TrackCompiler(const ScoreTrack& source, const std::vector<MeasureHeader>& headers, const ScoreClock& clock)
        : source_(source), headers_(headers), clock_(clock), chords_(source.tuningMidi.size())
    {
    }

    Track compile()
    {
        for (int voice = 0; voice < 2; ++voice)
            readVoice(voice);
        connectStrings();

        Track track;
        track.name = source_.name;
        track.role = source_.role;
        track.tuningMidi = source_.tuningMidi;
        track.capo = source_.capo;
        track.midiProgram = source_.midiProgram;
        track.percussion = source_.percussion;
        track.colourArgb = source_.colourArgb;
        track.volume = source_.volume;
        track.pan = source_.pan;
        track.muted = source_.muted;

        for (const auto& sound : sounds_)
            play(sound, track.notes);
        std::stable_sort(track.notes.begin(), track.notes.end(), [](const Note& a, const Note& b)
        {
            return a.timeSec != b.timeSec ? a.timeSec < b.timeSec : a.stringIndex < b.stringIndex;
        });

        if (!source_.percussion && !clock_.timeline().empty())
        {
            chords_.moveInto(track);
            track.handPositions = inferHandPositions(track.notes, clock_.timeline().front().startSec,
                                                     clock_.timeline().back().endSec);
        }
        return track;
    }

private:
    void readVoice(int voice)
    {
        voice_ = voice;
        previous_.assign(source_.tuningMidi.size(), -1);
        const auto& timeline = clock_.timeline();
        for (std::size_t played = 0; played < timeline.size(); ++played)
        {
            const auto m = static_cast<std::size_t>(timeline[played].measureIndex);
            if (m >= source_.measures.size())
                continue;
            // After a repeat jumps, a tie can only join what happens to match.
            joined_ = played > 0 && timeline[played - 1].measureIndex + 1 == timeline[played].measureIndex;
            measureSec_ = timeline[played].endSec - timeline[played].startSec;

            const auto& beats = source_.measures[m].voices[static_cast<std::size_t>(voice)].beats;
            const auto measureTicks = headers_[m].ticks();
            const Swing swing(headers_[m].tripletFeel, beats);
            auto tick = 0;
            for (const auto& beat : beats)
            {
                if (tick >= measureTicks)
                    break; // more beats than the bar can hold
                const auto end = std::min(tick + beat.duration.ticks(), measureTicks);
                const auto startSec = clock_.timeAt(played, swing(tick));
                const auto endSec = clock_.timeAt(played, end == tick + beat.duration.ticks() ? swing(end) : end);
                secPerTick_ = (endSec - startSec) / std::max(1, end - tick);
                readBeat(beat, startSec, endSec);
                tick = end;
                joined_ = true;
            }
        }
        chords_.nextVoice();
    }

    void readBeat(const Beat& beat, double startSec, double endSec)
    {
        if (beat.isRest())
        {
            rests_[static_cast<std::size_t>(voice_)].push_back(startSec);
            return;
        }

        const auto chordId = source_.percussion ? -1 : chords_.addBeat(beat, startSec, endSec);
        for (const auto& note : beat.notes)
        {
            if (note.stringIndex < 0 || static_cast<std::size_t>(note.stringIndex) >= previous_.size())
                continue;
            if (note.tied && continueTie(note, startSec, endSec))
                continue;

            Sound sound;
            sound.stringIndex = note.stringIndex;
            sound.fret = note.fret;
            sound.voice = voice_;
            sound.startSec = startSec;
            sound.endSec = endSec;
            sound.longestRingSec = measureSec_;
            sound.techniques = techniquesOf(note);
            sound.dynamic = beat.velocity;
            sound.chordId = chordId;
            if (chordId >= 0)
                sound.techniques |= Technique::chord;
            sound.finger = note.leftHandFinger >= 0 ? note.leftHandFinger : chords_.fingerOn(chordId, note.stringIndex);
            sound.slide = note.slide;
            sound.slideOutFret = note.slideOutFret;
            if (note.trillFret >= 0 && note.trillFret != note.fret)
            {
                sound.otherFret = note.trillFret;
                sound.strokeSec = lengthOf(note.trillDenominator);
            }
            else if (note.tremoloPickingDenominator > 0 && note.tremoloPickingDenominator < kFastestStroke)
            {
                sound.strokeSec = lengthOf(note.tremoloPickingDenominator);
            }
            sound.delaySec = brushDelay(beat, note.stringIndex, endSec - startSec);
            addApproach(note, sound);
            addPitchCurve(sound, note, sound.startSec, endSec);
            previous_[static_cast<std::size_t>(note.stringIndex)] = static_cast<int>(sounds_.size());
            sounds_.push_back(std::move(sound));
        }
    }

    double lengthOf(int denominator) const { return kTicksPerQuarter * 4.0 / std::max(1, denominator) * secPerTick_; }

    bool continueTie(const ScoreNote& note, double startSec, double endSec)
    {
        const auto index = previous_[static_cast<std::size_t>(note.stringIndex)];
        if (index < 0)
            return false;
        auto& sound = sounds_[static_cast<std::size_t>(index)];
        if (std::abs(sound.endSec - startSec) > kSameMomentSec || (!joined_ && sound.fret != note.fret))
            return false;

        sound.endSec = endSec;
        sound.techniques |= note.techniques & (Technique::vibrato | Technique::letRing);
        sound.techniques |= note.techniques & static_cast<std::uint32_t>(Technique::linkNext);
        if (note.slide != SlideType::none)
        {
            sound.slide = note.slide;
            sound.slideOutFret = note.slideOutFret;
        }
        addPitchCurve(sound, note, startSec, endSec);
        return true;
    }

    static double brushDelay(const Beat& beat, int stringIndex, double lengthSec)
    {
        if (beat.stroke != Stroke::down && beat.stroke != Stroke::up)
            return 0.0;
        // A downstroke meets the low strings first.
        const auto before = std::count_if(beat.notes.begin(), beat.notes.end(), [&](const ScoreNote& other)
        {
            return beat.stroke == Stroke::down ? other.stringIndex < stringIndex : other.stringIndex > stringIndex;
        });
        const auto step = std::min(kBrushStepSec, lengthSec / (2.0 * static_cast<double>(beat.notes.size())));
        return static_cast<double>(before) * step;
    }

    // Grace notes and slides into a note are short notes of their own. They take their time from
    // whatever sounded before, or from the note itself when they belong on the beat.
    void addApproach(const ScoreNote& note, Sound& sound)
    {
        Sound lead = sound;
        lead.techniques = 0;
        lead.chordId = lead.finger = lead.otherFret = -1;
        lead.delaySec = lead.strokeSec = 0.0;
        lead.slide = SlideType::none;
        auto length = 0.0;
        auto onBeat = false;

        if (note.grace)
        {
            const auto& grace = *note.grace;
            lead.fret = grace.fret;
            length = lengthOf(grace.denominator);
            onBeat = grace.onBeat;
            if (grace.dead)
                lead.techniques |= Technique::mute;
            if (grace.slide != SlideType::none && grace.fret != note.fret)
            {
                lead.slideTo = note.fret;
                lead.techniques |= Technique::slide | Technique::linkNext;
                sound.techniques |= Technique::legato;
            }
            else if (grace.hammer)
            {
                sound.techniques |= Technique::hammerOn; // or a pull-off; connectStrings() decides
            }
        }
        else if ((note.slide == SlideType::intoFromBelow && note.fret > 1) || note.slide == SlideType::intoFromAbove)
        {
            lead.fret = note.slide == SlideType::intoFromAbove ? note.fret + kSlideInFrets
                                                               : std::max(1, note.fret - kSlideInFrets);
            length = kSlideInSec;
            lead.slideTo = note.fret;
            lead.techniques |= Technique::slide | Technique::linkNext;
            sound.techniques |= Technique::legato;
        }
        else
        {
            return;
        }

        const auto before = previous_[static_cast<std::size_t>(note.stringIndex)];
        const auto earliest = before >= 0 ? sounds_[static_cast<std::size_t>(before)].startSec : 0.0;
        if (!onBeat && sound.startSec - earliest > kSameMomentSec)
        {
            lead.endSec = sound.startSec;
            lead.startSec = sound.startSec - std::min(length, (sound.startSec - earliest) / 2.0);
        }
        else
        {
            lead.endSec = sound.startSec + std::min(length, (sound.endSec - sound.startSec) / 2.0);
            sound.startSec = lead.endSec;
        }
        sounds_.push_back(std::move(lead));
    }

    // Everything that depends on the note before or after on the same string.
    void connectStrings()
    {
        std::stable_sort(sounds_.begin(), sounds_.end(), [](const Sound& a, const Sound& b) { return a.startSec < b.startSec; });
        std::vector<Sound*> last(source_.tuningMidi.size(), nullptr);
        for (auto& sound : sounds_)
        {
            auto& previous = last[static_cast<std::size_t>(sound.stringIndex)];
            if (previous != nullptr)
                finish(*previous, &sound);
            resolveHammer(sound, previous);
            previous = &sound;
        }
        for (auto* sound : last)
            if (sound != nullptr)
                finish(*sound, nullptr);
    }

    static void resolveHammer(Sound& sound, const Sound* previous)
    {
        constexpr auto both = Technique::hammerOn | Technique::pullOff;
        if ((sound.techniques & both) == 0 || previous == nullptr)
            return;
        const auto from = previous->slideTo >= 0 && previous->slideUnpitchTo < 0 ? previous->slideTo : previous->fret;
        if (from == sound.fret)
            return;
        sound.techniques &= ~both;
        sound.techniques |= from < sound.fret ? Technique::hammerOn : Technique::pullOff;
    }

    void finish(Sound& sound, Sound* next) const
    {
        const auto writtenEnd = sound.endSec;
        if (hasTechnique(sound.techniques, Technique::letRing))
        {
            // Rings until the string is needed again or the voice rests, but not forever.
            const auto& rests = rests_[static_cast<std::size_t>(sound.voice)];
            const auto rest = std::lower_bound(rests.begin(), rests.end(), writtenEnd - kSameMomentSec);
            const auto limit = sound.startSec + sound.longestRingSec;
            sound.endSec = std::max(writtenEnd, rest == rests.end() ? limit : std::min(limit, *rest));
        }
        if (next != nullptr)
            sound.endSec = std::min(sound.endSec, next->startSec);

        auto slideOut = 0;
        if (sound.slide == SlideType::shift || sound.slide == SlideType::legato)
        {
            if (next != nullptr && next->startSec - writtenEnd < sound.longestRingSec)
            {
                if (next->fret != sound.fret)
                {
                    sound.slideTo = next->fret;
                    sound.techniques |= Technique::slide;
                }
                if (sound.slide == SlideType::legato)
                {
                    sound.techniques |= Technique::linkNext;
                    next->techniques |= Technique::legato;
                }
            }
            else
            {
                slideOut = -kSlideOutFrets; // nothing to arrive at
            }
        }
        else if (sound.slide == SlideType::outDown || sound.slide == SlideType::outUp)
        {
            slideOut = sound.slideOutFret >= 0               ? sound.slideOutFret - sound.fret
                     : sound.slide == SlideType::outUp ? kSlideOutFrets
                                                       : -kSlideOutFrets;
        }

        if (const auto target = std::max(1, sound.fret + slideOut); slideOut != 0 && sound.fret > 0 && target != sound.fret)
        {
            sound.slideTo = sound.slideUnpitchTo = target;
            sound.techniques |= Technique::slide | Technique::unpitchedSlide;
        }
    }

    static void play(const Sound& sound, std::vector<Note>& notes)
    {
        const auto room = std::max(0.0, sound.endSec - sound.startSec);
        const auto delay = std::min(sound.delaySec, room / 2.0);
        auto length = room - delay;
        if (hasTechnique(sound.techniques, Technique::staccato))
            length /= 2.0;
        if (hasTechnique(sound.techniques, Technique::mute))
            length = std::min(length, kDeadNoteSec);

        Note note;
        note.timeSec = sound.startSec + delay;
        note.durationSec = length;
        note.stringIndex = sound.stringIndex;
        note.fret = sound.fret;
        note.techniques = sound.techniques;
        note.velocity = velocityFor(sound.dynamic, sound.techniques);
        note.chordId = sound.chordId;
        note.leftHandFinger = sound.finger;

        const auto strokes = sound.strokeSec > 0.0 ? static_cast<int>(std::lround(length / sound.strokeSec)) : 1;
        if (strokes < 2)
        {
            note.slideTo = sound.slideTo;
            note.slideUnpitchTo = sound.slideUnpitchTo;
            note.maxBend = sound.maxBend;
            note.bends = sound.bends;
            for (auto& bend : note.bends)
                bend.timeSec = std::clamp(bend.timeSec, note.timeSec, note.timeSec + note.durationSec);
            notes.push_back(std::move(note));
            return;
        }

        note.techniques &= ~(Technique::bend | Technique::slide | Technique::unpitchedSlide | Technique::tremoloBar
                             | Technique::linkNext);
        note.durationSec = length / strokes;
        for (int i = 0; i < strokes; ++i)
        {
            auto stroke = note;
            stroke.timeSec += note.durationSec * i;
            if (sound.otherFret >= 0)
            {
                // Only the first note of a trill is picked.
                const auto other = i % 2 == 1;
                stroke.fret = other ? sound.otherFret : sound.fret;
                if (i > 0)
                {
                    stroke.techniques &= ~(Technique::hammerOn | Technique::pullOff);
                    stroke.techniques |= other == (sound.otherFret > sound.fret) ? Technique::hammerOn : Technique::pullOff;
                }
            }
            notes.push_back(std::move(stroke));
        }
    }

    const ScoreTrack& source_;
    const std::vector<MeasureHeader>& headers_;
    const ScoreClock& clock_;
    ChordTracker chords_;

    int voice_ = 0;
    bool joined_ = false; // this beat directly follows the previous one on the page
    double measureSec_ = 0.0;
    double secPerTick_ = 0.0;
    std::vector<int> previous_; // per string: the voice's latest sound
    std::array<std::vector<double>, 2> rests_;
    std::vector<Sound> sounds_;
};

} // namespace

Track compileTrack(const ScoreTrack& source, const std::vector<MeasureHeader>& headers, const ScoreClock& clock)
{
    return TrackCompiler(source, headers, clock).compile();
}

} // namespace toanjam
