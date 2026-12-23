#include "scoreview/StaffCanvas.h"

#include <unordered_map>

#include "scoreview/MusicFont.h"

namespace toanjam
{

namespace
{
constexpr float kCellsPerSpace = 4.0f;
constexpr float kCapHeight = 0.72f; // of an em
constexpr float kDescent = 0.2f;

bool hasDescender(const juce::String& text)
{
    return text.containsAnyOf("gjpqy,;()[]Q");
}
} // namespace

juce::Font scoreFont(const TextStyle& style, float pixelsPerSpace)
{
    const auto flags = (style.bold ? juce::Font::bold : 0) | (style.italic ? juce::Font::italic : 0);
#if JUCE_WINDOWS
    juce::FontOptions options("Arial", 10.0f, flags);
#else
    juce::FontOptions options(10.0f, flags);
#endif
    return juce::Font(options.withPointHeight(style.size * pixelsPerSpace));
}

float textWidth(const juce::String& text, const TextStyle& style)
{
    // Shaping is slow next to the rest of the layout and scores repeat the same few strings.
    static thread_local std::unordered_map<juce::String, float> widths;
    if (widths.size() > 4000)
        widths.clear();

    const auto key = text + (style.bold ? "\1" : "\2") + (style.italic ? "\1" : "\2");
    auto it = widths.find(key);
    if (it == widths.end())
    {
        constexpr auto em = 40.0f;
        const auto font = scoreFont({ 1.0f, style.bold, style.italic }, em);
        it = widths.emplace(key, juce::GlyphArrangement::getStringWidth(font, text) / em).first;
    }
    return it->second * style.size;
}

Skyline::Skyline(Side side, float width, float edge)
    : side_(side), edge_(static_cast<std::size_t>(juce::jmax(1.0f, std::ceil(width * kCellsPerSpace) + 1.0f)), edge)
{
}

int Skyline::cell(float x) const
{
    return juce::jlimit(0, static_cast<int>(edge_.size()) - 1, static_cast<int>(std::floor(x * kCellsPerSpace)));
}

void Skyline::add(juce::Rectangle<float> area)
{
    const auto last = cell(area.getRight());
    for (int i = cell(area.getX()); i <= last; ++i)
    {
        auto& edge = edge_[static_cast<std::size_t>(i)];
        edge = side_ == Side::above ? juce::jmin(edge, area.getY()) : juce::jmax(edge, area.getBottom());
    }
}

float Skyline::reach(float left, float right) const
{
    const auto last = cell(right);
    auto result = edge_[static_cast<std::size_t>(cell(left))];
    for (int i = cell(left); i <= last; ++i)
    {
        const auto edge = edge_[static_cast<std::size_t>(i)];
        result = side_ == Side::above ? juce::jmin(result, edge) : juce::jmax(result, edge);
    }
    return result;
}

float Skyline::separation(const Skyline& below, const Skyline& above)
{
    auto distance = 0.0f;
    for (std::size_t i = 0; i < juce::jmin(below.edge_.size(), above.edge_.size()); ++i)
        distance = juce::jmax(distance, below.edge_[i] - above.edge_[i]);
    return distance;
}

StaffCanvas::StaffCanvas(float width, float staffHeight)
    : above(Skyline::Side::above, width, 0.0f), below(Skyline::Side::below, width, staffHeight), height_(staffHeight)
{
}

void StaffCanvas::add(DrawItem item)
{
    above.add(item.bounds);
    below.add(item.bounds);
    items.push_back(std::move(item));
}

void StaffCanvas::glyph(char32_t code, float x, float y, Ink ink, Role role, float scale)
{
    const auto bounds = musicGlyph(code).bounds;
    add({ DrawItem::Glyph { code, scale }, { x, y }, (bounds * scale).translated(x, y), ink, role });
}

void StaffCanvas::box(juce::Rectangle<float> area, Ink ink, Role role)
{
    add({ DrawItem::Box {}, area.getPosition(), area, ink, role });
}

void StaffCanvas::path(juce::Path path, Ink ink, Role role)
{
    const auto bounds = path.getBounds();
    add({ std::move(path), {}, bounds, ink, role });
}

void StaffCanvas::text(const juce::String& text, float x, float baseline, const TextStyle& style, Ink ink, Role role)
{
    const auto top = baseline - style.size * kCapHeight;
    const auto bottom = baseline + (hasDescender(text) ? style.size * kDescent : 0.0f);
    add({ DrawItem::Text { text, style }, { x, baseline }, { x, top, textWidth(text, style), bottom - top }, ink, role });
}

void StaffCanvas::beam(juce::Point<float> from, juce::Point<float> to, float thickness, Ink ink)
{
    const juce::Point<float> half(0.0f, thickness * 0.5f);
    juce::Path shape;
    shape.addQuadrilateral(from.x, from.y - half.y, to.x, to.y - half.y, to.x, to.y + half.y, from.x, from.y + half.y);
    follow([&](float t) { return from + (to - from) * t; }, from.getDistanceFrom(to), half.y);
    const auto bounds = shape.getBounds();
    items.push_back({ std::move(shape), {}, bounds, ink, Role::beam });
}

void StaffCanvas::line(juce::Point<float> from, juce::Point<float> to, float thickness, Ink ink, Role role)
{
    juce::Path shape;
    shape.addLineSegment({ from, to }, thickness);
    follow([&](float t) { return from + (to - from) * t; }, from.getDistanceFrom(to), thickness * 0.5f);
    const auto bounds = shape.getBounds();
    items.push_back({ std::move(shape), {}, bounds, ink, role });
}

void StaffCanvas::arc(juce::Point<float> from, juce::Point<float> to, float height, Ink ink, Role role)
{
    const auto delta = to - from;
    const auto length = juce::jmax(0.01f, from.getDistanceFrom(to));
    const juce::Point<float> normal(-delta.y / length, delta.x / length);
    // The middle of a cubic lies three quarters of the way out to its control points.
    const auto control = [&](float along, float out) { return from + delta * along + normal * (out / 0.75f); };
    constexpr float halfEnd = 0.04f, halfMiddle = 0.1f;

    juce::Path shape;
    shape.startNewSubPath(from - normal * halfEnd);
    shape.cubicTo(control(0.25f, height - halfMiddle), control(0.75f, height - halfMiddle), to - normal * halfEnd);
    shape.lineTo(to + normal * halfEnd);
    shape.cubicTo(control(0.75f, height + halfMiddle), control(0.25f, height + halfMiddle), from + normal * halfEnd);
    shape.closeSubPath();
    follow([&](float t) { return from + delta * t + normal * (height * 4.0f * t * (1.0f - t)); }, length, halfMiddle);
    const auto bounds = shape.getBounds();
    items.push_back({ std::move(shape), {}, bounds, ink, role });
}

template <typename PointAt>
void StaffCanvas::follow(PointAt pointAt, float length, float halfThickness)
{
    const auto steps = juce::jmax(1, juce::roundToInt(length * 2.0f));
    auto last = pointAt(0.0f);
    for (int i = 1; i <= steps; ++i)
    {
        const auto next = pointAt(static_cast<float>(i) / static_cast<float>(steps));
        const auto area = juce::Rectangle<float>(last, next).expanded(0.0f, halfThickness);
        above.add(area);
        below.add(area);
        last = next;
    }
}

} // namespace toanjam
