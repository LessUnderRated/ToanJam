#include "formats/FretChooser.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace toanjam::formats
{

namespace
{
constexpr int kMaxFret = 24;
constexpr int kEasySpan = 3; // frets one hand position covers besides the first
constexpr int kMaxSpan = 5;
constexpr int kNoPosition = -1; // open strings only: the hand may be anywhere

struct Shape
{
    std::vector<Fingering> notes; // one per pitch, in ascending order
    int position = kNoPosition;
    float effort = 0.0f;
};

Shape evaluate(std::vector<Fingering> notes)
{
    Shape shape { std::move(notes) };
    auto lowest = std::numeric_limits<int>::max();
    auto highest = 0;
    auto openStrings = 0;
    for (const auto& note : shape.notes)
    {
        if (note.fret == 0)
        {
            ++openStrings;
            continue;
        }
        lowest = std::min(lowest, note.fret);
        highest = std::max(highest, note.fret);
    }
    if (highest == 0)
        return shape;
    shape.position = lowest;
    const auto span = highest - lowest;
    shape.effort = 0.12f * static_cast<float>(lowest) + 0.3f * static_cast<float>(span)
                   + 3.0f * static_cast<float>(std::max(0, span - kEasySpan));
    if (lowest > 5)
        shape.effort += 0.6f * static_cast<float>(openStrings);
    return shape;
}

// All ways to play ascending pitches on ascending strings.
void collectShapes(const std::vector<int>& pitches, const std::vector<int>& tuning, std::size_t nextString,
                   std::vector<Fingering>& chosen, std::vector<Shape>& shapes)
{
    if (chosen.size() == pitches.size())
    {
        auto shape = evaluate(chosen);
        const auto reach = std::accumulate(chosen.begin(), chosen.end(), 0,
                                           [](int most, const Fingering& note) { return std::max(most, note.fret); });
        if (shape.position == kNoPosition || reach - shape.position <= kMaxSpan)
            shapes.push_back(std::move(shape));
        return;
    }
    const auto pitch = pitches[chosen.size()];
    for (auto string = nextString; string < tuning.size(); ++string)
    {
        const auto fret = pitch - tuning[string];
        if (fret < 0 || fret > kMaxFret)
            continue;
        chosen.push_back({ static_cast<int>(string), fret });
        collectShapes(pitches, tuning, string + 1, chosen, shapes);
        chosen.pop_back();
    }
}

float moveCost(const Shape& from, const Shape& to)
{
    if (from.position == kNoPosition || to.position == kNoPosition)
        return 0.2f;
    const auto distance = std::abs(to.position - from.position);
    return distance <= kEasySpan ? 0.15f * static_cast<float>(distance) : 0.5f * static_cast<float>(distance);
}

struct Step
{
    std::vector<int> pitches; // those that fit, ascending
    std::vector<Shape> shapes;
    std::vector<int> cameFrom;
};

Step makeStep(std::vector<int> pitches, const std::vector<int>& tuning)
{
    std::sort(pitches.begin(), pitches.end());
    pitches.erase(std::unique(pitches.begin(), pitches.end()), pitches.end());
    Step step { std::move(pitches), {}, {} };
    while (!step.pitches.empty())
    {
        std::vector<Fingering> chosen;
        if (step.pitches.size() <= tuning.size())
            collectShapes(step.pitches, tuning, 0, chosen, step.shapes);
        if (!step.shapes.empty())
            break;
        // The outer voices matter most, so thin the chord out from the middle.
        const auto unplayable = std::find_if(step.pitches.begin(), step.pitches.end(), [&](int pitch)
        {
            return std::none_of(tuning.begin(), tuning.end(),
                                [&](int open) { return pitch >= open && pitch <= open + kMaxFret; });
        });
        step.pitches.erase(unplayable != step.pitches.end()
                               ? unplayable
                               : step.pitches.begin() + static_cast<std::ptrdiff_t>(step.pitches.size() / 2));
    }
    return step;
}
} // namespace

bool placePitch(const Beat& beat, const ScoreTrack& track, int pitch, ScoreNote& note)
{
    for (auto string = static_cast<int>(track.tuningMidi.size()) - 1; string >= 0; --string)
    {
        const auto fret = pitch - track.capo - track.tuningMidi[static_cast<std::size_t>(string)];
        const auto isTaken = std::any_of(beat.notes.begin(), beat.notes.end(),
                                         [&](const ScoreNote& other) { return other.stringIndex == string; });
        if (fret < 0 || isTaken)
            continue;
        note.stringIndex = string;
        note.fret = fret;
        return true;
    }
    return false;
}

std::vector<std::vector<Fingering>> chooseFingerings(const std::vector<std::vector<int>>& groups,
                                                     const std::vector<int>& tuning)
{
    // The cheapest path through every way to play every chord.
    std::vector<Step> steps;
    steps.reserve(groups.size());
    std::vector<float> costs;
    const Step* previous = nullptr;
    for (const auto& pitches : groups)
    {
        steps.push_back(makeStep(pitches, tuning));
        auto& step = steps.back();
        if (step.shapes.empty())
            continue;
        std::vector<float> newCosts;
        for (const auto& shape : step.shapes)
        {
            auto best = previous == nullptr ? 0.0f : std::numeric_limits<float>::max();
            auto from = -1;
            for (std::size_t i = 0; previous != nullptr && i < previous->shapes.size(); ++i)
                if (const auto cost = costs[i] + moveCost(previous->shapes[i], shape); cost < best)
                {
                    best = cost;
                    from = static_cast<int>(i);
                }
            newCosts.push_back(best + shape.effort);
            step.cameFrom.push_back(from);
        }
        costs = std::move(newCosts);
        previous = &step;
    }

    std::vector<std::vector<Fingering>> result(groups.size());
    auto chosen = costs.empty() ? -1 : static_cast<int>(std::min_element(costs.begin(), costs.end()) - costs.begin());
    for (auto i = groups.size(); i-- > 0;)
    {
        const auto& step = steps[i];
        result[i].resize(groups[i].size());
        if (step.shapes.empty())
            continue;
        const auto& notes = step.shapes[static_cast<std::size_t>(chosen)].notes;
        std::vector<bool> used(notes.size());
        for (std::size_t n = 0; n < groups[i].size(); ++n)
        {
            const auto found = std::find(step.pitches.begin(), step.pitches.end(), groups[i][n]);
            const auto index = static_cast<std::size_t>(found - step.pitches.begin());
            if (found == step.pitches.end() || used[index])
                continue;
            result[i][n] = notes[index];
            used[index] = true;
        }
        chosen = step.cameFrom[static_cast<std::size_t>(chosen)];
    }
    return result;
}

std::vector<int> chooseTuning(bool isBass, int lowestPitch, int highestPitch)
{
    if (isBass)
    {
        if (highestPitch > 43 + kMaxFret)
            return { 23, 28, 33, 38, 43, 48 };
        if (lowestPitch >= 28)
            return { 28, 33, 38, 43 };
        if (lowestPitch >= 26)
            return { 26, 33, 38, 43 };
        return { 23, 28, 33, 38, 43 };
    }
    if (lowestPitch >= 40)
        return { 40, 45, 50, 55, 59, 64 };
    if (lowestPitch >= 38)
        return { 38, 45, 50, 55, 59, 64 };
    if (lowestPitch >= 35)
        return { 35, 40, 45, 50, 55, 59, 64 };
    return { lowestPitch >= 30 ? 30 : 28, 35, 40, 45, 50, 55, 59, 64 };
}

} // namespace toanjam::formats
