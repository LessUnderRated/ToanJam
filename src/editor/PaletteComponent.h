#pragma once

#include "editor/PalettePage.h"

namespace toanjam
{

// The Measure, Beat and Note pages at the right of the editor. They always show the state of
// the selection.
class PaletteComponent final : public juce::Component
{
public:
    enum class Page { measure, beat, note };

    PaletteComponent(EditorController& controller, EditorCommands& commands);
    ~PaletteComponent() override;

    void showPage(Page page);
    void refresh();
    // The visible button that opens a form, or null when its page is not showing.
    juce::Component* anchorFor(EditorController::Dialog dialog) const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<int> tabArea(int index) const;

    std::unique_ptr<PalettePage> pages_[3];
    juce::Viewport viewport_;
    Page page_ = Page::note;
};

std::unique_ptr<PalettePage> makeMeasurePage(EditorController& controller, EditorCommands& commands);
std::unique_ptr<PalettePage> makeBeatPage(EditorController& controller, EditorCommands& commands);
std::unique_ptr<PalettePage> makeNotePage(EditorController& controller, EditorCommands& commands);

} // namespace toanjam
