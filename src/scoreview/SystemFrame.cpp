#include "scoreview/SystemFrame.h"

#include <array>

#include "scoreview/MusicFont.h"
#include "scoreview/ScoreStyle.h"

namespace toanjam
{

namespace
{
float advance(char32_t code, float scale = 1.0f)
{
    return musicGlyph(code).bounds.getRight() * scale;
}

const MeasureHeader* previousHeader(const TrackPlan& plan, int measure)
{
    return measure > 0 ? plan.measures[static_cast<std::size_t>(measure - 1)].header : nullptr;
}

bool keyChanges(const TrackPlan& plan, int measure)
{
    const auto* previous = previousHeader(plan, measure);
    return previous != nullptr && !plan.track.percussion
        && previous->keySignature != plan.measures[static_cast<std::size_t>(measure)].fifths();
}

bool timeChanges(const TrackPlan& plan, int measure)
{
    const auto* previous = previousHeader(plan, measure);
    const auto& header = *plan.measures[static_cast<std::size_t>(measure)].header;
    return previous == nullptr || previous->numerator != header.numerator
        || previous->denominator != header.denominator;
}

float drawClef(const TrackPlan& plan, Clef clef, float x, float scale, StaffPair out)
{
    auto code = glyphs::gClef;
    auto line = 3.0f;
    if (plan.track.percussion || clef == Clef::percussion)
        code = glyphs::percussionClef, line = 2.0f;
    else if (clef == Clef::bass)
        code = glyphs::fClef, line = 1.0f;
    else if (clef == Clef::alto)
        code = glyphs::cClef, line = 2.0f;
    else if (clef == Clef::tenor)
        code = glyphs::cClef, line = 1.0f;

    if (out.staff != nullptr)
        out.staff->glyph(code, x, line, Ink::note, Role::clef, scale);
    return plan.staff ? advance(code, scale) : 0.0f;
}

float drawTabClef(const TrackPlan& plan, float x, StaffPair out)
{
    if (!plan.tab)
        return 0.0f;
    // The symbol is drawn for six strings 1.5 spaces apart; fit it to the staff at hand.
    const auto code = plan.strings >= 6 ? glyphs::tabClefSixString : glyphs::tabClefFourString;
    const auto& shape = musicGlyph(code).bounds;
    const auto scale = juce::jlimit(0.6f, 1.25f, (plan.tabHeight() - 0.6f) / shape.getHeight());
    if (out.tab != nullptr)
        out.tab->glyph(code, x, plan.tabHeight() * 0.5f - shape.getCentreY() * scale, Ink::note, Role::clef, scale);
    return advance(code, scale);
}

float drawKey(const TrackPlan& plan, Clef clef, int fifths, int cancelled, float x, StaffPair out)
{
    if (!plan.staff || plan.track.percussion || (fifths == 0 && cancelled == 0))
        return 0.0f;

    constexpr std::array<int, 7> sharps { 8, 5, 9, 6, 3, 7, 4 };
    constexpr std::array<int, 7> tenorSharps { 2, 6, 3, 7, 4, 8, 5 };
    constexpr std::array<int, 7> flats { 4, 7, 3, 6, 2, 5, 1 };
    const auto shown = fifths != 0 ? fifths : cancelled;
    const auto code = fifths == 0 ? glyphs::accidentalNatural
                    : fifths > 0  ? glyphs::accidentalSharp : glyphs::accidentalFlat;
    const auto shift = clef == Clef::bass ? -2 : clef == Clef::alto ? -1 : clef == Clef::tenor ? 1 : 0;
    const auto start = x;
    for (int i = 0; i < juce::jmin(7, std::abs(shown)); ++i)
    {
        const auto at = static_cast<std::size_t>(i);
        const auto step = shown < 0 ? flats[at] + shift : clef == Clef::tenor ? tenorSharps[at] : sharps[at] + shift;
        if (out.staff != nullptr)
            out.staff->glyph(code, x, 4.0f - static_cast<float>(step) * 0.5f, Ink::note, Role::keySignature);
        x += advance(code) + 0.05f;
    }
    return x - start;
}

float numberWidth(int value, float scale)
{
    auto width = 0.0f;
    for (const auto digit : juce::String(value))
        width += advance(glyphs::timeSigZero + static_cast<char32_t>(digit - '0'), scale) + 0.04f;
    return width;
}

void drawNumber(int value, float centre, float y, float scale, StaffCanvas& out)
{
    auto x = centre - numberWidth(value, scale) * 0.5f;
    for (const auto digit : juce::String(value))
    {
        const auto code = glyphs::timeSigZero + static_cast<char32_t>(digit - '0');
        out.glyph(code, x, y, Ink::note, Role::timeSignature, scale);
        x += advance(code, scale) + 0.04f;
    }
}

float drawTime(const TrackPlan& plan, const MeasureHeader& header, float x, StaffPair out)
{
    // The tab repeats the signature only when it stands alone.
    const auto scale = plan.staff ? 1.0f : juce::jlimit(1.0f, 1.4f, plan.tabHeight() / 5.5f);
    auto* canvas = plan.staff ? out.staff : out.tab;
    const auto width = juce::jmax(numberWidth(header.numerator, scale), numberWidth(header.denominator, scale));
    if (canvas != nullptr)
    {
        const auto middle = canvas->height() * 0.5f;
        drawNumber(header.numerator, x + width * 0.5f, middle - scale, scale, *canvas);
        drawNumber(header.denominator, x + width * 0.5f, middle + scale, scale, *canvas);
    }
    return width;
}
} // namespace

float drawOpening(const TrackPlan& plan, int measure, bool systemStart, float x, StaffPair out)
{
    const auto& current = plan.measures[static_cast<std::size_t>(measure)];
    const auto clef = current.content->clef;
    const auto start = x;

    if (systemStart)
    {
        x += 0.7f;
        x += juce::jmax(drawClef(plan, clef, x, 1.0f, out), drawTabClef(plan, x, out)) + 0.8f;
        if (const auto width = drawKey(plan, clef, current.fifths(), 0, x, out); width > 0.0f)
            x += width + 0.8f;
    }
    else
    {
        if (current.header->repeatOpen)
            x += 1.7f;
        if (clef != plan.measures[static_cast<std::size_t>(measure - 1)].content->clef && !plan.track.percussion)
            if (const auto width = drawClef(plan, clef, x + 0.6f, 0.75f, out); width > 0.0f)
                x += width + 1.1f;
        if (keyChanges(plan, measure))
            if (const auto width = drawKey(plan, clef, current.fifths(), previousHeader(plan, measure)->keySignature,
                                           x + 0.6f, out); width > 0.0f)
                x += width + 1.1f;
    }
    if (timeChanges(plan, measure))
        x += drawTime(plan, *current.header, systemStart ? x : x + 0.6f, out) + (systemStart ? 0.6f : 1.2f);
    if (systemStart && current.header->repeatOpen)
        x += 1.7f;
    return x + (x > start ? 0.5f : 1.0f);
}

float closingWidth(const TrackPlan& plan, int measure)
{
    if (plan.measures[static_cast<std::size_t>(measure)].header->repeatCloseCount > 0)
        return 1.5f;
    return measure + 1 == static_cast<int>(plan.measures.size()) ? 0.9f : 0.0f;
}

float drawCourtesy(const TrackPlan& plan, int nextMeasure, float x, StaffPair out)
{
    if (nextMeasure >= static_cast<int>(plan.measures.size()))
        return 0.0f;
    const auto start = x;
    const auto& next = plan.measures[static_cast<std::size_t>(nextMeasure)];
    if (keyChanges(plan, nextMeasure))
        if (const auto width = drawKey(plan, next.content->clef, next.fifths(),
                                       previousHeader(plan, nextMeasure)->keySignature, x + 0.6f, out); width > 0.0f)
            x += width + 0.6f;
    if (timeChanges(plan, nextMeasure))
        x += drawTime(plan, *next.header, x + 0.6f, out) + 0.6f;
    return x > start ? x - start + 0.4f : 0.0f;
}

void drawBarLines(const SystemSpan& span, StaffCanvas& out)
{
    const auto height = out.height();
    // Bar lines cover the outer staff lines exactly.
    const auto top = -style::kStaffLine * 0.5f;
    const auto length = height + style::kStaffLine;
    const auto bar = [&](float left, float width)
    {
        out.box({ left, top, width, length }, Ink::barLine, Role::barLine);
    };
    const auto dots = [&](float x)
    {
        const auto gap = height > 4.0f ? ScoreLayout::kTabSpacing : 1.0f;
        for (const auto y : { (height - gap) * 0.5f, (height + gap) * 0.5f })
            out.glyph(glyphs::augmentationDot, x, y, Ink::barLine, Role::repeat);
    };

    const auto count = static_cast<int>(span.plan.measures.size());
    for (int m = span.first; m <= span.last; ++m)
    {
        const auto& measure = span.plan.measures[static_cast<std::size_t>(m)];
        const auto end = measure.endX;
        const auto closes = measure.header->repeatCloseCount > 0;
        const auto opensNext = m < span.last
                            && span.plan.measures[static_cast<std::size_t>(m + 1)].header->repeatOpen;

        if (measure.header->repeatOpen)
        {
            // Mid-system the sign replaces the bar line; at the start it follows the signatures.
            const auto x = m == span.first ? span.contentLeft - 2.2f : measure.x;
            const auto sharesBar = m > span.first
                && span.plan.measures[static_cast<std::size_t>(m - 1)].header->repeatCloseCount > 0;
            if (!sharesBar)
                bar(x, style::kThickBar);
            bar(x + style::kThickBar + 0.3f, style::kThinBar);
            dots(x + style::kThickBar + 0.3f + style::kThinBar + 0.22f);
        }

        if (closes)
        {
            bar(end - style::kThickBar, style::kThickBar);
            bar(end - style::kThickBar - 0.3f - style::kThinBar, style::kThinBar);
            dots(end - style::kThickBar - 0.3f - style::kThinBar - 0.22f - 0.4f);
        }
        else if (m + 1 == count)
        {
            bar(end - style::kThickBar, style::kThickBar);
            bar(end - style::kThickBar - 0.3f - style::kThinBar, style::kThinBar);
        }
        else if (!opensNext)
        {
            bar(end - style::kThinBar, style::kThinBar);
        }
    }
}

} // namespace toanjam
