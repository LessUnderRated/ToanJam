#include "plugins/ChainNodeView.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
class NodeMenuButton final : public juce::Button
{
public:
    NodeMenuButton() : juce::Button("More")
    {
        setTooltip(getName());
        setTitle(getName());
        setTriggeredOnMouseDown(true);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto& palette = Theme::of(*this);
        if (highlighted || down)
        {
            g.setColour(palette.hover);
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 5.0f);
        }
        g.setColour(palette.text);
        const auto centre = getLocalBounds().toFloat().getCentre();
        for (const auto offset : { -5.0f, 0.0f, 5.0f })
            g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(centre.translated(offset, 0.0f)));
    }
};
} // namespace

ChainNodeView::ChainNodeView(const PluginChain::NodeInfo& info) : PinBoard(info.id), menu_(std::make_unique<NodeMenuButton>())
{
    power_.setTooltip("On: you hear the plugin. Off: it is bypassed.");
    power_.setTitle("Plugin on");
    power_.onClick = [this] { onBypass(!power_.getToggleState()); };
    open_.onClick = [this] { onOpen(); };
    menu_->onClick = [this] { onMenu(); };
    addChildComponent(power_);
    addChildComponent(open_);
    addAndMakeVisible(*menu_);
    setSize(kWidth, kHeight);
    show(info);
}

void ChainNodeView::show(const PluginChain::NodeInfo& info)
{
    info_ = info;
    setTitle(info.name);
    setTooltip(info.missing ? info.name + ": " + info.problem + ". Its settings are kept."
                            : info.name + (info.maker.isEmpty() ? "" : " by " + info.maker));
    power_.setVisible(!info.missing);
    open_.setVisible(!info.missing);
    power_.setToggleState(!info.bypassed, juce::dontSendNotification);
    placePins();
    repaint();
}

void ChainNodeView::setSelected(bool selected)
{
    if (std::exchange(selected_, selected) != selected)
        repaint();
}

void ChainNodeView::placePins()
{
    spots_.clear();
    const auto column = [this](bool audio, bool midi, bool output)
    {
        std::vector<int> channels;
        if (audio)
            channels = { 0, 1 };
        if (midi)
            channels.push_back(kMidiChannel);
        const auto gap = channels.size() > 2 ? 15.0f : 20.0f;
        auto y = static_cast<float>(kHeight) * 0.5f - gap * 0.5f * static_cast<float>(channels.size() - 1);
        for (const auto channel : channels)
        {
            spots_.push_back({ channel, output, { output ? kWidth - kPinRadius - 1.0f : kPinRadius + 1.0f, y } });
            y += gap;
        }
    };
    if (info_.ports.audioIn || info_.ports.midiIn)
        column(info_.ports.audioIn, info_.ports.midiIn, false);
    if (info_.ports.audioOut || info_.ports.midiOut)
        column(info_.ports.audioOut, info_.ports.midiOut, true);
}

void ChainNodeView::resized()
{
    auto row = getLocalBounds().reduced(16, 0).withTop(27).withHeight(20);
    menu_->setBounds(row.removeFromRight(22));
    open_.setBounds(row.removeFromRight(24).withSizeKeepingCentre(22, 20));
    power_.setBounds(row.removeFromLeft(30));
}

void ChainNodeView::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto body = getLocalBounds().toFloat().reduced(kPinRadius + 1.0f, 1.0f);
    g.setColour(palette.raised);
    g.fillRoundedRectangle(body, 7.0f);
    g.setColour(selected_ ? palette.accent : info_.missing ? palette.record.withAlpha(0.8f) : palette.line.interpolatedWith(palette.muted, 0.35f));
    g.drawRoundedRectangle(body.reduced(0.5f), 7.0f, selected_ ? 1.8f : 1.0f);

    const auto quiet = info_.missing || info_.bypassed;
    g.setColour(quiet ? palette.muted : palette.text);
    g.setFont(Theme::uiFont(12.5f, true));
    g.drawText(info_.name, getLocalBounds().reduced(17, 0).withTop(5).withHeight(20), juce::Justification::centredLeft, true);
    if (info_.missing || info_.bypassed)
    {
        g.setColour(info_.missing ? palette.record : palette.muted);
        g.setFont(Theme::uiFont(11.0f));
        const auto left = info_.missing ? 17 : 50;
        g.drawText(info_.missing ? "Not found" : "Bypass", left, 28, 60, 18, juce::Justification::centredLeft, false);
    }
    paintSpots(g);
}

} // namespace toanjam
