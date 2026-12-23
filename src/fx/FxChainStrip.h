#pragma once

#include <array>
#include <functional>
#include <memory>

#include <JuceHeader.h>

#include "fx/FxPicture.h"
#include "fx/FxSession.h"

namespace toanjam
{

// The chain as a row of modules on a wire, from the guitar to the speakers. The wire runs
// through the modules that are on and around the ones that are off. Click one to edit it,
// drag it to another place, use its dot to switch it. With the keyboard: arrows select,
// Ctrl and arrows move, Return switches.
class FxChainStrip final : public juce::Component
{
public:
    explicit FxChainStrip(FxSession& session);
    ~FxChainStrip() override;

    void select(FxModule module);
    FxModule selected() const { return selected_; }
    std::function<void(FxModule)> onSelect;

    void refresh(); // after the session changed
    void setLevels(const FxLevels& levels);

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    class Switch;
    class Tile;

    void place(bool animate);
    juce::Rectangle<int> slotBounds(int position) const;
    void drag(FxModule module, int x);
    void drop();
    Tile& tileFor(FxModule module) { return *tiles_[static_cast<std::size_t>(module)]; }

    FxSession& session_;
    FxModule selected_ = FxModule::amp;
    std::array<std::unique_ptr<Tile>, kFxModuleCount> tiles_;
    std::array<FxModule, kFxModuleCount> order_ {}; // as shown, which runs ahead while dragging
    std::optional<FxModule> dragged_;
};

} // namespace toanjam
