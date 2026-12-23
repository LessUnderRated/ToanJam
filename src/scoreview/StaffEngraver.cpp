#include "scoreview/StaffEngraver.h"

#include <algorithm>

#include "scoreview/MusicFont.h"
#include "scoreview/ScoreStyle.h"
#include "scoreview/StemEngraver.h"

namespace toanjam
{

namespace
{
constexpr float kStemLength = 3.5f;

char32_t restGlyph(const Duration& duration)
{
    auto index = 0;
    for (auto d = duration.denominator; d > 1; d /= 2)
        ++index;
    return glyphs::restWhole + static_cast<char32_t>(juce::jmin(6, index));
}

class StaffEngraver
{
public:
    StaffEngraver(const SystemSpan& span, StaffCanvas& out) : span_(span), plan_(span.plan), out_(out) {}

    void run()
    {
        for (int m = span_.first; m <= span_.last; ++m)
            drawMeasure(plan_.measures[static_cast<std::size_t>(m)]);
        for (const auto& link : plan_.links)
            if (crosses(link.from, link.to))
                link.kind == NoteLink::Kind::tie ? drawTie(link) : drawSlide(link);
        for (const auto& slur : plan_.slurs)
            if (crosses(slur.from, slur.to))
                drawSlur(slur);
    }

private:
    bool crosses(const NoteAnchor& from, const NoteAnchor& to) const
    {
        return from.measure <= span_.last && to.measure >= span_.first;
    }
    bool here(const NoteAnchor& anchor) const { return anchor.measure >= span_.first && anchor.measure <= span_.last; }

    void drawMeasure(const MeasurePlan& measure)
    {
        if (measure.beats.empty())
        {
            const auto width = musicGlyph(glyphs::restWhole).bounds.getWidth();
            out_.glyph(glyphs::restWhole, (measure.contentX + measure.endX - width) * 0.5f, 1.0f, Ink::dimmed, Role::rest);
            return;
        }

        std::vector<Stem> stems(measure.beats.size());
        for (std::size_t i = 0; i < measure.beats.size(); ++i)
            if (!measure.beats[i].beat->isRest())
            {
                drawHeads(measure, measure.beats[i]);
                stems[i] = stemFor(measure, measure.beats[i]);
            }
        drawStems(plan_, measure, stems, !plan_.track.percussion, out_);
        for (const auto& beat : measure.beats)
            if (!beat.beat->isRest())
                drawArticulations(measure, beat);
        // Rests go last so that in two voices they can keep clear of the notes.
        for (const auto& beat : measure.beats)
            if (beat.beat->isRest() && !beat.hidden)
                drawRest(measure, beat);
    }

    void drawHeads(const MeasurePlan& measure, const BeatPlan& beat)
    {
        const auto x = measure.xOf(beat);
        const auto ink = plan_.inkFor(measure, beat.voice);
        const auto& notes = beat.beat->notes;

        for (const auto& head : beat.heads)
        {
            const auto& note = notes[static_cast<std::size_t>(head.note)];
            const auto left = x + head.dx;
            out_.glyph(head.glyph, left, head.y(), ink, Role::head);
            if (head.accidental != 0)
                out_.glyph(head.accidental, x + head.accidentalDx, head.y(), ink, Role::accidental);
            if (hasTechnique(note.techniques, Technique::ghostNote))
            {
                out_.glyph(glyphs::headParenLeft, left - 0.42f, head.y(), ink, Role::head);
                out_.glyph(glyphs::headParenRight, left + beat.headWidth + 0.13f, head.y(), ink, Role::head);
            }
            if (head.openMark)
                out_.glyph(glyphs::openMark, left + beat.headWidth * 0.5f, head.y() - 1.1f, ink, Role::articulation);
            if (note.grace)
                drawGrace(measure, beat, head, *note.grace);
        }

        drawLedgers(beat, x, ink);
        if (beat.beat->duration.dots > 0)
            drawDots(beat, x, ink);
    }

    void drawLedgers(const BeatPlan& beat, float x, Ink ink)
    {
        // Each line is as wide as the heads it carries, displaced ones included.
        const auto draw = [&](int line, auto carries)
        {
            juce::Range<float> covered;
            for (const auto& head : beat.heads)
                if (carries(head.staffStep))
                {
                    const auto width = juce::Range<float>::withStartAndLength(head.dx, beat.headWidth);
                    covered = covered.isEmpty() ? width : covered.getUnionWith(width);
                }
            out_.box({ x + covered.getStart() - style::kLedgerExtension,
                       4.0f - static_cast<float>(line) * 0.5f - style::kLedger * 0.5f,
                       covered.getLength() + style::kLedgerExtension * 2.0f, style::kLedger }, ink, Role::ledger);
        };
        for (int line = 10; line <= beat.heads.back().staffStep; line += 2)
            draw(line, [&](int step) { return step >= line; });
        for (int line = -2; line >= beat.heads.front().staffStep; line -= 2)
            draw(line, [&](int step) { return step <= line; });
    }

    void drawDots(const BeatPlan& beat, float x, Ink ink)
    {
        std::vector<int> taken;
        for (auto it = beat.heads.rbegin(); it != beat.heads.rend(); ++it)
        {
            // Dots sit in spaces; one that belongs on a line moves up, or down in the lower voice.
            auto step = it->staffStep;
            if (step % 2 == 0)
                step += measureIsLower(beat) ? -1 : 1;
            while (std::find(taken.begin(), taken.end(), step) != taken.end())
                step -= 2;
            taken.push_back(step);
            for (int d = 0; d < beat.beat->duration.dots; ++d)
                out_.glyph(glyphs::augmentationDot, x + beat.dotsDx + 0.65f * static_cast<float>(d),
                           4.0f - static_cast<float>(step) * 0.5f, ink, Role::dot);
        }
    }

    static bool measureIsLower(const BeatPlan& beat) { return beat.voice == 1 && !beat.stemUp; }

    Stem stemFor(const MeasurePlan& measure, const BeatPlan& beat) const
    {
        if (beat.beat->duration.denominator < 2)
            return {};

        Stem stem;
        stem.beat = &beat;
        stem.up = beat.stemUp;
        const auto near = beat.stemUp ? beat.heads.back().y() : beat.heads.front().y();
        const auto far = beat.stemUp ? beat.heads.front().y() : beat.heads.back().y();
        const auto& outer = beat.stemUp ? beat.heads.front() : beat.heads.back();
        const auto crossed = outer.glyph == glyphs::headXBlack || outer.glyph == glyphs::headXHalf;
        const auto anchor = crossed ? 0.44f : outer.glyph == glyphs::headDiamondBlack
                                                   || outer.glyph == glyphs::headDiamondHalf ? 0.0f : 0.168f;
        // Percussion and diamond heads are a little narrower than the round one.
        const auto width = musicGlyph(outer.glyph).bounds.getRight();
        stem.x = measure.xOf(beat) + (beat.stemUp ? width - style::kStem * 0.5f : style::kStem * 0.5f);
        stem.start = far + (beat.stemUp ? -anchor : anchor);

        const auto flags = beamCount(beat.beat->duration);
        const auto length = kStemLength + (beat.beam < 0 && flags > 2 ? 0.6f * static_cast<float>(flags - 2) : 0.0f);
        // Stems of notes far off the staff reach back to its middle line.
        stem.end = beat.stemUp ? juce::jmin(near - length, 2.0f) : juce::jmax(near + length, 2.0f);
        return stem;
    }

    void drawRest(const MeasurePlan& measure, const BeatPlan& beat)
    {
        const auto& duration = beat.beat->duration;
        const auto code = restGlyph(duration);
        const auto bounds = musicGlyph(code).bounds;
        const auto ink = plan_.inkFor(measure, beat.voice);
        auto x = measure.xOf(beat);
        // The only rest in a voice stands in the middle of the measure.
        const auto alone = measure.beatCount(beat.voice) == 1 && duration.denominator == 1;
        if (alone)
            x = (measure.contentX + measure.endX - bounds.getWidth()) * 0.5f;

        auto y = duration.denominator == 1 ? 1.0f : 2.0f;
        if (measure.polyphonic)
        {
            const auto step = beat.voice == 0 ? -1.0f : 1.0f;
            y += step;
            for (int tries = 0; tries < 12 && collides(measure, bounds.translated(x, y).expanded(0.1f, 0.2f)); ++tries)
                y += step;
        }
        out_.glyph(code, x, y, ink, Role::rest);
        // A rest off the staff needs a line to hang from or sit on.
        if (duration.denominator <= 2 && (y < 0.0f || y > 4.0f))
            out_.box({ x - 0.4f, y - style::kLedger * 0.5f, bounds.getWidth() + 0.8f, style::kLedger }, ink, Role::ledger);
        for (int d = 0; d < duration.dots; ++d)
            out_.glyph(glyphs::augmentationDot, x + bounds.getRight() + 0.35f + 0.65f * static_cast<float>(d),
                       y - 0.5f, ink, Role::dot);
    }

    bool collides(const MeasurePlan& measure, juce::Rectangle<float> area) const
    {
        for (auto it = out_.items.rbegin(); it != out_.items.rend(); ++it)
        {
            if (it->bounds.getRight() < measure.x)
                break; // items arrive measure by measure
            switch (it->role)
            {
                case Role::head:
                case Role::stem:
                case Role::beam:
                case Role::flag:
                case Role::dot:
                case Role::accidental:
                case Role::rest:
                    if (it->bounds.intersects(area))
                        return true;
                    break;
                default: break;
            }
        }
        return false;
    }

    void drawArticulations(const MeasurePlan& measure, const BeatPlan& beat)
    {
        auto all = 0u;
        for (const auto& note : beat.beat->notes)
            all |= note.techniques;
        // Marks sit by the heads, or outside the stems where two voices share the staff.
        const auto above = measure.polyphonic ? beat.voice == 0 : !beat.stemUp;
        const auto centre = measure.xOf(beat) + beat.headWidth * 0.5f;
        const auto ink = plan_.inkFor(measure, beat.voice);
        const auto half = beat.headWidth * 0.5f;

        const auto place = [&](char32_t code, bool insideStaff)
        {
            const auto& shape = musicGlyph(code).bounds;
            const auto reach = above ? out_.above.reach(centre - half, centre + half)
                                     : out_.below.reach(centre - half, centre + half);
            auto y = above ? reach - 0.3f - shape.getBottom() : reach + 0.3f - shape.getY();
            // Skylines start at the staff edge. A dot may also sit inside, centred in the next
            // free space beyond the outer head so that no line runs through it.
            const auto space = above ? std::floor(beat.heads.back().y() - 1.4f) + 0.5f
                                     : std::ceil(beat.heads.front().y() + 0.4f) + 0.5f;
            if (insideStaff && !measure.polyphonic && space > 0.0f && space < 4.0f)
                y = space - shape.getCentreY();
            out_.glyph(code, centre - shape.getCentreX(), y, ink, Role::articulation);
        };
        if ((all & static_cast<std::uint32_t>(Technique::staccato)) != 0)
            place(glyphs::staccato, true);
        if ((all & static_cast<std::uint32_t>(Technique::accent)) != 0)
            place(above ? glyphs::accentAbove : glyphs::accentBelow, false);
        if ((all & static_cast<std::uint32_t>(Technique::heavyAccent)) != 0)
        {
            const auto& shape = musicGlyph(glyphs::marcatoAbove).bounds;
            out_.glyph(glyphs::marcatoAbove, centre - shape.getCentreX(),
                       out_.above.reach(centre - half, centre + half) - 0.3f - shape.getBottom(), ink, Role::articulation);
        }
        // A whole note has no stem to carry its tremolo strokes.
        for (const auto& note : beat.beat->notes)
            if (note.tremoloPickingDenominator > 0 && beat.beat->duration.denominator == 1)
            {
                const auto strokes = note.tremoloPickingDenominator >= 32 ? 2u : note.tremoloPickingDenominator >= 16 ? 1u : 0u;
                out_.glyph(glyphs::tremoloOne + strokes, centre, beat.heads.back().y() - 1.9f, ink, Role::articulation);
                break;
            }
    }

    void drawGrace(const MeasurePlan& measure, const BeatPlan& beat, const HeadPlan& main, const GraceNote& grace)
    {
        const auto ink = plan_.inkFor(measure, beat.voice);
        const auto y = 4.0f - static_cast<float>(main.graceStep) * 0.5f;
        const auto x = measure.xOf(beat) + beat.graceHeadDx;
        if (main.graceAccidental != 0)
            out_.glyph(main.graceAccidental, measure.xOf(beat) + beat.graceDx + main.graceAccidentalDx, y, ink,
                       Role::accidental, style::kGraceScale);
        const auto headWidth = 1.18f * style::kGraceScale;
        out_.glyph(grace.dead ? glyphs::headXBlack : glyphs::headBlack, x, y, ink, Role::head, style::kGraceScale);
        for (int line = 10; line <= main.graceStep; line += 2)
            out_.box({ x - 0.2f, 4.0f - static_cast<float>(line) * 0.5f - 0.06f, headWidth + 0.4f, 0.12f }, ink, Role::ledger);
        for (int line = -2; line >= main.graceStep; line -= 2)
            out_.box({ x - 0.2f, 4.0f - static_cast<float>(line) * 0.5f - 0.06f, headWidth + 0.4f, 0.12f }, ink, Role::ledger);

        const auto stemX = x + headWidth - 0.05f;
        const auto top = y - 2.2f;
        out_.box({ stemX - 0.045f, top, 0.09f, y - 0.1f - top }, ink, Role::stem);
        out_.glyph(glyphs::flagEighthUp, stemX - 0.045f, top, ink, Role::flag, style::kGraceScale);
        if (!grace.onBeat)
            out_.line({ stemX - 0.45f, top + 1.35f }, { stemX + 0.75f, top + 0.45f }, 0.09f, ink, Role::stem);
        if (grace.hammer || grace.slide != SlideType::none)
            out_.arc({ x + headWidth * 0.5f, y + 0.55f }, { measure.xOf(beat) + main.dx + 0.35f, main.y() + 0.6f }, 0.5f,
                     ink, Role::slur);
    }

    // Side a curve bends to: away from the stem, or outwards in two voices.
    bool curvesDown(const NoteAnchor& anchor) const
    {
        const auto& beat = plan_.beat(anchor);
        if (plan_.measures[static_cast<std::size_t>(anchor.measure)].polyphonic)
            return anchor.voice == 1;
        return beat.stemUp;
    }

    void drawTie(const NoteLink& link)
    {
        const auto& from = plan_.head(link.from);
        const auto& to = plan_.head(link.to);
        const auto& source = plan_.beat(link.from);

        auto down = curvesDown(link.from);
        // In a chord the upper ties bend up and the lower ones down.
        if (source.heads.size() > 1)
        {
            auto index = std::size_t { 0 };
            while (source.heads[index].note != from.note)
                ++index;
            down = index * 2 + 1 < source.heads.size() || (index * 2 + 1 == source.heads.size() && down);
        }
        const auto offset = down ? 0.28f : -0.28f;
        // Ties of a chord run parallel, so all start clear of its widest part.
        auto startDx = from.dx, endDx = to.dx;
        for (const auto& head : source.heads)
            startDx = juce::jmax(startDx, head.dx);
        for (const auto& head : plan_.beat(link.to).heads)
            endDx = juce::jmin(endDx, head.dx);
        const auto left = here(link.from) ? plan_.x(link.from) + startDx + source.headWidth + 0.1f : span_.contentLeft - 0.5f;
        const auto right = here(link.to) ? plan_.x(link.to) + endDx - 0.1f : span_.right - 0.3f;
        const auto y = (here(link.from) ? from : to).y() + offset;
        const auto width = right - left;
        const auto height = juce::jlimit(0.3f, 1.0f, 0.25f + width * 0.06f);
        out_.arc({ left, y }, { right, y }, down ? height : -height,
                 plan_.inkFor(plan_.measures[static_cast<std::size_t>(link.from.measure)], link.from.voice), Role::tie);
    }

    void drawSlur(const SlurRun& slur)
    {
        const auto down = curvesDown(here(slur.from) ? slur.from : slur.to);
        const auto edge = [&](const NoteAnchor& anchor)
        {
            const auto& beat = plan_.beat(anchor);
            const auto y = down ? beat.heads.front().y() + 0.75f : beat.heads.back().y() - 0.75f;
            return juce::Point<float>(plan_.x(anchor) + beat.headWidth * 0.5f, y);
        };
        auto from = here(slur.from) ? edge(slur.from) : juce::Point<float>();
        auto to = here(slur.to) ? edge(slur.to) : juce::Point<float>();
        if (!here(slur.from))
            from = { span_.contentLeft - 0.5f, to.y };
        if (!here(slur.to))
            to = { span_.right - 0.3f, from.y };

        // Bulge past any head in between.
        auto extra = 0.0f;
        for (int m = juce::jmax(slur.from.measure, span_.first); m <= juce::jmin(slur.to.measure, span_.last); ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            for (const auto& beat : measure.beats)
            {
                const auto x = measure.xOf(beat) + beat.headWidth * 0.5f;
                if (beat.voice != slur.from.voice || beat.heads.empty() || x <= from.x + 0.1f || x >= to.x - 0.1f)
                    continue;
                const auto chord = from.y + (to.y - from.y) * (x - from.x) / (to.x - from.x);
                const auto head = down ? beat.heads.front().y() + 0.6f : beat.heads.back().y() - 0.6f;
                extra = juce::jmax(extra, down ? head - chord : chord - head);
            }
        }
        const auto height = juce::jmin(1.4f, 0.45f + (to.x - from.x) * 0.045f) + extra;
        out_.arc(from, to, down ? height : -height,
                 plan_.inkFor(plan_.measures[static_cast<std::size_t>(slur.from.measure)], slur.from.voice), Role::slur);
    }

    void drawSlide(const NoteLink& link)
    {
        const auto& from = plan_.head(link.from);
        const auto& to = plan_.head(link.to);
        auto left = here(link.from) ? plan_.x(link.from) + from.dx + plan_.beat(link.from).headWidth + 0.25f
                                    : span_.contentLeft - 0.5f;
        auto right = here(link.to) ? plan_.x(link.to) + to.dx - 0.25f : span_.right - 0.3f;
        if (here(link.to) && to.accidental != 0)
            right = plan_.x(link.to) + to.accidentalDx - 0.15f;
        if (right - left < 0.5f)
            return;
        const auto lean = plan_.note(link.to).fret >= plan_.note(link.from).fret ? 0.2f : -0.2f;
        out_.line({ left, here(link.from) ? from.y() + lean : to.y() + lean * 2.0f },
                  { right, here(link.to) ? to.y() - lean : from.y() - lean * 2.0f }, 0.13f,
                  plan_.inkFor(plan_.measures[static_cast<std::size_t>(link.from.measure)], link.from.voice), Role::slide);
    }

    const SystemSpan& span_;
    const TrackPlan& plan_;
    StaffCanvas& out_;
};
} // namespace

void engraveStaff(const SystemSpan& span, StaffCanvas& out)
{
    for (int line = 0; line < 5; ++line)
        out.items.push_back({ DrawItem::Box {}, {},
                              { 0.0f, static_cast<float>(line) - style::kStaffLine * 0.5f, span.linesRight, style::kStaffLine },
                              Ink::staffLine, Role::staffLine });
    StaffEngraver(span, out).run();
}

} // namespace toanjam
