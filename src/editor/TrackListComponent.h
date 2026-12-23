#pragma once

#include "editor/EditorCommands.h"
#include "editor/PaletteButton.h"

namespace toanjam
{

// Track headers left of the score, one per canvas row. Drag a header to reorder, double-click
// a name to change it.
class TrackListComponent final : public juce::Component
{
public:
    TrackListComponent(EditorController& controller, EditorCommands& commands);

    // Rows come from the canvas so both sides always line up.
    std::function<juce::Range<int>(std::size_t)> rowOf;
    std::function<void(juce::Point<int>)> onContextMenu;
    std::function<void(int pixels)> onScroll;

    void refresh();
    void pollChannels(); // mute and solo can change in the mixer too

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    int trackAt(int y) const;
    juce::Rectangle<int> nameArea(std::size_t track) const;
    juce::Rectangle<int> muteArea(std::size_t track) const;
    juce::Rectangle<int> soloArea(std::size_t track) const;
    void paintRow(juce::Graphics& g, std::size_t track);
    void startRename(std::size_t track);
    void endRename(bool keep);

    EditorController& controller_;
    EditorCommands& commands_;
    PaletteButton add_ { "+" }, clone_, up_, down_, remove_;
    juce::TextEditor nameEditor_;
    int renaming_ = -1;
    int pressed_ = -1;
    int dropAt_ = -1; // row the dragged track would move to
    std::vector<int> channelStates_;
};

} // namespace toanjam
