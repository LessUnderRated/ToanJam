#include "scoreview/MeasurePlan.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "scoreview/MusicFont.h"
#include "scoreview/Pitch.h"
#include "scoreview/ScoreStyle.h"
#include "scoreview/StaffCanvas.h"

namespace toanjam
{

namespace
{
constexpr float kColumnGap = 0.45f;

// Ideal room after a value; each doubling of its length widens it by the same factor.
float springWidth(double ticks)
{
    return 2.3f * static_cast<float>(std::pow(1.38, std::log2(juce::jmax(20.0, ticks) / 240.0)));
}

char32_t headGlyph(const ScoreNote& note, const Duration& duration, bool drums)
{
    const auto pick = [&](char32_t whole, char32_t half, char32_t black)
    {
        return duration.denominator == 1 ? whole : duration.denominator == 2 ? half : black;
    };
    using Head = DrumSymbol::Head;
    const auto shape = drums ? drumSymbol(note.fret).head : Head::normal;
    if (shape == Head::circledCross)
        return glyphs::headCircleX;
    if (shape == Head::triangle)
        return pick(glyphs::headTriangleWhole, glyphs::headTriangleHalf, glyphs::headTriangleBlack);
    if (shape == Head::cross || (!drums && hasTechnique(note.techniques, Technique::mute)))
        return pick(glyphs::headXWhole, glyphs::headXHalf, glyphs::headXBlack);
    if (shape == Head::diamond || (!drums && note.harmonic != HarmonicType::none))
        return pick(glyphs::headDiamondWhole, glyphs::headDiamondHalf, glyphs::headDiamondBlack);
    return pick(glyphs::headWhole, glyphs::headHalf, glyphs::headBlack);
}

char32_t accidentalGlyph(int alter)
{
    switch (alter)
    {
        case -2: return glyphs::accidentalDoubleFlat;
        case -1: return glyphs::accidentalFlat;
        case 1: return glyphs::accidentalSharp;
        case 2: return glyphs::accidentalDoubleSharp;
        default: return glyphs::accidentalNatural;
    }
}

FretLabel fretLabel(const ScoreNote& note)
{
    juce::String text = hasTechnique(note.techniques, Technique::mute) ? juce::String("X") : juce::String(note.fret);
    if (note.harmonic != HarmonicType::none)
        text = "<" + text + ">";
    if (note.tied || hasTechnique(note.techniques, Technique::ghostNote))
        text = "(" + text + ")";
    FretLabel label { text, textWidth(text, style::kFret) };
    if (note.trillFret >= 0)
    {
        label.trill = "(" + juce::String(note.trillFret) + ")";
        label.trillWidth = textWidth(label.trill, style::kGraceFret);
    }
    return label;
}

// Room behind a fret number for its bend: every rise, hold and release needs a stretch of
// arrow, and the last amount written over it half its width.
float bendWidth(const ScoreNote& note)
{
    return note.bend.empty() ? 0.0f : 1.05f + 0.8f * static_cast<float>(juce::jmin(5, static_cast<int>(note.bend.size()) - 1));
}

// Works out one measure; the accidentals in force are the state that needs an object.
class Planner
{
public:
    Planner(const ScoreTrack& track, MeasurePlan& plan, bool staff, bool tab)
        : track_(track), plan_(plan), staff_(staff), tab_(tab)
    {
    }

    void run()
    {
        addBeats();
        addColumns();
        if (staff_)
            chooseStems();
        for (std::size_t c = 0; c < plan_.columns.size(); ++c)
        {
            if (staff_)
                placeHeads(c);
            separateVoices(c);
            if (staff_ && !track_.percussion)
                placeAccidentals(c);
            placeDots(c);
        }
        measureInk();
        setSprings();
    }

private:
    // How the accidentals of a beat are chosen. Tied notes keep the spelling they started with.
    int leanOf(int voice, int index) const
    {
        auto measure = plan_.index;
        const auto beatsIn = [&](int m) -> const std::vector<Beat>&
        {
            return track_.measures[static_cast<std::size_t>(m)].voices[static_cast<std::size_t>(voice)].beats;
        };
        const auto isTied = [](const ScoreNote& n) { return n.tied; };
        const auto* beat = &beatsIn(measure)[static_cast<std::size_t>(index)];
        while (std::any_of(beat->notes.begin(), beat->notes.end(), isTied))
        {
            if (index == 0 && (measure == 0 || beatsIn(measure - 1).empty()))
                break;
            index = index > 0 ? index - 1 : static_cast<int>(beatsIn(--measure).size()) - 1;
            beat = &beatsIn(measure)[static_cast<std::size_t>(index)];
        }
        std::vector<int> pitches;
        for (const auto& note : beat->notes)
            pitches.push_back(writtenPitch(track_, note));
        return chordLean(pitches, plan_.fifths());
    }

    void addBeats()
    {
        const auto clefStep = bottomLineStep(plan_.content->clef);
        for (int v = 0; v < 2; ++v)
        {
            const auto& voice = plan_.content->voices[static_cast<std::size_t>(v)];
            const auto offset = static_cast<int>(plan_.beats.size());
            plan_.voiceStart[v] = offset;
            const auto spans = beatSpans(voice);
            for (std::size_t i = 0; i < voice.beats.size(); ++i)
            {
                BeatPlan beat;
                beat.beat = &voice.beats[i];
                beat.voice = v;
                beat.index = static_cast<int>(i);
                beat.span = spans[i];
                beat.lean = track_.percussion ? 0 : leanOf(v, beat.index);
                for (std::size_t n = 0; n < beat.beat->notes.size(); ++n)
                {
                    const auto& note = beat.beat->notes[n];
                    beat.frets.push_back(fretLabel(note));
                    HeadPlan head;
                    head.note = static_cast<int>(n);
                    if (track_.percussion)
                    {
                        const auto symbol = drumSymbol(note.fret);
                        head.staffStep = symbol.staffStep;
                        head.openMark = symbol.open;
                    }
                    else
                    {
                        head.staffStep = spellPitch(writtenPitch(track_, note), plan_.fifths(), beat.lean).step - clefStep;
                    }
                    head.glyph = headGlyph(note, beat.beat->duration, track_.percussion);
                    beat.heads.push_back(head);
                }
                std::stable_sort(beat.heads.begin(), beat.heads.end(),
                                 [](const HeadPlan& a, const HeadPlan& b) { return a.staffStep < b.staffStep; });
                for (const auto& head : beat.heads)
                    beat.headWidth = head.glyph == glyphs::headWhole ? musicGlyph(head.glyph).bounds.getWidth()
                                                                     : beat.headWidth;
                plan_.beats.push_back(std::move(beat));
            }
            for (auto group : beamGroups(voice, *plan_.header))
                plan_.beams.push_back({ group.first + offset, group.last + offset });
            for (auto group : tupletGroups(voice))
            {
                group.first += offset;
                group.last += offset;
                plan_.tuplets.push_back(group);
            }
            if (!spans.empty())
                plan_.endTick = juce::jmax(plan_.endTick, spans.back().end());
        }
        plan_.endTick = juce::jmax(plan_.endTick, plan_.header->ticks());

        const auto sounds = [&](int v)
        {
            return std::any_of(plan_.beats.begin(), plan_.beats.end(),
                               [v](const BeatPlan& b) { return b.voice == v && !b.beat->isRest(); });
        };
        plan_.polyphonic = sounds(1) && plan_.voiceStart[1] > 0;
        for (std::size_t g = 0; g < plan_.beams.size(); ++g)
            for (int i = plan_.beams[g].first; i <= plan_.beams[g].last; ++i)
                plan_.beats[static_cast<std::size_t>(i)].beam = static_cast<int>(g);

        // The second voice only shows its rests where it has something to say.
        if (!plan_.polyphonic && plan_.voiceStart[1] > 0)
            for (auto& beat : plan_.beats)
                beat.hidden = beat.voice == 1;
        for (auto& beat : plan_.beats)
            if (beat.voice == 1 && beat.beat->isRest())
                for (int i = 0; i < plan_.voiceStart[1]; ++i)
                {
                    const auto& other = plan_.beats[static_cast<std::size_t>(i)];
                    if (other.beat->isRest() && other.span.start == beat.span.start
                        && other.beat->duration == beat.beat->duration)
                        beat.hidden = true;
                }
    }

    void addColumns()
    {
        std::vector<int> ticks;
        for (const auto& beat : plan_.beats)
            ticks.push_back(beat.span.start);
        std::sort(ticks.begin(), ticks.end());
        // Rounding can put the same moment in two voices a tick apart.
        for (const auto tick : ticks)
            if (plan_.columns.empty() || tick - plan_.columns.back().tick > 2)
                plan_.columns.push_back({ tick });
        if (plan_.columns.empty())
            plan_.columns.push_back({ 0 });

        members_.resize(plan_.columns.size());
        for (std::size_t i = 0; i < plan_.beats.size(); ++i)
        {
            auto column = plan_.columns.size() - 1;
            while (column > 0 && plan_.columns[column].tick > plan_.beats[i].span.start)
                --column;
            plan_.beats[i].column = column;
            members_[column].push_back(i);
        }
    }

    void chooseStems()
    {
        const auto up = [](int low, int high) { return high - 4 < 4 - low; };
        for (auto& beat : plan_.beats)
            beat.stemUp = plan_.polyphonic ? beat.voice == 0
                                           : beat.heads.empty()
                                                 || up(beat.heads.front().staffStep, beat.heads.back().staffStep);
        if (plan_.polyphonic)
            return;
        for (const auto& group : plan_.beams)
        {
            auto low = 1000, high = -1000;
            for (int i = group.first; i <= group.last; ++i)
            {
                const auto& heads = plan_.beats[static_cast<std::size_t>(i)].heads;
                low = juce::jmin(low, heads.front().staffStep);
                high = juce::jmax(high, heads.back().staffStep);
            }
            for (int i = group.first; i <= group.last; ++i)
                plan_.beats[static_cast<std::size_t>(i)].stemUp = up(low, high);
        }
    }

    void placeHeads(std::size_t column)
    {
        for (const auto i : members_[column])
        {
            auto& beat = plan_.beats[i];

            // Walk away from the stem's far end, putting every other note of a cluster across the stem.
            auto previousStep = -1000;
            auto previousMoved = false;
            const auto count = beat.heads.size();
            for (std::size_t n = 0; n < count; ++n)
            {
                auto& head = beat.heads[beat.stemUp ? n : count - 1 - n];
                previousMoved = std::abs(head.staffStep - previousStep) <= 1 && !previousMoved;
                previousStep = head.staffStep;
                head.dx = !previousMoved ? 0.0f : beat.stemUp ? beat.headWidth - 0.12f : 0.12f - beat.headWidth;
            }
        }
    }

    // Moves the second voice aside where its notes would land on the first one's.
    void separateVoices(std::size_t column)
    {
        BeatPlan* sounding[2] {};
        for (const auto i : members_[column])
            if (!plan_.beats[i].heads.empty())
                sounding[plan_.beats[i].voice] = &plan_.beats[i];
        if (sounding[0] == nullptr || sounding[1] == nullptr)
            return;

        const auto& upper = *sounding[0];
        auto& lower = *sounding[1];
        if (staff_)
        {
            const auto gap = upper.heads.front().staffStep - lower.heads.back().staffStep;
            const auto sameHead = upper.heads.front().glyph == lower.heads.back().glyph
                               && upper.beat->duration.dots == lower.beat->duration.dots;
            if (gap == 1)
                lower.dx = upper.headWidth - 0.12f;
            else if (gap < 0 || (gap == 0 && !sameHead))
                lower.dx = upper.headWidth + 0.2f;
        }
        if (tab_)
            for (std::size_t a = 0; a < upper.frets.size(); ++a)
                for (std::size_t b = 0; b < lower.frets.size(); ++b)
                {
                    const auto& first = upper.beat->notes[a];
                    const auto& second = lower.beat->notes[b];
                    // Both voices holding the same note share one number.
                    if (first.stringIndex != second.stringIndex
                        || (lower.dx == 0.0f && upper.frets[a].trill.isEmpty() && upper.frets[a].text == lower.frets[b].text))
                        continue;
                    const auto left = (lower.headWidth - lower.frets[b].width) * 0.5f;
                    lower.dx = juce::jmax(lower.dx, fretRight(upper, a) - left + 0.25f);
                }
    }

    char32_t requiredAccidental(const SpelledPitch& pitch)
    {
        const auto it = inForce_.find(pitch.step);
        const auto current = it != inForce_.end() ? it->second : keyAlteration(pitch.letter(), plan_.fifths());
        if (current == pitch.alter)
            return 0;
        inForce_[pitch.step] = pitch.alter;
        return accidentalGlyph(pitch.alter);
    }

    void placeAccidentals(std::size_t column)
    {
        struct Pending
        {
            HeadPlan* head;
            float beatDx;
        };
        std::vector<Pending> pending;
        auto headsLeft = 0.0f;
        for (const auto i : members_[column])
        {
            auto& beat = plan_.beats[i];
            for (auto& head : beat.heads)
            {
                const auto& note = beat.beat->notes[static_cast<std::size_t>(head.note)];
                headsLeft = juce::jmin(headsLeft, beat.dx + head.dx - (isGhost(beat, head) ? 0.45f : 0.0f));
                const auto written = writtenPitch(track_, note);
                if (note.grace)
                {
                    const auto pitch = spellPitch(written - note.fret + note.grace->fret, plan_.fifths(), beat.lean);
                    head.graceStep = pitch.step - bottomLineStep(plan_.content->clef);
                    head.graceAccidental = requiredAccidental(pitch);
                }
                // A held note already has its accidental, and a dead one has no pitch to alter.
                if (note.tied || hasTechnique(note.techniques, Technique::mute))
                    continue;
                head.accidental = requiredAccidental(spellPitch(written, plan_.fifths(), beat.lean));
                if (head.accidental != 0)
                    pending.push_back({ &head, beat.dx });
            }
        }

        // Outermost notes first, alternating top and bottom, each as close to the chord as it fits.
        std::sort(pending.begin(), pending.end(),
                  [](const Pending& a, const Pending& b) { return a.head->staffStep > b.head->staffStep; });
        std::vector<juce::Rectangle<float>> placed;
        for (std::size_t n = 0; n < pending.size(); ++n)
        {
            auto& entry = pending[n % 2 == 0 ? n / 2 : pending.size() - 1 - n / 2];
            const auto shape = musicGlyph(entry.head->accidental).bounds;
            auto area = shape.withPosition(headsLeft - 0.22f - shape.getWidth(), entry.head->y() + shape.getY());
            for (auto moved = true; moved;)
            {
                moved = false;
                for (const auto& other : placed)
                    if (area.expanded(0.1f, 0.0f).intersects(other))
                    {
                        area.setX(other.getX() - 0.12f - area.getWidth());
                        moved = true;
                    }
            }
            placed.push_back(area);
            entry.head->accidentalDx = area.getX() - shape.getX() - entry.beatDx;
        }
    }

    void placeDots(std::size_t column)
    {
        auto right = 0.0f;
        for (const auto i : members_[column])
            for (const auto& head : plan_.beats[i].heads)
                right = juce::jmax(right, plan_.beats[i].dx + head.dx + plan_.beats[i].headWidth);
        for (const auto i : members_[column])
            plan_.beats[i].dotsDx = right + 0.35f - plan_.beats[i].dx;
    }

    void measureInk()
    {
        for (std::size_t c = 0; c < plan_.columns.size(); ++c)
        {
            auto left = 0.0f, right = 1.0f;
            for (const auto i : members_[c])
                if (const auto& beat = plan_.beats[i]; !beat.hidden)
                {
                    const auto ink = inkOf(beat);
                    left = juce::jmin(left, beat.dx + ink.getStart());
                    right = juce::jmax(right, beat.dx + ink.getEnd());
                }
            // Grace notes come before everything that sounds on the beat, then the brush arrow.
            for (const auto i : members_[c])
                if (plan_.beats[i].hasGrace())
                    left = placeGrace(plan_.beats[i], left);
            if (std::any_of(members_[c].begin(), members_[c].end(), [&](std::size_t i)
                            { return plan_.beats[i].beat->stroke == Stroke::down || plan_.beats[i].beat->stroke == Stroke::up; }))
                left -= 1.0f;
            plan_.columns[c].left = -left;
            plan_.columns[c].right = right;
        }
    }

    // What a beat draws around its own position, grace notes aside.
    juce::Range<float> inkOf(const BeatPlan& beat) const
    {
        auto left = 0.0f, right = beat.headWidth;
        if (staff_)
        {
            if (beat.beat->isRest())
                right = 1.3f;
            for (const auto& head : beat.heads)
            {
                const auto paren = isGhost(beat, head) ? 0.6f : 0.0f;
                left = juce::jmin(left, head.dx - paren, head.accidental != 0 ? head.accidentalDx : 0.0f);
                right = juce::jmax(right, head.dx + beat.headWidth + paren);
            }
            if (beat.beat->duration.dots > 0)
                right = juce::jmax(right, beat.dotsDx + 0.65f * static_cast<float>(beat.beat->duration.dots));
            if (beat.beam < 0 && beat.stemUp && !beat.heads.empty() && beamCount(beat.beat->duration) > 0)
                right = juce::jmax(right, beat.headWidth + 0.85f);
        }
        const auto& notes = beat.beat->notes;
        const auto bends = static_cast<int>(std::count_if(notes.begin(), notes.end(), [](const ScoreNote& n) { return !n.bend.empty(); }));
        for (std::size_t n = 0; n < beat.frets.size(); ++n)
            if (!notes[n].bend.empty())
                right = juce::jmax(right, fretRight(beat, n) + bendWidth(notes[n]) + kBendStagger * static_cast<float>(bends - 1));
        if (tab_)
            for (std::size_t n = 0; n < beat.frets.size(); ++n)
            {
                const auto slide = notes[n].slide;
                const auto lead = slide == SlideType::intoFromBelow || slide == SlideType::intoFromAbove ? 1.1f : 0.0f;
                const auto tail = slide == SlideType::outDown || slide == SlideType::outUp ? 1.1f : 0.0f;
                left = juce::jmin(left, (beat.headWidth - beat.frets[n].width) * 0.5f - lead);
                right = juce::jmax(right, fretRight(beat, n) + tail);
            }
        return { left, right };
    }

    static bool isGhost(const BeatPlan& beat, const HeadPlan& head)
    {
        return hasTechnique(beat.beat->notes[static_cast<std::size_t>(head.note)].techniques, Technique::ghostNote);
    }

    // Right edge of a fret number, with the second fret of a trill behind it.
    static float fretRight(const BeatPlan& beat, std::size_t note)
    {
        const auto& label = beat.frets[note];
        return (beat.headWidth + label.width) * 0.5f + (label.trill.isEmpty() ? 0.0f : 0.25f + label.trillWidth);
    }

    // Puts the grace notes of a beat to the left of `right`; returns their own left edge.
    float placeGrace(BeatPlan& beat, float right) const
    {
        auto lead = 0.0f; // accidentals, side by side in front of the heads
        for (auto& head : beat.heads)
            if (head.graceAccidental != 0)
            {
                head.graceAccidentalDx = lead;
                lead += musicGlyph(head.graceAccidental).bounds.getRight() * style::kGraceScale + 0.12f;
            }
        const auto left = right - 1.5f - lead;
        beat.graceDx = left - beat.dx + 0.1f;
        beat.graceHeadDx = beat.graceDx + lead;
        return left;
    }

    void setSprings()
    {
        auto& columns = plan_.columns;
        for (std::size_t c = 0; c < columns.size(); ++c)
        {
            const auto last = c + 1 == columns.size();
            const auto next = last ? plan_.endTick : columns[c + 1].tick;
            const auto gap = static_cast<double>(juce::jmax(20, next - columns[c].tick));

            // Where a longer value sounds on under a shorter one, spacing follows the shorter.
            auto shortest = gap;
            for (const auto& beat : plan_.beats)
                if (!beat.hidden && beat.span.start <= columns[c].tick && beat.span.end() > columns[c].tick)
                    shortest = juce::jmin(shortest, static_cast<double>(juce::jmax(20, beat.span.length)));
            // A gap longer than the notes in it is time still missing from an underfull measure.
            columns[c].ideal = shortest < gap ? springWidth(shortest) + 0.6f * springWidth(gap - shortest) : springWidth(gap);
            columns[c].minimum = columns[c].right + (last ? 0.7f : kColumnGap + columns[c + 1].left);
        }
        if (plan_.beats.empty())
            columns[0].ideal = 9.0f;

        // Names above neighbouring beats need room beside each other too.
        reserveWidths([](const Beat& beat) { return beat.chord ? textWidth(beat.chord->name, style::kChord) : 0.0f; });
        reserveWidths([](const Beat& beat) { return beat.text.empty() ? 0.0f : textWidth(beat.text, style::kBeatText); });
    }

    template <typename WidthOf>
    void reserveWidths(WidthOf widthOf)
    {
        auto& columns = plan_.columns;
        std::vector<float> widths(columns.size());
        for (const auto& beat : plan_.beats)
            widths[beat.column] = juce::jmax(widths[beat.column], widthOf(*beat.beat));

        for (std::size_t c = 0; c < columns.size(); ++c)
        {
            if (widths[c] <= 0.0f)
                continue;
            auto end = c + 1;
            auto room = columns[c].minimum;
            while (end < columns.size() && widths[end] <= 0.0f)
                room += columns[end++].minimum;
            const auto missing = widths[c] + 0.8f - room;
            if (missing > 0.0f)
                for (auto i = c; i < end; ++i)
                    columns[i].minimum += missing / static_cast<float>(end - c);
        }
    }

    const ScoreTrack& track_;
    MeasurePlan& plan_;
    bool staff_, tab_;
    std::vector<std::vector<std::size_t>> members_; // beats in each column
    std::map<int, int> inForce_;                    // step -> alteration set earlier in the measure
};
} // namespace

bool BeatPlan::hasGrace() const
{
    return std::any_of(beat->notes.begin(), beat->notes.end(), [](const ScoreNote& n) { return n.grace.has_value(); });
}

int MeasurePlan::beatCount(int voice) const
{
    return static_cast<int>(content->voices[static_cast<std::size_t>(voice)].beats.size());
}

const BeatPlan* MeasurePlan::find(int voice, int beat) const
{
    if (voice < 0 || voice > 1 || beat < 0 || beat >= beatCount(voice))
        return nullptr;
    return &beats[static_cast<std::size_t>(voiceStart[voice] + beat)];
}

MeasurePlan planMeasure(const Score& score, const ScoreTrack& track, int index, const LayoutOptions& options,
                        bool staff, bool tab)
{
    MeasurePlan plan;
    plan.header = &score.measures[static_cast<std::size_t>(index)];
    plan.content = &track.measures[static_cast<std::size_t>(index)];
    plan.index = index;
    if (options.markIrregular)
        for (const auto& voice : plan.content->voices)
        {
            const auto fill = measureFill(voice, *plan.header);
            plan.irregular = plan.irregular || fill == MeasureFill::underfull || fill == MeasureFill::overfull;
        }
    Planner(track, plan, staff, tab).run();
    return plan;
}

} // namespace toanjam
