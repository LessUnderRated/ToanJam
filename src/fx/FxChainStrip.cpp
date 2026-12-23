#include "fx/FxChainStrip.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kTileGap = 10;
constexpr int kBelow = 6;          // room for the wire to pass under a tile
constexpr int kLargeTile = 58;     // from here on the sign stands above the name
constexpr int kDragThreshold = 6;
constexpr int kSwitchSize = 24;
constexpr int kSignWidth = 92;     // narrower tiles beside each other show their name only

bool isFixed(FxModule module) { return module == FxModule::input || module == FxModule::output; }
} // namespace

// The dot in a tile's corner.
class FxChainStrip::Switch final : public juce::Button
{
public:
    explicit Switch(const juce::String& name) : juce::Button(name)
    {
        setClickingTogglesState(true);
        setWantsKeyboardFocus(false); // the strip switches with Return
        setTitle(name + " on");
        setTooltip("Switch " + name + " on or off");
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto& palette = Theme::of(*this);
        const auto dot = getLocalBounds().toFloat().withSizeKeepingCentre(9.0f, 9.0f);
        if (highlighted)
        {
            g.setColour(palette.text.withAlpha(0.14f));
            g.fillEllipse(dot.expanded(4.0f));
        }
        g.setColour(getToggleState() ? palette.accent : palette.muted);
        if (getToggleState())
            g.fillEllipse(dot);
        else
            g.drawEllipse(dot.reduced(0.75f), 1.5f);
    }
};

class FxChainStrip::Tile final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Tile(FxChainStrip& strip, FxModule module) : strip_(strip), module_(module), switch_(infoFor(module).name)
    {
        setTitle(infoFor(module).name);
        setTooltip(infoFor(module).help);
        setMouseCursor(isFixed(module) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
        if (module != FxModule::output)
            addAndMakeVisible(switch_);
        switch_.onClick = [this] { strip_.session_.setOn(module_, switch_.getToggleState()); };
    }

    void refresh()
    {
        const auto on = strip_.session_.settings().isOn(module_);
        const auto chosen = strip_.selected_ == module_;
        switch_.setToggleState(on, juce::dontSendNotification);
        setDescription(on ? "On" : "Off");
        if (on != on_ || chosen != chosen_)
            repaint();
        on_ = on;
        chosen_ = chosen;
    }

    void setActivity(float activity, bool warning)
    {
        activity = std::round(activity * 40.0f) / 40.0f;
        if (activity == activity_ && warning == warning_)
            return;
        activity_ = activity;
        warning_ = warning;
        repaint();
    }

    void resized() override { switch_.setBounds(getWidth() - kSwitchSize, getHeight() >= kLargeTile ? 0 : (getHeight() - kSwitchSize) / 2, kSwitchSize, kSwitchSize); }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const auto lifted = strip_.dragged_ == module_;
        g.setColour(lifted || isMouseOver(true) ? palette.hover : on_ ? palette.raised : palette.surface);
        g.fillRoundedRectangle(bounds, 6.0f);
        if (chosen_)
        {
            g.setColour(strip_.hasKeyboardFocus(false) ? palette.text : palette.accent);
            g.drawRoundedRectangle(bounds, 6.0f, 2.0f);
        }
        else if (!on_)
        {
            g.setColour(palette.line);
            g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
        }

        const auto colour = on_ ? palette.text : palette.muted;
        auto area = getLocalBounds().reduced(8, 4);
        const auto name = juce::String(infoFor(module_).name);
        if (getHeight() >= kLargeTile)
        {
            const auto text = area.removeFromBottom(18);
            const auto size = juce::jmin(34.0f, static_cast<float>(area.getHeight()) - 4.0f);
            drawFxGlyph(g, module_, area.toFloat().withSizeKeepingCentre(size, size), colour);
            g.setColour(colour);
            g.setFont(Theme::uiFont(12.5f, chosen_));
            g.drawText(name, text, juce::Justification::centred, false);
        }
        else
        {
            if (module_ != FxModule::output)
                area.removeFromRight(kSwitchSize - 10);
            if (getWidth() >= kSignWidth)
            {
                drawFxGlyph(g, module_, area.removeFromLeft(18).toFloat().withSizeKeepingCentre(18.0f, 18.0f), colour);
                area.removeFromLeft(5);
            }
            g.setColour(colour);
            g.setFont(Theme::uiFont(12.5f, chosen_));
            g.drawText(name, area.expanded(2, 0).withTrimmedLeft(2), juce::Justification::centredLeft, false);
        }

        // How hard the gate or compressor is working, along the bottom edge.
        if (on_ && activity_ > 0.0f)
        {
            const auto track = bounds.reduced(8.0f, 3.0f).removeFromBottom(2.0f);
            g.setColour(warning_ ? palette.record : palette.accent);
            g.fillRect(track.withWidth(track.getWidth() * juce::jmin(1.0f, activity_)));
        }
    }

    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

    void mouseDown(const juce::MouseEvent&) override
    {
        strip_.select(module_);
        strip_.grabKeyboardFocus();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (isFixed(module_))
            return;
        if (strip_.dragged_ == module_ || std::abs(event.getDistanceFromDragStartX()) >= kDragThreshold)
            strip_.drag(module_, event.getEventRelativeTo(&strip_).x - event.getMouseDownX());
    }

    void mouseUp(const juce::MouseEvent&) override { strip_.drop(); }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        if (module_ != FxModule::output)
            strip_.session_.setOn(module_, !strip_.session_.settings().isOn(module_));
    }

private:
    FxChainStrip& strip_;
    const FxModule module_;
    Switch switch_;
    bool on_ = false;
    bool chosen_ = false;
    float activity_ = 0.0f;
    bool warning_ = false;
};

FxChainStrip::FxChainStrip(FxSession& session) : session_(session)
{
    setWantsKeyboardFocus(true);
    setTitle("Effects chain");
    setDescription("Arrows select a module, Ctrl and arrows move it, Return switches it");
    for (int i = 0; i < kFxModuleCount; ++i)
        addAndMakeVisible(*(tiles_[static_cast<std::size_t>(i)] = std::make_unique<Tile>(*this, static_cast<FxModule>(i))));
    order_ = session_.settings().order;
    refresh();
}

FxChainStrip::~FxChainStrip() = default;

void FxChainStrip::select(FxModule module)
{
    const auto changed = std::exchange(selected_, module) != module;
    for (auto& tile : tiles_)
        tile->refresh();
    if (changed && onSelect)
        onSelect(module);
}

void FxChainStrip::refresh()
{
    setAlpha(session_.isBypassed() ? 0.45f : 1.0f);
    for (auto& tile : tiles_)
        tile->refresh();
    if (!dragged_ && order_ != session_.settings().order)
    {
        order_ = session_.settings().order;
        place(true);
    }
    repaint();
}

void FxChainStrip::setLevels(const FxLevels& levels)
{
    tileFor(FxModule::input).setActivity(levels.clipping ? 1.0f : 0.0f, levels.clipping);
    tileFor(FxModule::compressor).setActivity(levels.reductionDb / 24.0f, false);
}

juce::Rectangle<int> FxChainStrip::slotBounds(int position) const
{
    const auto step = static_cast<float>(getWidth() + kTileGap) / static_cast<float>(kFxModuleCount);
    const auto left = juce::roundToInt(step * static_cast<float>(position));
    const auto right = juce::roundToInt(step * static_cast<float>(position + 1)) - kTileGap;
    return { left, 0, right - left, getHeight() - kBelow };
}

void FxChainStrip::place(bool animate)
{
    for (int position = 0; position < kFxModuleCount; ++position)
    {
        const auto module = order_[static_cast<std::size_t>(position)];
        if (dragged_ == module)
            continue;
        auto& tile = tileFor(module);
        if (animate && isShowing())
            juce::Desktop::getInstance().getAnimator().animateComponent(&tile, slotBounds(position), 1.0f, 130, false, 1.0, 0.0);
        else
            tile.setBounds(slotBounds(position));
    }
}

void FxChainStrip::resized() { place(false); }

void FxChainStrip::drag(FxModule module, int x)
{
    dragged_ = module;
    auto& tile = tileFor(module);
    const auto first = slotBounds(1), last = slotBounds(kFxModuleCount - 2);
    tile.toFront(false);
    tile.setBounds(first.withX(juce::jlimit(first.getX(), last.getX(), x)));

    // The place whose middle is nearest.
    auto nearest = 1;
    for (int position = 1; position < kFxModuleCount - 1; ++position)
        if (std::abs(slotBounds(position).getCentreX() - tile.getBounds().getCentreX())
            < std::abs(slotBounds(nearest).getCentreX() - tile.getBounds().getCentreX()))
            nearest = position;
    FxValues moved;
    moved.order = order_;
    moved.move(module, nearest);
    if (moved.order != order_)
    {
        order_ = moved.order;
        place(true);
    }
    repaint();
}

void FxChainStrip::drop()
{
    if (!dragged_)
        return;
    const auto module = *std::exchange(dragged_, std::nullopt);
    place(true);
    session_.move(module, static_cast<int>(std::find(order_.begin(), order_.end(), module) - order_.begin()));
}

bool FxChainStrip::keyPressed(const juce::KeyPress& key)
{
    const auto position = session_.settings().positionOf(selected_);
    const auto direction = key.isKeyCode(juce::KeyPress::rightKey) ? 1 : key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 0;
    if (direction != 0 && key.getModifiers().isCommandDown())
    {
        session_.move(selected_, juce::jlimit(1, kFxModuleCount - 2, position + direction));
        return true;
    }
    if (direction != 0 && !key.getModifiers().isAnyModifierKeyDown())
    {
        select(session_.settings().order[static_cast<std::size_t>(juce::jlimit(0, kFxModuleCount - 1, position + direction))]);
        return true;
    }
    if (key == juce::KeyPress::returnKey && selected_ != FxModule::output)
    {
        session_.setOn(selected_, !session_.settings().isOn(selected_));
        return true;
    }
    return false;
}

void FxChainStrip::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto middle = static_cast<float>(getHeight() - kBelow) * 0.5f;
    const auto under = static_cast<float>(getHeight()) - 2.0f;
    constexpr auto half = static_cast<float>(kTileGap) * 0.5f;
    juce::Path wire;
    wire.startNewSubPath(0.0f, middle);
    auto below = false;
    for (int position = 0; position < kFxModuleCount; ++position)
    {
        const auto around = !session_.settings().isOn(order_[static_cast<std::size_t>(position)]);
        if (std::exchange(below, around) != around)
        {
            const auto x = juce::jmax(1.0f, slotBounds(position).toFloat().getX() - half);
            wire.lineTo(x, around ? middle : under);
            wire.lineTo(x, around ? under : middle);
        }
    }
    wire.lineTo(static_cast<float>(getWidth()), middle);
    g.setColour(palette.muted.interpolatedWith(palette.surface, 0.25f));
    g.strokePath(wire.createPathWithRoundedCorners(4.0f), juce::PathStrokeType(1.5f));
}

} // namespace toanjam
