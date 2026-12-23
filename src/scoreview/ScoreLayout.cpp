#include "scoreview/ScoreLayout.h"

#include <algorithm>

#include "scoreview/SystemBuilder.h"

namespace toanjam
{

namespace
{
constexpr float kSystemGap = 3.2f;
constexpr float kHeadReach = 0.9f; // how close to a note head a click must be

const BeatSlot* slotOf(const MeasureSlot* measure, int voice, int beat)
{
    if (measure == nullptr || voice < 0 || voice > 1)
        return nullptr;
    const auto& beats = measure->voices[voice];
    return beat >= 0 && beat < static_cast<int>(beats.size()) ? &beats[static_cast<std::size_t>(beat)] : nullptr;
}
} // namespace

int ScoreLayout::systemOfMeasure(int measure) const
{
    const auto it = std::upper_bound(systems.begin(), systems.end(), measure, [](int m, const SystemLayout& s)
                                     { return m < s.measures.front().index; });
    if (it == systems.begin() || measure > (it - 1)->measures.back().index)
        return -1;
    return static_cast<int>(it - systems.begin()) - 1;
}

const MeasureSlot* ScoreLayout::measureSlot(int measure) const
{
    const auto system = systemOfMeasure(measure);
    if (system < 0)
        return nullptr;
    const auto& slots = systems[static_cast<std::size_t>(system)].measures;
    return &slots[static_cast<std::size_t>(measure - slots.front().index)];
}

std::optional<ScoreHit> ScoreLayout::hitTest(juce::Point<float> point, int voice) const
{
    if (systems.empty())
        return {};
    auto system = systems.begin();
    while (system + 1 != systems.end() && point.y > (system->y + system->height + (system + 1)->y) * 0.5f)
        ++system;

    const auto& slots = system->measures;
    auto measure = slots.begin();
    while (measure + 1 != slots.end() && point.x >= (measure + 1)->x)
        ++measure;

    ScoreHit hit;
    hit.measure = measure->index;
    hit.voice = juce::jlimit(0, 1, voice);
    const auto& beats = measure->voices[hit.voice];
    while (hit.beat + 1 < static_cast<int>(beats.size()) && point.x >= beats[static_cast<std::size_t>(hit.beat)].right)
        ++hit.beat;
    // A full measure has no room after its last beat.
    if (hit.beat > 0 && beats[static_cast<std::size_t>(hit.beat)].left >= beats[static_cast<std::size_t>(hit.beat)].right)
        --hit.beat;

    const auto y = point.y - system->y;
    if (hasTab)
    {
        const auto row = juce::roundToInt((y - system->tabY) / kTabSpacing);
        if (row >= 0 && row < strings)
            hit.stringIndex = strings - 1 - row;
    }
    if (hasStaff && !hit.stringIndex)
    {
        auto nearest = kHeadReach;
        for (const auto& head : beats[static_cast<std::size_t>(hit.beat)].heads)
            if (std::abs(head.y - y) < nearest)
            {
                nearest = std::abs(head.y - y);
                hit.stringIndex = head.stringIndex;
            }
    }
    return hit;
}

juce::Rectangle<float> ScoreLayout::beatArea(int measure, int voice, int beat) const
{
    const auto* slot = slotOf(measureSlot(measure), voice, beat);
    if (slot == nullptr)
        return {};
    const auto& system = systems[static_cast<std::size_t>(systemOfMeasure(measure))];
    const auto left = juce::jmin(slot->left, slot->right - 1.2f);
    return { left, system.y, slot->right - left, system.height };
}

juce::Rectangle<float> ScoreLayout::columnArea(ScorePosition position) const
{
    const auto* measure = measureSlot(position.measureIndex);
    if (measure == nullptr)
        return {};
    auto column = measure->columns.begin();
    while (column + 1 != measure->columns.end() && (column + 1)->tick <= position.tick)
        ++column;
    const auto& system = systems[static_cast<std::size_t>(systemOfMeasure(position.measureIndex))];
    return { column->left, system.y, column->right - column->left, system.height };
}

juce::Rectangle<float> ScoreLayout::measureArea(int measure) const
{
    const auto* slot = measureSlot(measure);
    if (slot == nullptr)
        return {};
    const auto& system = systems[static_cast<std::size_t>(systemOfMeasure(measure))];
    return { slot->x, system.y, slot->width, system.height };
}

juce::Rectangle<float> ScoreLayout::tickArea(int measure, int fromTick, int toTick) const
{
    const auto* slot = measureSlot(measure);
    if (slot == nullptr)
        return {};
    // Left edge of the onset at or after the tick, so an area always covers whole onsets.
    const auto edge = [&](int tick)
    {
        for (const auto& column : slot->columns)
            if (column.tick >= tick - 2)
                return column.left;
        return slot->x + slot->width;
    };
    const auto left = fromTick <= 0 ? slot->x : edge(fromTick);
    return measureArea(measure).withLeft(left).withRight(juce::jmax(left, edge(toTick)));
}

float ScoreLayout::tickX(ScorePosition position) const
{
    const auto* slot = measureSlot(position.measureIndex);
    if (slot == nullptr)
        return 0.0f;
    auto left = slot->columns.front().left, right = slot->x + slot->width;
    auto from = 0, to = slot->ticks;
    for (const auto& column : slot->columns)
    {
        if (column.tick > position.tick)
        {
            right = column.left;
            to = column.tick;
            break;
        }
        left = column.left;
        from = column.tick;
    }
    return left + (right - left) * juce::jlimit(0.0f, 1.0f, static_cast<float>(position.tick - from) / static_cast<float>(juce::jmax(1, to - from)));
}

juce::Rectangle<float> ScoreLayout::stringArea(int measure, int voice, int beat, int stringIndex) const
{
    const auto* slot = slotOf(measureSlot(measure), voice, beat);
    if (slot == nullptr)
        return {};
    const auto& system = systems[static_cast<std::size_t>(systemOfMeasure(measure))];
    auto y = system.tabY + static_cast<float>(strings - 1 - stringIndex) * kTabSpacing;
    if (!hasTab)
    {
        y = system.staffY + 2.0f;
        for (const auto& head : slot->heads)
            if (head.stringIndex == stringIndex)
                y = head.y;
    }
    return juce::Rectangle<float>(2.2f, 1.5f).withCentre({ slot->x, system.y + y });
}

ScoreLayout layoutScore(const Score& score, std::size_t trackIndex, const LayoutOptions& options)
{
    ScoreLayout layout;
    layout.options = options;
    if (trackIndex >= score.tracks.size())
        return layout;

    TrackPlan plan(score, score.tracks[trackIndex], options);
    layout.strings = plan.strings;
    layout.hasStaff = plan.staff;
    layout.hasTab = plan.tab;
    layout.width = options.width;
    for (const auto range : breakIntoSystems(plan, options.width))
    {
        auto system = buildSystem(plan, range, options.width);
        system.y = layout.systems.empty() ? 0.0f : layout.height + kSystemGap;
        layout.height = system.y + system.height;
        layout.width = juce::jmax(layout.width, system.width);
        layout.systems.push_back(std::move(system));
    }
    return layout;
}

} // namespace toanjam
