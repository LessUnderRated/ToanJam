#include "scoreview/SystemBuilder.h"

#include <algorithm>

#include "scoreview/MarkEngraver.h"
#include "scoreview/ScoreStyle.h"
#include "scoreview/StaffEngraver.h"
#include "scoreview/SystemFrame.h"
#include "scoreview/TabEngraver.h"

namespace toanjam
{

namespace
{
constexpr float kStaffGap = 4.2f;      // between the staves when nothing needs more
constexpr float kStaffClearance = 0.9f; // between the marks of one and the marks of the other
constexpr float kLoosestLastLine = 1.25f;

struct LineLength
{
    float fixed = 0.0f;   // clefs, signatures, bar lines
    float minimum = 0.0f; // of the elastic part
    float ideal = 0.0f;
};

LineLength measureLength(const TrackPlan& plan, int m, bool systemStart)
{
    const auto& measure = plan.measures[static_cast<std::size_t>(m)];
    LineLength length;
    length.fixed = drawOpening(plan, m, systemStart, 0.0f, {}) + measure.columns.front().left + closingWidth(plan, m);
    for (const auto& column : measure.columns)
    {
        length.minimum += column.minimum;
        length.ideal += juce::jmax(column.minimum, column.ideal);
    }
    return length;
}

float stretched(const TrackPlan& plan, SystemRange range, float factor)
{
    auto total = 0.0f;
    for (int m = range.first; m <= range.last; ++m)
        for (const auto& column : plan.measures[static_cast<std::size_t>(m)].columns)
            total += juce::jmax(column.minimum, column.ideal * factor);
    return total;
}

// The factor that makes the springs of a line fill `room`.
float solveStretch(const TrackPlan& plan, SystemRange range, float room)
{
    auto low = 0.0f, high = 1.0f;
    while (stretched(plan, range, high) < room && high < 1000.0f)
        high *= 2.0f;
    for (int i = 0; i < 24; ++i)
    {
        const auto middle = (low + high) * 0.5f;
        (stretched(plan, range, middle) < room ? low : high) = middle;
    }
    return high;
}

void addSlots(const TrackPlan& plan, const MeasurePlan& measure, bool systemStart, const SystemLayout& system,
              MeasureSlot& slot)
{
    slot.index = measure.index;
    slot.x = measure.x;
    slot.width = measure.endX - measure.x;
    slot.ticks = measure.endTick;
    slot.irregular = measure.irregular;

    const auto start = systemStart ? measure.contentX - 0.8f : measure.x;
    const auto boundary = [&](std::size_t c)
    {
        const auto& column = measure.columns[c];
        return c == 0 ? start : juce::jmax(column.x - column.left - 0.45f, measure.columns[c - 1].x + 0.6f);
    };
    for (std::size_t c = 0; c < measure.columns.size(); ++c)
        slot.columns.push_back({ measure.columns[c].tick, boundary(c),
                                 c + 1 < measure.columns.size() ? boundary(c + 1) : measure.endX });

    for (int v = 0; v < 2; ++v)
    {
        auto& beats = slot.voices[v];
        const auto count = measure.beatCount(v);
        for (int i = 0; i < count; ++i)
        {
            const auto& beat = *measure.find(v, i);
            BeatSlot entry;
            entry.tick = beat.span.start;
            entry.x = measure.xOf(beat) + beat.headWidth * 0.5f;
            entry.left = i == 0 ? start : boundary(beat.column);
            if (i > 0)
                beats.back().right = entry.left;
            entry.right = measure.endX;
            if (plan.staff)
                for (const auto& head : beat.heads)
                    entry.heads.push_back({ beat.beat->notes[static_cast<std::size_t>(head.note)].stringIndex,
                                            system.staffY + head.y() });
            beats.push_back(std::move(entry));
        }

        BeatSlot append;
        append.left = append.right = measure.endX;
        append.x = measure.endX - 0.6f;
        const auto fill = measureFill(measure.content->voices[static_cast<std::size_t>(v)], *measure.header);
        if (count == 0)
        {
            append.x = measure.columns.front().x + 0.59f;
            append.left = start;
        }
        else
        {
            append.tick = measure.find(v, count - 1)->span.end();
            if (fill == MeasureFill::underfull)
            {
                append.x = beats.back().x + (measure.endX - beats.back().x) * 0.55f;
                append.left = juce::jmax(beats.back().x + 0.6f, append.x - 0.9f);
                beats.back().right = append.left;
            }
        }
        beats.push_back(std::move(append));
    }
}

void appendItems(StaffCanvas& canvas, float y, std::vector<DrawItem>& out)
{
    for (auto& item : canvas.items)
    {
        item.at.y += y;
        item.bounds.translate(0.0f, y);
        if (auto* path = std::get_if<juce::Path>(&item.shape))
            path->applyTransform(juce::AffineTransform::translation(0.0f, y));
        out.push_back(std::move(item));
    }
}
} // namespace

std::vector<SystemRange> breakIntoSystems(const TrackPlan& plan, float width)
{
    const auto count = static_cast<int>(plan.measures.size());
    if (count == 0)
        return {};
    if (width <= 0.0f)
        return { { 0, count - 1 } };

    std::vector<LineLength> inside(static_cast<std::size_t>(count));
    std::vector<float> courtesy(static_cast<std::size_t>(count) + 1);
    for (int m = 0; m < count; ++m)
    {
        inside[static_cast<std::size_t>(m)] = measureLength(plan, m, m == 0);
        courtesy[static_cast<std::size_t>(m)] = m > 0 ? drawCourtesy(plan, m, 0.0f, {}) : 0.0f;
    }

    // best[i] = cheapest way to set measures i .. end; badness grows with the distance from
    // natural spacing, and squeezing reads worse than stretching.
    std::vector<double> best(static_cast<std::size_t>(count) + 1, 0.0);
    std::vector<int> lastOf(static_cast<std::size_t>(count));
    for (int first = count - 1; first >= 0; --first)
    {
        auto line = measureLength(plan, first, true);
        auto& cost = best[static_cast<std::size_t>(first)];
        cost = 1.0e30;
        for (int last = first; last < count; ++last)
        {
            if (last > first)
            {
                const auto& next = inside[static_cast<std::size_t>(last)];
                line.fixed += next.fixed;
                line.minimum += next.minimum;
                line.ideal += next.ideal;
            }
            const auto room = width - line.fixed - courtesy[static_cast<std::size_t>(last) + 1];
            if (last > first && line.minimum > room)
                break;
            const auto ratio = static_cast<double>(juce::jmax(1.0f, room) / line.ideal);
            auto badness = ratio >= 1.0 ? (ratio - 1.0) * (ratio - 1.0) : 4.0 * (1.0 / ratio - 1.0) * (1.0 / ratio - 1.0);
            if (last == count - 1 && ratio > 1.0)
                badness *= 0.05; // the last line may end early
            const auto total = badness + best[static_cast<std::size_t>(last) + 1];
            if (total < cost)
            {
                cost = total;
                lastOf[static_cast<std::size_t>(first)] = last;
            }
        }
    }

    std::vector<SystemRange> systems;
    for (int first = 0; first < count; first = systems.back().last + 1)
        systems.push_back({ first, lastOf[static_cast<std::size_t>(first)] });
    return systems;
}

SystemLayout buildSystem(TrackPlan& plan, SystemRange range, float width)
{
    auto fixed = 0.0f;
    for (int m = range.first; m <= range.last; ++m)
        fixed += measureLength(plan, m, m == range.first).fixed;
    const auto isLast = range.last + 1 == static_cast<int>(plan.measures.size());
    const auto courtesy = isLast ? 0.0f : drawCourtesy(plan, range.last + 1, 0.0f, {});

    auto factor = width > 0.0f ? solveStretch(plan, range, width - fixed - courtesy) : 1.0f;
    if (isLast && factor > kLoosestLastLine)
        factor = 1.0f;

    auto x = 0.0f;
    SystemSpan span { plan, range.first, range.last };
    for (int m = range.first; m <= range.last; ++m)
    {
        auto& measure = plan.measures[static_cast<std::size_t>(m)];
        measure.x = x;
        measure.contentX = drawOpening(plan, m, m == range.first, x, {});
        if (m == range.first)
            span.contentLeft = measure.contentX;
        x = measure.contentX + measure.columns.front().left;
        for (auto& column : measure.columns)
        {
            column.x = x;
            x += juce::jmax(column.minimum, column.ideal * factor);
        }
        measure.endX = x += closingWidth(plan, m);
    }
    span.right = x;
    span.linesRight = x + courtesy;

    StaffCanvas staff(span.linesRight + 1.0f, 4.0f);
    StaffCanvas tab(span.linesRight + 1.0f, plan.tabHeight());
    const StaffPair pair { plan.staff ? &staff : nullptr, plan.tab ? &tab : nullptr };
    for (int m = range.first; m <= range.last; ++m)
        drawOpening(plan, m, m == range.first, plan.measures[static_cast<std::size_t>(m)].x, pair);
    if (courtesy > 0.0f)
        drawCourtesy(plan, range.last + 1, span.right, pair);
    if (plan.staff)
    {
        drawBarLines(span, staff);
        engraveStaff(span, staff);
    }
    if (plan.tab)
    {
        drawBarLines(span, tab);
        engraveTab(span, tab);
    }
    engraveMarks(span, pair.staff, pair.tab);

    SystemLayout system;
    system.width = span.linesRight;
    const auto& top = plan.staff ? staff : tab;
    const auto& bottom = plan.tab ? tab : staff;
    const auto topY = -top.above.reach(0.0f, span.linesRight);
    system.staffY = plan.staff ? topY : 0.0f;
    system.tabY = topY;
    if (plan.staff && plan.tab)
        system.tabY = topY + juce::jmax(4.0f + kStaffGap, Skyline::separation(staff.below, tab.above) + kStaffClearance);
    system.height = (plan.tab ? system.tabY : system.staffY) + bottom.below.reach(0.0f, span.linesRight);

    if (plan.staff)
        appendItems(staff, system.staffY, system.items);
    if (plan.tab)
        appendItems(tab, system.tabY, system.items);
    // One line down the left edge ties the staves of a system together.
    const auto edgeTop = topY - style::kStaffLine * 0.5f;
    const auto edgeBottom = (plan.tab ? system.tabY + plan.tabHeight() : system.staffY + 4.0f) + style::kStaffLine * 0.5f;
    system.items.push_back({ DrawItem::Box {}, {}, { 0.0f, edgeTop, style::kThinBar, edgeBottom - edgeTop },
                             Ink::barLine, Role::barLine });

    for (int m = range.first; m <= range.last; ++m)
    {
        MeasureSlot slot;
        addSlots(plan, plan.measures[static_cast<std::size_t>(m)], m == range.first, system, slot);
        system.measures.push_back(std::move(slot));
    }
    return system;
}

} // namespace toanjam
