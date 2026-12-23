#include "app/ColourButton.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr juce::uint32 kSwatches[] { 0xff1fcfa8, 0xff3d9bff, 0xff57c75f, 0xfffdd31b, 0xffe5873d, 0xfff0605f, 0xfff06ba8, 0xffa98bff };

class Swatch final : public juce::Button
{
public:
    Swatch(juce::Colour colour, const juce::String& tooltip) : juce::Button(colour.toDisplayString(false)), colour_(colour)
    {
        setTooltip(tooltip);
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        g.setColour(colour_);
        g.fillRoundedRectangle(area, 4.0f);
        if (highlighted)
        {
            g.setColour(Theme::of(*this).text);
            g.drawRoundedRectangle(area, 4.0f, 1.5f);
        }
    }

private:
    const juce::Colour colour_;
};

class ColourPicker final : public juce::Component,
                           private juce::ChangeListener
{
public:
    ColourPicker(juce::Colour start, juce::Colour original, std::function<void(juce::Colour)> picked) : picked_(std::move(picked))
    {
        const auto add = [this](juce::Colour colour, const juce::String& tooltip)
        {
            auto* swatch = swatches_.add(new Swatch(colour, tooltip));
            swatch->onClick = [this, colour] { selector_.setCurrentColour(colour); };
            addAndMakeVisible(swatch);
        };
        add(original, "Back to the original");
        for (const auto argb : kSwatches)
            if (juce::Colour(argb) != original)
                add(juce::Colour(argb), {});
        selector_.setCurrentColour(start, juce::dontSendNotification);
        selector_.addChangeListener(this);
        addAndMakeVisible(selector_);
        setSize(270, 310);
    }
    ~ColourPicker() override { selector_.removeChangeListener(this); }

    void resized() override
    {
        auto area = getLocalBounds();
        auto row = area.removeFromTop(32);
        const auto width = row.getWidth() / juce::jmax(1, swatches_.size());
        for (auto* swatch : swatches_)
            swatch->setBounds(row.removeFromLeft(width).withSizeKeepingCentre(26, 26));
        selector_.setBounds(area);
    }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { picked_(selector_.getCurrentColour()); }

    juce::OwnedArray<Swatch> swatches_;
    juce::ColourSelector selector_ { juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour
                                     | juce::ColourSelector::showColourspace };
    std::function<void(juce::Colour)> picked_;
};
} // namespace

ColourButton::ColourButton(const juce::String& name, juce::Colour colour, juce::Colour original, std::function<void(juce::Colour)> changed)
    : juce::Button(name), colour_(colour), original_(original), changed_(std::move(changed))
{
    setTitle(name);
    setTooltip("Click to change");
}

void ColourButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto& palette = Theme::of(*this);
    const auto area = getLocalBounds().toFloat();
    g.setColour(highlighted || down ? palette.hover : palette.raised);
    g.fillRoundedRectangle(area, 5.0f);
    g.setColour(colour_);
    g.fillRoundedRectangle(area.reduced(6.0f), 3.0f);
}

void ColourButton::clicked()
{
    auto picker = std::make_unique<ColourPicker>(colour_, original_, [safe = juce::Component::SafePointer(this)](juce::Colour colour)
    {
        if (safe == nullptr)
            return;
        safe->colour_ = colour;
        safe->repaint();
        safe->changed_(colour);
    });
    picker->setLookAndFeel(&getLookAndFeel());
    // Preferences stay above other windows, so this has to as well.
    juce::CallOutBox::launchAsynchronously(std::move(picker), getScreenBounds(), nullptr).setAlwaysOnTop(true);
}

} // namespace toanjam
