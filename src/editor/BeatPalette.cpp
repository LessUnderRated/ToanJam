#include "editor/PaletteComponent.h"
#include "scoreview/MusicFont.h"

namespace toanjam
{

namespace
{
void drawArrow(juce::Graphics& g, juce::Rectangle<float> area, bool up)
{
    const auto box = area.withSizeKeepingCentre(8.0f, 18.0f);
    const auto tip = up ? box.getY() : box.getBottom();
    const auto back = up ? 6.0f : -6.0f;
    juce::Path arrow;
    arrow.addTriangle(box.getCentreX(), tip, box.getX(), tip + back, box.getRight(), tip + back);
    g.fillPath(arrow);
    g.fillRect(juce::Rectangle<float>(1.6f, box.getHeight() - 4.0f).withCentre({ box.getCentreX(), box.getCentreY() + back * 0.33f }));
}

class BeatPage final : public PalettePage
{
public:
    BeatPage(EditorController& controller, EditorCommands& commands)
        : PalettePage(controller, commands)
    {
        row({ &command(beatInsert, "Insert"), &command(beatClear, "Clear"), &command(beatDelete, "Delete") });
        row({ &command(beatText, "Text"), &command(beatChord, "Chord") });

        section("Duration");
        std::vector<PaletteButton*> lengths;
        static constexpr char32_t notes[] { glyphs::metronomeWhole, glyphs::metronomeHalf, glyphs::metronomeQuarter,
                                            glyphs::metronomeEighth, glyphs::metronomeEighth + 2, glyphs::metronomeEighth + 4,
                                            glyphs::metronomeEighth + 6 };
        for (int i = 0; i < 7; ++i)
            lengths.push_back(&glyph(beatLength1 + i, notes[i], 6.6f));
        row(lengths, 38);

        const auto dots = [this](juce::CommandID id, int count) -> PaletteButton&
        {
            auto& button = command(id, {});
            button.setDrawing([count](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour)
            {
                for (int d = 0; d < count; ++d)
                    g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(
                        area.getCentre().translated((static_cast<float>(d) - static_cast<float>(count - 1) * 0.5f) * 9.0f, 0.0f)));
            });
            return button;
        };
        row({ &dots(beatDotted, 1), &dots(beatDoubleDotted, 2), &command(beatTie, "Tie"),
              &choices("Tuplet", CommandMenu::beat, "Tuplet") });

        section("Dynamics");
        static constexpr char32_t marks[] { glyphs::dynamicPPP, glyphs::dynamicPP, glyphs::dynamicPiano, glyphs::dynamicMP,
                                            glyphs::dynamicMF, glyphs::dynamicForte, glyphs::dynamicFF, glyphs::dynamicFFF };
        std::vector<PaletteButton*> levels;
        for (int i = 0; i < 8; ++i)
            levels.push_back(&glyph(beatPPP + i, marks[i], 5.8f));
        row(levels);

        section("Stroke");
        const auto brush = [this](juce::CommandID id, bool up) -> PaletteButton&
        {
            auto& button = command(id, {});
            button.setDrawing([up](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour) { drawArrow(g, area, up); });
            return button;
        };
        // Drawn as on the tab, where the low string is at the bottom.
        row({ &brush(beatStrokeDown, true), &brush(beatStrokeUp, false), &glyph(beatPickDown, glyphs::downBow, 10.0f),
              &glyph(beatPickUp, glyphs::upBow, 9.0f) });
        row({ &command(beatAccent, "Accent"), &command(beatHeavyAccent, "Heavy accent") });

        section("Voice");
        row({ &command(beatVoice1, "1"), &command(beatVoice2, "2") });
    }
};
} // namespace

std::unique_ptr<PalettePage> makeBeatPage(EditorController& controller, EditorCommands& commands)
{
    return std::make_unique<BeatPage>(controller, commands);
}

} // namespace toanjam
