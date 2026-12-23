#include "highway/TextAtlas.h"

#include <cmath>

#include "app/Theme.h"

namespace toanjam::highway
{

namespace
{
constexpr int kCell = 96;
constexpr float kSpread = 9.0f; // pixels from the edge of a letter to the end of its field
constexpr float kInk = static_cast<float>(kCell) - 2.0f * kSpread - 2.0f;
constexpr float kCapPixels = 50.0f;
constexpr int kColumns = TextAtlas::kSize / kCell;

juce::Path stroked(const juce::Path& line, float thickness)
{
    juce::Path result;
    juce::PathStrokeType(thickness, juce::PathStrokeType::mitered, juce::PathStrokeType::butt).createStrokedPath(result, line);
    return result;
}

// Symbols fill a box one unit high standing on the baseline, y down like all JUCE paths.
juce::Path markPath(Mark mark)
{
    juce::Path p;
    switch (mark)
    {
        case Mark::hammerOn: p.addTriangle(0.0f, 0.0f, 1.1f, 0.0f, 0.55f, -0.95f); break;
        case Mark::pullOff: p.addTriangle(0.0f, -0.95f, 1.1f, -0.95f, 0.55f, 0.0f); break;
        case Mark::dead:
            p.startNewSubPath(0.08f, -0.08f);
            p.lineTo(0.92f, -0.92f);
            p.startNewSubPath(0.08f, -0.92f);
            p.lineTo(0.92f, -0.08f);
            return stroked(p, 0.27f);
        case Mark::accent:
            p.startNewSubPath(0.0f, -0.92f);
            p.lineTo(1.05f, -0.5f);
            p.lineTo(0.0f, -0.08f);
            return stroked(p, 0.2f);
        case Mark::heavyAccent:
            p.startNewSubPath(0.08f, 0.0f);
            p.lineTo(0.5f, -0.88f);
            p.lineTo(0.92f, 0.0f);
            return stroked(p, 0.22f);
        case Mark::vibrato:
            p.startNewSubPath(0.0f, -0.5f);
            for (int i = 0; i < 3; ++i)
            {
                const auto x = 0.62f * static_cast<float>(i);
                p.cubicTo(x + 0.15f, -0.95f, x + 0.2f, -0.95f, x + 0.31f, -0.5f);
                p.cubicTo(x + 0.42f, -0.05f, x + 0.47f, -0.05f, x + 0.62f, -0.5f);
            }
            return stroked(p, 0.2f);
        case Mark::tremolo:
            for (int i = 0; i < 3; ++i)
            {
                p.startNewSubPath(0.0f, -0.08f - 0.32f * static_cast<float>(i));
                p.lineTo(0.95f, -0.3f - 0.32f * static_cast<float>(i));
            }
            return stroked(p, 0.17f);
        case Mark::harmonic:
            p.addQuadrilateral(0.6f, 0.0f, 1.2f, -0.5f, 0.6f, -1.0f, 0.0f, -0.5f);
            p.addQuadrilateral(0.6f, -0.27f, 0.32f, -0.5f, 0.6f, -0.73f, 0.88f, -0.5f);
            break;
        case Mark::pinchHarmonic: p.addQuadrilateral(0.6f, 0.0f, 1.2f, -0.5f, 0.6f, -1.0f, 0.0f, -0.5f); break;
        case Mark::bend:
        {
            juce::Path curve;
            curve.startNewSubPath(0.0f, -0.08f);
            curve.quadraticTo(0.55f, -0.08f, 0.55f, -0.62f);
            p = stroked(curve, 0.16f);
            p.addTriangle(0.25f, -0.58f, 0.85f, -0.58f, 0.55f, -1.05f);
            break;
        }
        case Mark::slideUp:
        case Mark::slideDown:
        {
            const auto up = mark == Mark::slideUp;
            p.startNewSubPath(up ? 0.0f : 0.75f, -0.92f);
            p.lineTo(up ? 0.55f : 0.2f, -0.5f);
            p.lineTo(up ? 0.0f : 0.75f, -0.08f);
            return stroked(p, 0.24f);
        }
        case Mark::staccato: p.addEllipse(0.0f, -0.65f, 0.4f, 0.4f); break;
        case Mark::end: break;
    }
    return p;
}

struct Segment
{
    float x0, y0, x1, y1;
};

// Distance to the outline, positive inside.
float signedDistance(const std::vector<Segment>& outline, float x, float y)
{
    auto nearest = 1.0e9f;
    auto winding = 0;
    for (const auto& s : outline)
    {
        const auto dx = s.x1 - s.x0;
        const auto dy = s.y1 - s.y0;
        const auto t = juce::jlimit(0.0f, 1.0f, ((x - s.x0) * dx + (y - s.y0) * dy) / juce::jmax(1.0e-9f, dx * dx + dy * dy));
        const auto ex = s.x0 + dx * t - x;
        const auto ey = s.y0 + dy * t - y;
        nearest = juce::jmin(nearest, ex * ex + ey * ey);
        if ((s.y0 <= y) != (s.y1 <= y) && x < s.x0 + (y - s.y0) / dy * dx)
            winding += s.y1 > s.y0 ? 1 : -1;
    }
    return std::sqrt(nearest) * (winding != 0 ? 1.0f : -1.0f);
}
} // namespace

TextAtlas::TextAtlas()
    : font_(Theme::uiFont(100.0f, true)),
      pixels_(static_cast<std::size_t>(kSize) * kSize, 0)
{
    juce::GlyphArrangement cap;
    cap.addLineOfText(font_, "H", 0.0f, 0.0f);
    juce::Path path;
    cap.createPath(path);
    capHeight_ = juce::jmax(1.0f, path.getBounds().getHeight());

    // The usual characters up front, so that playing does not have to stop for them.
    for (juce::juce_wchar c = ' '; c <= '~'; ++c)
        glyph(c);
    for (auto c = static_cast<juce::juce_wchar>(Mark::hammerOn); c < static_cast<juce::juce_wchar>(Mark::end); ++c)
        glyph(c);
}

const TextAtlas::Glyph& TextAtlas::glyph(juce::juce_wchar character)
{
    if (const auto known = glyphs_.find(character); known != glyphs_.end())
        return known->second;

    juce::Path path;
    float advance = 0.0f;
    if (character >= static_cast<juce::juce_wchar>(Mark::hammerOn) && character < static_cast<juce::juce_wchar>(Mark::end))
    {
        path = markPath(static_cast<Mark>(character));
        advance = path.getBounds().getRight() + 0.12f;
    }
    else
    {
        const auto text = juce::String::charToString(character);
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font_, text, 0.0f, 0.0f);
        glyphs.createPath(path);
        path.applyTransform(juce::AffineTransform::scale(1.0f / capHeight_));
        advance = juce::GlyphArrangement::getStringWidth(font_, text) / capHeight_;
    }
    return glyphs_.emplace(character, add(path, advance)).first->second;
}

TextAtlas::Glyph TextAtlas::add(const juce::Path& path, float advance)
{
    Glyph result;
    result.advance = advance;
    const auto bounds = path.getBounds();
    if (bounds.isEmpty() || used_ >= kColumns * kColumns)
        return result;

    const auto scale = juce::jmin(kCapPixels, kInk / bounds.getWidth(), kInk / bounds.getHeight());
    const auto border = kSpread + 1.0f;
    std::vector<Segment> outline;
    for (juce::PathFlatteningIterator it(path, juce::AffineTransform::translation(-bounds.getX(), -bounds.getY())
                                                   .scaled(scale)
                                                   .translated(border, border), 0.2f); it.next();)
        outline.push_back({ it.x1, it.y1, it.x2, it.y2 });

    const auto cellX = (used_ % kColumns) * kCell;
    const auto cellY = (used_ / kColumns) * kCell;
    const auto w = juce::jmin(kCell, static_cast<int>(std::ceil(bounds.getWidth() * scale + 2.0f * border)));
    const auto h = juce::jmin(kCell, static_cast<int>(std::ceil(bounds.getHeight() * scale + 2.0f * border)));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto distance = signedDistance(outline, static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            const auto level = juce::jlimit(0.0f, 1.0f, 0.5f + distance / (2.0f * kSpread));
            pixels_[static_cast<std::size_t>((cellY + y) * kSize + cellX + x)] = static_cast<std::uint8_t>(std::lround(level * 255.0f));
        }
    ++used_;
    ++revision_;

    result.left = bounds.getX() - border / scale;
    result.width = static_cast<float>(w) / scale;
    result.height = static_cast<float>(h) / scale;
    result.bottom = -(bounds.getY() - border / scale) - result.height;
    result.u0 = static_cast<float>(cellX) / kSize;
    result.v0 = static_cast<float>(cellY) / kSize;
    result.u1 = static_cast<float>(cellX + w) / kSize;
    result.v1 = static_cast<float>(cellY + h) / kSize;
    return result;
}

float TextAtlas::width(const juce::String& text)
{
    auto total = 0.0f;
    for (auto p = text.getCharPointer(); !p.isEmpty();)
        total += glyph(p.getAndAdvance()).advance;
    return total;
}

} // namespace toanjam::highway
