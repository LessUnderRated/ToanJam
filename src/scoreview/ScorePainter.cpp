#include "scoreview/ScorePainter.h"

#include "scoreview/MusicFont.h"
#include "scoreview/StaffCanvas.h"

namespace toanjam
{

ScoreColours ScoreColours::forTheme(const Palette& p)
{
    ScoreColours c;
    c.paper = p.background;
    c.note = p.text;
    c.dimmed = p.background.interpolatedWith(p.text, 0.42f);
    c.staffLine = p.background.interpolatedWith(p.text, 0.42f);
    c.tabLine = p.background.interpolatedWith(p.text, 0.34f);
    c.barLine = p.background.interpolatedWith(p.text, 0.6f);
    c.fret = p.text;
    c.measureNumber = p.muted;
    c.annotation = p.background.interpolatedWith(p.text, 0.78f);
    c.chord = p.text;
    c.label = p.text;
    c.error = p.record;
    return c;
}

ScoreColours ScoreColours::print()
{
    ScoreColours c;
    c.paper = juce::Colours::white;
    c.note = c.fret = c.annotation = c.chord = c.label = c.error = c.barLine = juce::Colours::black;
    c.staffLine = juce::Colour(0xff303030);
    c.tabLine = juce::Colour(0xff505050);
    c.measureNumber = juce::Colour(0xff505050);
    c.dimmed = juce::Colours::black;
    return c;
}

juce::Colour ScoreColours::of(Ink ink) const
{
    switch (ink)
    {
        case Ink::dimmed: return dimmed;
        case Ink::staffLine: return staffLine;
        case Ink::tabLine: return tabLine;
        case Ink::barLine: return barLine;
        case Ink::fret: return fret;
        case Ink::measureNumber: return measureNumber;
        case Ink::annotation: return annotation;
        case Ink::chord: return chord;
        case Ink::label: return label;
        case Ink::error: return error;
        case Ink::note: break;
    }
    return note;
}

void paintSystem(juce::Graphics& g, const SystemLayout& system, juce::Point<float> origin, float scale,
                 const ScoreColours& colours, float deviceScale)
{
    const auto clip = g.getClipBounds().toFloat().expanded(1.0f);
    const auto snap = [deviceScale](float v) { return std::round(v * deviceScale) / deviceScale; };
    const auto thickness = [deviceScale](float v) { return juce::jmax(1.0f, std::round(v * deviceScale)) / deviceScale; };
    // Thin lines keep an even weight only if they all cover whole pixels.
    constexpr auto thin = 0.3f;

    for (const auto& item : system.items)
    {
        const auto area = (item.bounds * scale).translated(origin.x, origin.y);
        if (!clip.intersects(area.expanded(1.0f)))
            continue;

        g.setColour(colours.of(item.ink));
        if (std::holds_alternative<DrawItem::Box>(item.shape))
        {
            auto box = area;
            if (item.bounds.getHeight() < thin)
                box = { box.getX(), snap(box.getY()), box.getWidth(), thickness(box.getHeight()) };
            else if (item.role == Role::barLine)
                box = juce::Rectangle<float>::leftTopRightBottom(box.getX(), snap(box.getY()), box.getRight(),
                                                                 snap(box.getBottom() - thickness(0.0f)) + thickness(0.0f));
            if (item.bounds.getWidth() < thin)
                box = { snap(box.getX()), box.getY(), thickness(box.getWidth()), box.getHeight() };
            g.fillRect(box);
        }
        else if (const auto* glyph = std::get_if<DrawItem::Glyph>(&item.shape))
        {
            g.fillPath(musicGlyph(glyph->code).path,
                       juce::AffineTransform::scale(glyph->scale * scale)
                           .translated(origin.x + item.at.x * scale, origin.y + item.at.y * scale));
        }
        else if (const auto* text = std::get_if<DrawItem::Text>(&item.shape))
        {
            juce::GlyphArrangement line;
            line.addLineOfText(scoreFont(text->style, scale), text->text, origin.x + item.at.x * scale,
                               snap(origin.y + item.at.y * scale));
            line.draw(g);
        }
        else
        {
            g.fillPath(std::get<juce::Path>(item.shape),
                       juce::AffineTransform::scale(scale).translated(origin.x, origin.y));
        }
    }
}

} // namespace toanjam
