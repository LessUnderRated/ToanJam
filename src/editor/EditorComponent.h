#pragma once

#include "editor/EditorCommands.h"
#include "editor/PaletteComponent.h"
#include "editor/ScoreCanvas.h"
#include "editor/TrackListComponent.h"

namespace toanjam
{

// The score editor: track list, scrolling score, tool palette and a status line.
class EditorComponent final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    EditorComponent(SongDocument& document, TransportEngine& transport);
    ~EditorComponent() override;

    // For the menus, the command manager and the bottom modules.
    EditorCommands& commands() { return commands_; }
    EditorController& controller() { return controller_; }
    bool handlesShortcuts = true; // off when a command manager maps the keys, so user changes to them count

    void setPaletteVisible(bool visible);
    bool isPaletteVisible() const { return palette_.isVisible(); }
    ScoreCanvas& canvas() { return canvas_; }
    PaletteComponent& palette() { return palette_; }

    void updateFrame(double nowSec); // runs on every display refresh
    void openDialog(EditorController::Dialog dialog);

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    class Overlay;

    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;
    void changed();
    void syncScrollBars();
    juce::String statusText() const;
    void showContextMenu(juce::Point<int> screenPosition);
    void showKeyMenu(juce::Rectangle<int> anchor);
    void showTrackForm(bool newTrack);
    void showInCallOut(std::unique_ptr<juce::Component> content, juce::Rectangle<int> anchor);
    void closeOverlay();

    EditorController controller_;
    EditorCommands commands_;
    TrackListComponent tracks_;
    ScoreCanvas canvas_;
    PaletteComponent palette_;
    juce::ScrollBar horizontal_ { false }, vertical_ { true };
    PaletteButton notation_ { "Notation" }, tab_ { "Tab" }, zoomOut_ { "-" }, zoomReset_ { "100%" }, zoomIn_ { "+" },
        paletteToggle_ { "Tools" };
    std::unique_ptr<Overlay> overlay_;
    std::shared_ptr<const Score> shownScore_;
    std::size_t shownTrack_ = 0;
    juce::String status_;
    juce::VBlankAttachment vblank_;
};

} // namespace toanjam
