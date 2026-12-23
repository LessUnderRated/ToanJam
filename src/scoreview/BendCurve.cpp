#include "scoreview/BendCurve.h"

#include <algorithm>

#include "scoreview/ScoreStyle.h"

namespace toanjam
{

namespace
{
constexpr float kLine = 0.12f;
constexpr float kLevelStep = 1.25f;
constexpr float kShortestHold = 1.8f; // a dash or two would only read as an underlined label

juce::Path arrowHead(juce::Point<float> tip, bool up)
{
    const auto back = up ? 0.62f : -0.62f;
    juce::Path head;
    head.addTriangle(tip.x, tip.y, tip.x - 0.3f, tip.y + back, tip.x + 0.3f, tip.y + back);
    return head;
}

void centred(const juce::String& text, float x, float baseline, Ink ink, StaffCanvas& out)
{
    out.text(text, x - textWidth(text, style::kBend) * 0.5f, baseline, style::kBend, ink, Role::bend);
}
} // namespace

juce::String bendAmount(float semitones)
{
    const auto quarters = juce::roundToInt(std::abs(semitones) * 2.0f);
    if (quarters == 4)
        return "full";
    static const juce::String fractions[] { {}, juce::CharPointer_UTF8("\xc2\xbc"), juce::CharPointer_UTF8("\xc2\xbd"),
                                            juce::CharPointer_UTF8("\xc2\xbe") };
    const auto whole = quarters / 4;
    return (whole > 0 ? juce::String(whole) : juce::String()) + fractions[quarters % 4];
}

void drawBend(const std::vector<CurvePoint>& curve, const BendDrawing& d, Ink ink, StaffCanvas& out)
{
    if (curve.empty())
        return;

    // Each distinct amount gets its own height, so going from a half to a full bend climbs again.
    std::vector<float> amounts;
    for (const auto& point : curve)
        if (point.semitones > 0.1f && std::find(amounts.begin(), amounts.end(), point.semitones) == amounts.end())
            amounts.push_back(point.semitones);
    std::sort(amounts.begin(), amounts.end());
    const auto height = [&](float semitones)
    {
        const auto it = std::find(amounts.begin(), amounts.end(), semitones);
        return it == amounts.end() ? d.noteY - 0.15f
                                   : d.peakY - kLevelStep * static_cast<float>(it - amounts.begin());
    };

    const auto stroke = [&](const juce::Path& centreLine)
    {
        juce::Path shape;
        juce::PathStrokeType(kLine).createStrokedPath(shape, centreLine, {}, 20.0f);
        out.path(std::move(shape), ink, Role::bend);
    };
    const auto label = [&](float x, float semitones)
    {
        if (d.labels)
            centred(bendAmount(semitones), x, height(semitones) - 0.3f, ink, out);
    };

    auto pen = juce::Point<float>(d.left, d.noteY);
    auto level = curve.front().semitones;
    if (level > 0.1f)
    {
        pen = { d.left + (d.held ? 0.0f : 0.35f), height(level) };
        if (!d.held)
        {
            out.line({ pen.x, d.noteY - 0.1f }, { pen.x, pen.y + 0.4f }, kLine, ink, Role::bend);
            out.path(arrowHead(pen, true), ink, Role::bend);
            label(pen.x, level);
        }
    }

    for (std::size_t i = 1; i < curve.size(); ++i)
    {
        const auto target = curve[i].semitones;
        const auto x = juce::jmax(pen.x + 0.8f, d.left + (d.right - d.left) * juce::jlimit(0.0f, 1.0f, curve[i].position));
        if (std::abs(target - level) < 0.05f)
        {
            if (level > 0.1f && x - pen.x > kShortestHold)
                for (auto dash = pen.x + 0.15f; dash + 0.35f < x; dash += 0.65f)
                    out.box({ dash, pen.y - kLine * 0.5f, 0.35f, kLine }, ink, Role::bend);
            pen.x = level > 0.1f ? x : juce::jmin(x, d.left + (d.right - d.left) * 0.4f);
            continue;
        }

        const auto rising = target > level;
        const juce::Point<float> tip(x, height(target));
        juce::Path centreLine;
        centreLine.startNewSubPath(pen);
        centreLine.quadraticTo(tip.x, pen.y, tip.x, tip.y + (rising ? 0.45f : -0.45f));
        stroke(centreLine);
        out.path(arrowHead(tip, rising), ink, Role::bend);
        if (rising)
            label(x, target);
        pen = tip;
        level = target;
    }
}

float drawTremoloBar(const std::vector<CurvePoint>& curve, float left, float right, float bottom, Ink ink,
                     StaffCanvas* out)
{
    auto low = 0.0f, high = 0.0f;
    for (const auto& point : curve)
    {
        low = juce::jmin(low, point.semitones);
        high = juce::jmax(high, point.semitones);
    }
    constexpr auto labelRoom = 1.3f;
    const auto scale = juce::jmin(0.45f, 1.5f / juce::jmax(0.5f, high - low));
    const auto height = (high - low) * scale + (low < -0.05f ? labelRoom : 0.0f) + (high > 0.05f ? labelRoom : 0.0f);
    if (out == nullptr || curve.empty())
        return height;

    const auto zero = bottom - (low < -0.05f ? labelRoom : 0.0f) + low * scale;
    const auto at = [&](const CurvePoint& point)
    {
        return juce::Point<float>(left + (right - left) * juce::jlimit(0.0f, 1.0f, point.position),
                                  zero - point.semitones * scale);
    };
    juce::Path line;
    line.startNewSubPath(at(curve.front()));
    for (std::size_t i = 1; i < curve.size(); ++i)
        line.lineTo(at(curve[i]));
    juce::Path shape;
    juce::PathStrokeType(kLine, juce::PathStrokeType::mitered).createStrokedPath(shape, line, {}, 20.0f);
    out->path(std::move(shape), ink, Role::technique);

    // Name each turning point, once.
    auto lastNamed = 0.0f;
    for (std::size_t i = 0; i < curve.size(); ++i)
    {
        const auto amount = curve[i].semitones;
        const auto turns = i + 1 == curve.size() || (curve[i + 1].semitones - amount) * (amount - (i > 0 ? curve[i - 1].semitones : 0.0f)) <= 0.0f;
        if (std::abs(amount) < 0.05f || !turns || std::abs(amount - lastNamed) < 0.05f)
            continue;
        const auto point = at(curve[i]);
        const auto text = (amount < 0.0f ? juce::String(juce::CharPointer_UTF8("\xe2\x88\x92")) : juce::String("+"))
                        + (std::abs(amount) == 2.0f ? juce::String("1") : bendAmount(amount));
        centred(text, point.x, amount < 0.0f ? point.y + 1.15f : point.y - 0.3f, ink, *out);
        lastNamed = amount;
    }
    return height;
}

} // namespace toanjam
