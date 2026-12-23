#include "tools/FretDiagram.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

DiagramColours DiagramColours::forPaper()
{
    return { juce::Colours::black, juce::Colour(0xff8a8a8a), juce::Colours::white, juce::Colours::black,
             juce::Colours::black, juce::Colours::white };
}

FretDiagram makeDiagram(const theory::Voicing& voicing, const theory::Chord& chord, const std::vector<int>& openPitches)
{
    FretDiagram diagram;
    diagram.strings = static_cast<int>(voicing.frets.size());
    diagram.firstFret = voicing.firstDiagramFret();
    diagram.frets = juce::jmax(4, voicing.highestFret() - diagram.firstFret + 1);
    diagram.barres = voicing.barres;
    diagram.open.resize(voicing.frets.size());
    diagram.muted.resize(voicing.frets.size());
    for (std::size_t s = 0; s < voicing.frets.size(); ++s)
    {
        const auto fret = voicing.frets[s];
        diagram.open[s] = fret == 0;
        diagram.muted[s] = fret < 0;
        if (fret > 0)
            diagram.dots.push_back({ static_cast<int>(s), fret, s < voicing.fingers.size() && voicing.fingers[s] > 0 ? juce::String(voicing.fingers[s]) : juce::String(),
                                     theory::pitchClassOf(openPitches[s] + fret) == chord.root.pitchClass() });
    }
    return diagram;
}

void drawFretDiagram(juce::Graphics& g, juce::Rectangle<float> area, const FretDiagram& diagram, const DiagramColours& colours)
{
    // Square-ish cells, centred, with room for the o and x row and the fret number.
    const auto spaces = static_cast<float>(juce::jmax(1, diagram.strings - 1));
    const auto cell = juce::jmin(area.getWidth() / (spaces + 2.4f), area.getHeight() / ((static_cast<float>(diagram.frets) + 1.0f) * 1.15f));
    const auto rowHeight = cell * 1.15f;
    const auto dotSize = cell * 0.86f;
    const auto grid = juce::Rectangle<float>(cell * spaces, rowHeight * static_cast<float>(diagram.frets))
                          .withCentre({ area.getCentreX(), area.getCentreY() + rowHeight * 0.5f });
    const auto stringX = [&](int s)
    { return grid.getX() + cell * static_cast<float>(diagram.leftHanded ? diagram.strings - 1 - s : s); };
    const auto fretY = [&](int fret) { return grid.getY() + (static_cast<float>(fret - diagram.firstFret) + 0.5f) * rowHeight; };

    g.setColour(colours.grid);
    for (int s = 0; s < diagram.strings; ++s)
        g.fillRect(stringX(s) - 0.5f, grid.getY(), 1.0f, grid.getHeight());
    for (int f = 0; f <= diagram.frets; ++f)
        g.fillRect(grid.getX(), grid.getY() + rowHeight * static_cast<float>(f) - 0.5f, grid.getWidth(), 1.0f);

    if (diagram.firstFret <= 1)
    {
        g.setColour(colours.ink);
        g.fillRect(grid.getX() - 0.5f, grid.getY() - 3.0f, grid.getWidth() + 1.0f, 3.5f);
    }
    else
    {
        g.setColour(colours.ink);
        g.setFont(Theme::uiFont(juce::jlimit(9.0f, 14.0f, cell * 0.85f)));
        g.drawText(juce::String(diagram.firstFret), juce::Rectangle<float>(cell * 1.5f, rowHeight)
                       .withCentre({ grid.getX() - cell * 1.15f, fretY(diagram.firstFret) }), juce::Justification::centred, false);
    }

    const auto markSize = cell * 0.42f;
    for (int s = 0; s < diagram.strings; ++s)
    {
        const auto mark = juce::Rectangle<float>(markSize, markSize).withCentre({ stringX(s), grid.getY() - cell * 0.55f });
        g.setColour(colours.ink.withMultipliedAlpha(0.8f));
        if (static_cast<std::size_t>(s) < diagram.open.size() && diagram.open[static_cast<std::size_t>(s)])
            g.drawEllipse(mark, 1.2f);
        if (static_cast<std::size_t>(s) < diagram.muted.size() && diagram.muted[static_cast<std::size_t>(s)])
        {
            g.drawLine({ mark.getTopLeft(), mark.getBottomRight() }, 1.2f);
            g.drawLine({ mark.getTopRight(), mark.getBottomLeft() }, 1.2f);
        }
    }

    for (const auto& barre : diagram.barres)
    {
        const auto from = juce::jmin(stringX(barre.fromString), stringX(barre.toString));
        const auto to = juce::jmax(stringX(barre.fromString), stringX(barre.toString));
        g.setColour(colours.dot.overlaidWith(colours.ink.withAlpha(0.12f)));
        g.fillRoundedRectangle(from - dotSize * 0.5f, fretY(barre.fret) - dotSize * 0.32f, to - from + dotSize, dotSize * 0.64f, dotSize * 0.32f);
    }
    for (const auto& dot : diagram.dots)
    {
        const auto circle = juce::Rectangle<float>(dotSize, dotSize).withCentre({ stringX(dot.stringIndex), fretY(dot.fret) });
        g.setColour(dot.strong ? colours.strong : colours.dot);
        g.fillEllipse(circle);
        if (colours.dot == juce::Colours::white) // on paper a dot needs an outline
        {
            g.setColour(colours.ink);
            g.drawEllipse(circle.reduced(0.5f), 1.0f);
        }
        g.setColour(dot.strong ? colours.strongInk : colours.dotInk);
        g.setFont(Theme::uiFont(dotSize * (dot.text.length() > 1 ? 0.62f : 0.76f), true));
        g.drawText(dot.text, circle.expanded(2.0f, 0.0f), juce::Justification::centred, false);
    }
}

} // namespace toanjam
