#pragma once

#include <memory>
#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "plugins/ChainNodeView.h"
#include "plugins/ChainPins.h"
#include "plugins/PluginChain.h"

namespace toanjam
{

// The chain as a picture: plugins as boxes, wires between their pins. Drag from pin to pin to
// connect, or onto a plugin to connect both sides. Drag a box to move it and the background to
// look elsewhere; Ctrl and the wheel zoom.
class ChainCanvas final : public juce::Component,
                          public juce::SettableTooltipClient,
                          private PluginChain::Listener
{
public:
    explicit ChainCanvas(PluginChain& chain);
    ~ChainCanvas() override;

    std::function<void(int id, bool plain)> onOpenEditor;
    // Asks for a plugin to add, next to an area on the canvas; into says which wire to put it on.
    std::function<void(juce::Rectangle<int> area, std::optional<ChainWire> into)> onAddPlugin;

    void setMidiActive(bool active) { input_.setMidiActive(active); }
    void fit(); // centres everything, smaller if it does not fit otherwise
    void selectNode(int id);
    void selectWire(const ChainWire& wire);
    void removeSelection();

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& event, float factor) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    enum class Drag { none, view, node, wire };

    struct LooseWire
    {
        PinBoard* board = nullptr;
        PinBoard::Spot spot;
        juce::Point<float> end;
        PinBoard* target = nullptr;
        std::optional<PinBoard::Spot> targetSpot; // none: everything that fits
    };

    void chainChanged() override;
    void placeNodes();
    void zoom(float factor, juce::Point<float> around);

    PinBoard* boardOf(int id);
    PinBoard* boardAt(juce::Point<int> position);
    juce::Point<float> pinPosition(PinBoard& board, const PinBoard::Spot& spot) const;
    juce::Path pathOf(const ChainWire& wire);
    std::optional<ChainWire> wireAt(juce::Point<float> position);
    ChainWire looseWireTo(const PinBoard& target, int channel) const;
    void aimLooseWire(juce::Point<float> position);
    void dropLooseWire();
    void clearSelection();

    void showNodeMenu(int id);
    void showWireMenu(const ChainWire& wire, juce::Point<int> position);
    void showPinMenu(PinBoard& board, const PinBoard::Spot& spot);
    void showCanvasMenu(juce::Point<int> position);
    void showMenu(juce::PopupMenu& menu, juce::Component& target);

    PluginChain& chain_;
    ChainEndPins input_ { false };
    ChainEndPins output_ { true };
    std::vector<std::unique_ptr<ChainNodeView>> views_;

    float scale_ = 1.0f;
    juce::Point<float> origin_; // of the chain's coordinates, on the canvas

    int selectedNode_ = 0;
    std::optional<ChainWire> selectedWire_;
    std::optional<ChainWire> hoveredWire_;

    Drag drag_ = Drag::none;
    juce::Point<float> dragStart_; // of the view or the node
    std::optional<LooseWire> loose_;
};

} // namespace toanjam
