#include "scoreview/TabEngraver.h"

#include <algorithm>

#include "scoreview/MusicFont.h"
#include "scoreview/ScoreStyle.h"
#include "scoreview/StemEngraver.h"

namespace toanjam
{

namespace
{
constexpr float kDigitHalf = 0.58f; // half the height of a fret number

class TabEngraver
{
public:
    TabEngraver(const SystemSpan& span, StaffCanvas& out)
        : span_(span), plan_(span.plan), out_(out), gaps_(static_cast<std::size_t>(span.plan.strings))
    {
    }

    void run()
    {
        for (int m = span_.first; m <= span_.last; ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            for (const auto& beat : measure.beats)
                if (!beat.hidden)
                    drawBeat(measure, beat);
            if (!plan_.staff && plan_.options.rhythm)
                drawRhythm(measure);
        }
        for (const auto& link : plan_.links)
            if (link.kind == NoteLink::Kind::slide && crosses(link.from, link.to))
                drawSlide(link);
        for (const auto& slur : plan_.slurs)
            if (crosses(slur.from, slur.to))
                drawSlur(slur);
        drawStrings();
    }

private:
    bool crosses(const NoteAnchor& from, const NoteAnchor& to) const
    {
        return from.measure <= span_.last && to.measure >= span_.first;
    }
    bool here(const NoteAnchor& anchor) const { return anchor.measure >= span_.first && anchor.measure <= span_.last; }

    float y(const ScoreNote& note) const
    {
        return plan_.stringY(juce::jlimit(0, plan_.strings - 1, note.stringIndex));
    }

    // Writes on a string line and leaves a gap in the line for it.
    void number(const juce::String& text, float left, float stringY, const TextStyle& style, Ink ink, Role role)
    {
        const auto width = textWidth(text, style);
        out_.text(text, left, stringY + style.size * 0.36f, style, ink, role);
        const auto row = static_cast<std::size_t>(juce::roundToInt(stringY / ScoreLayout::kTabSpacing));
        gaps_[row].push_back({ left - 0.16f, left + width + 0.16f });
    }

    void drawBeat(const MeasurePlan& measure, const BeatPlan& beat)
    {
        const auto centre = measure.xOf(beat) + beat.headWidth * 0.5f;
        const auto ink = plan_.inkFor(measure, beat.voice, Ink::fret);
        const auto& notes = beat.beat->notes;
        for (std::size_t n = 0; n < notes.size(); ++n)
        {
            const auto& note = notes[n];
            const auto& label = beat.frets[n];
            const auto left = centre - label.width * 0.5f;
            number(label.text, left, y(note), style::kFret, ink, Role::fret);

            if (note.grace)
            {
                const auto text = note.grace->dead ? juce::String("X") : juce::String(note.grace->fret);
                const auto graceLeft = measure.xOf(beat) + beat.graceHeadDx;
                const auto width = textWidth(text, style::kGraceFret);
                number(text, graceLeft, y(note), style::kGraceFret, ink, Role::fret);
                if (note.grace->slide != SlideType::none)
                    slideLine(graceLeft + width + 0.12f, left - 0.12f, y(note), note.fret >= note.grace->fret, ink);
                if (note.grace->hammer || note.grace->slide == SlideType::legato)
                    out_.arc({ graceLeft + width * 0.5f, y(note) - 0.6f }, { centre, y(note) - 0.75f }, -0.35f, ink, Role::slur);
            }
            if (label.trill.isNotEmpty())
                number(label.trill, left + label.width + 0.25f, y(note), style::kGraceFret,
                       ink, Role::fret);
            drawOpenSlide(note, left, left + label.width, ink);
        }
        if (beat.beat->stroke == Stroke::down || beat.beat->stroke == Stroke::up)
            drawBrush(measure, beat, ink);
    }

    void slideLine(float left, float right, float middle, bool rising, Ink ink)
    {
        const auto lean = rising ? 0.42f : -0.42f;
        out_.line({ left, middle + lean }, { right, middle - lean }, 0.13f, ink, Role::slide);
    }

    // Slides that start or end nowhere in particular.
    void drawOpenSlide(const ScoreNote& note, float left, float right, Ink ink)
    {
        constexpr auto length = 1.0f;
        switch (note.slide)
        {
            case SlideType::intoFromBelow: slideLine(left - length - 0.1f, left - 0.12f, y(note), true, ink); break;
            case SlideType::intoFromAbove: slideLine(left - length - 0.1f, left - 0.12f, y(note), false, ink); break;
            case SlideType::outDown: slideLine(right + 0.12f, right + length + 0.1f, y(note), false, ink); break;
            case SlideType::outUp: slideLine(right + 0.12f, right + length + 0.1f, y(note), true, ink); break;
            case SlideType::none:
            case SlideType::shift:
            case SlideType::legato: break;
        }
    }

    float labelEdge(const NoteAnchor& anchor, bool right) const
    {
        const auto& beat = plan_.beat(anchor);
        const auto half = beat.frets[static_cast<std::size_t>(anchor.note)].width * 0.5f;
        return plan_.x(anchor) + beat.headWidth * 0.5f + (right ? half : -half);
    }

    void drawSlide(const NoteLink& link)
    {
        const auto& from = plan_.note(link.from);
        const auto& to = plan_.note(link.to);
        const auto left = here(link.from) ? labelEdge(link.from, true) + 0.2f : span_.contentLeft - 0.5f;
        const auto right = here(link.to) ? labelEdge(link.to, false) - 0.2f : span_.right - 0.3f;
        if (right - left > 0.3f)
            slideLine(left, right, y(from), to.fret >= from.fret, inkOf(link.from));
    }

    void drawSlur(const SlurRun& slur)
    {
        // Legato onto another string has no line to follow here; the notation shows it.
        if (plan_.note(slur.from).stringIndex != plan_.note(slur.to).stringIndex)
            return;
        const auto middle = [&](const NoteAnchor& anchor)
        {
            return juce::Point<float>((labelEdge(anchor, false) + labelEdge(anchor, true)) * 0.5f,
                                      y(plan_.note(anchor)) - kDigitHalf - 0.12f);
        };
        auto from = here(slur.from) ? middle(slur.from) : juce::Point<float>();
        auto to = here(slur.to) ? middle(slur.to) : juce::Point<float>();
        if (!here(slur.from))
            from = { span_.contentLeft - 0.5f, to.y };
        if (!here(slur.to))
            to = { span_.right - 0.3f, from.y };
        out_.arc(from, to, -juce::jmin(0.95f, 0.4f + (to.x - from.x) * 0.03f), inkOf(slur.from), Role::slur);
    }

    Ink inkOf(const NoteAnchor& anchor) const
    {
        return plan_.inkFor(plan_.measures[static_cast<std::size_t>(anchor.measure)], anchor.voice);
    }

    // Arrow along the chord in the order the strings are struck.
    void drawBrush(const MeasurePlan& measure, const BeatPlan& beat, Ink ink)
    {
        if (beat.beat->notes.empty())
            return;
        auto top = out_.height(), bottom = 0.0f, left = measure.xOf(beat) + beat.headWidth * 0.5f;
        for (std::size_t n = 0; n < beat.frets.size(); ++n)
        {
            top = juce::jmin(top, y(beat.beat->notes[n]));
            bottom = juce::jmax(bottom, y(beat.beat->notes[n]));
            left = juce::jmin(left, measure.xOf(beat) + (beat.headWidth - beat.frets[n].width) * 0.5f);
        }
        const auto x = (beat.hasGrace() ? measure.xOf(beat) + beat.graceHeadDx : left) - 0.55f;
        const auto upward = beat.beat->stroke == Stroke::down; // low string first, and low is at the bottom
        const auto tip = upward ? top - 0.7f : bottom + 0.7f;
        const auto tail = upward ? bottom + 0.5f : top - 0.5f;
        const auto back = upward ? 0.75f : -0.75f;
        juce::Path arrow;
        arrow.addTriangle(x, tip, x - 0.36f, tip + back, x + 0.36f, tip + back);
        arrow.addRectangle(juce::Rectangle<float>({ x - 0.08f, tail }, { x + 0.08f, tip + back * 0.8f }));
        out_.path(std::move(arrow), ink, Role::stroke);
    }

    void drawRhythm(const MeasurePlan& measure)
    {
        if (measure.beats.empty())
        {
            const auto width = musicGlyph(glyphs::restWhole).bounds.getWidth();
            out_.glyph(glyphs::restWhole, (measure.contentX + measure.endX - width) * 0.5f,
                       restLine(out_.height() * 0.5f, 1), Ink::dimmed, Role::rest);
            return;
        }

        std::vector<Stem> stems(measure.beats.size());
        for (std::size_t i = 0; i < measure.beats.size(); ++i)
        {
            const auto& beat = measure.beats[i];
            if (beat.hidden)
                continue;
            const auto& duration = beat.beat->duration;
            const auto up = measure.polyphonic && beat.voice == 0;
            const auto ink = plan_.inkFor(measure, beat.voice);
            const auto centre = measure.xOf(beat) + beat.headWidth * 0.5f;
            if (beat.beat->isRest())
            {
                drawRest(measure, beat, ink);
                continue;
            }
            if (duration.denominator == 1)
                continue;

            auto& stem = stems[i];
            stem.beat = &beat;
            stem.up = up;
            stem.x = centre;
            const auto edge = up ? 0.0f : out_.height();
            const auto away = up ? -1.0f : 1.0f;
            // A half note shows as a short stem standing clear of the staff.
            stem.start = edge + away * (duration.denominator == 2 ? 2.1f : 0.95f);
            stem.end = edge + away * 3.3f;
            for (int d = 0; d < duration.dots; ++d)
                out_.glyph(glyphs::augmentationDot, centre + 0.45f + 0.6f * static_cast<float>(d),
                           edge + away * (beat.beam >= 0 || duration.denominator < 8 ? 1.5f : 0.9f), ink, Role::dot);
        }
        drawStems(plan_, measure, std::move(stems), false, out_);
    }

    // Whole and half rests hang from and sit on a string line.
    static float restLine(float middle, int denominator)
    {
        if (denominator > 2)
            return middle;
        return std::floor(middle / ScoreLayout::kTabSpacing) * ScoreLayout::kTabSpacing;
    }

    void drawRest(const MeasurePlan& measure, const BeatPlan& beat, Ink ink)
    {
        auto index = 0;
        for (auto d = beat.beat->duration.denominator; d > 1; d /= 2)
            ++index;
        const auto code = glyphs::restWhole + static_cast<char32_t>(juce::jmin(6, index));
        const auto& bounds = musicGlyph(code).bounds;
        auto middle = out_.height() * 0.5f;
        if (measure.polyphonic)
            middle += (beat.voice == 0 ? -0.25f : 0.25f) * out_.height();
        const auto alone = measure.beatCount(beat.voice) == 1 && beat.beat->duration.denominator == 1;
        const auto x = alone ? (measure.contentX + measure.endX - bounds.getWidth()) * 0.5f : measure.xOf(beat);
        out_.glyph(code, x, restLine(middle, beat.beat->duration.denominator), ink, Role::rest);
        for (int d = 0; d < beat.beat->duration.dots; ++d)
            out_.glyph(glyphs::augmentationDot, x + bounds.getRight() + 0.35f + 0.65f * static_cast<float>(d),
                       middle - 0.5f, ink, Role::dot);
    }

    void drawStrings()
    {
        for (std::size_t row = 0; row < gaps_.size(); ++row)
        {
            auto& gaps = gaps_[row];
            std::sort(gaps.begin(), gaps.end(), [](const Gap& a, const Gap& b) { return a.left < b.left; });
            const auto lineY = static_cast<float>(row) * ScoreLayout::kTabSpacing - style::kStaffLine * 0.5f;
            auto x = 0.0f;
            const auto segment = [&](float to)
            {
                if (to - x > 0.05f)
                    out_.items.push_back({ DrawItem::Box {}, {}, { x, lineY, to - x, style::kStaffLine },
                                           Ink::tabLine, Role::tabLine });
            };
            for (const auto& gap : gaps)
            {
                segment(gap.left);
                x = juce::jmax(x, gap.right);
            }
            segment(span_.linesRight);
        }
    }

    struct Gap
    {
        float left, right;
    };

    const SystemSpan& span_;
    const TrackPlan& plan_;
    StaffCanvas& out_;
    std::vector<std::vector<Gap>> gaps_; // per string row, where the line gives way to a number
};
} // namespace

void engraveTab(const SystemSpan& span, StaffCanvas& out)
{
    TabEngraver(span, out).run();
}

} // namespace toanjam
