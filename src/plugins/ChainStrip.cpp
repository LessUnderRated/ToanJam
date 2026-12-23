#include "plugins/ChainStrip.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr float kCapHeight = 11.0f;

juce::String decibelText(double db)
{
    return db <= MeterBallistics::kFloorDb + 0.05 ? juce::String("-inf") : (db > 0.04 ? "+" : "") + juce::String(db, 1);
}

// Looks and feels like the mixer's faders.
class ChainFader final : public juce::Slider
{
public:
    ChainFader()
    {
        setSliderStyle(juce::Slider::LinearVertical);
        setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        setNormalisableRange({ MeterBallistics::kFloorDb, kFaderTopDb,
                               [](double, double, double position) { return static_cast<double>(faderDecibels(static_cast<float>(position))); },
                               [](double, double, double db) { return static_cast<double>(faderPosition(static_cast<float>(db))); } });
        setDoubleClickReturnValue(true, 0.0);
        setSliderSnapsToMousePosition(false);
        textFromValueFunction = [](double db) { return decibelText(db) + " dB"; };
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const auto travel = getLocalBounds().toFloat().reduced(0.0f, kCapHeight * 0.5f);
        const auto centre = travel.getCentreX();
        const auto yAt = [&](float db) { return travel.getBottom() - faderPosition(db) * travel.getHeight(); };
        for (const auto db : { 0.0f, -6.0f, -12.0f, -24.0f, -40.0f })
        {
            const auto width = db == 0.0f ? 20.0f : 12.0f;
            g.setColour(db == 0.0f ? palette.muted : palette.line.interpolatedWith(palette.muted, 0.3f));
            g.fillRect(centre - width * 0.5f, yAt(db) - 0.5f, width, 1.0f);
        }
        g.setColour(palette.background.interpolatedWith(palette.line, 0.6f));
        g.fillRoundedRectangle(centre - 2.0f, travel.getY(), 4.0f, travel.getHeight(), 2.0f);

        const auto cap = juce::Rectangle<float>(juce::jmin(26.0f, travel.getWidth()), kCapHeight)
                             .withCentre({ centre, yAt(static_cast<float>(getValue())) });
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.fillRoundedRectangle(cap.translated(0.0f, 1.5f), 3.0f);
        g.setColour(palette.muted.interpolatedWith(palette.text, isMouseOverOrDragging() ? 0.8f : 0.45f));
        g.fillRoundedRectangle(cap, 3.0f);
        g.setColour(palette.background);
        g.fillRect(cap.withSizeKeepingCentre(cap.getWidth() - 6.0f, 1.5f));
    }
};

class ChainMuteButton final : public juce::Button
{
public:
    ChainMuteButton() : juce::Button("Mute the plugin host")
    {
        setClickingTogglesState(true);
        setTooltip(getName());
        setTitle(getName());
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto& palette = Theme::of(*this);
        const auto on = getToggleState();
        g.setColour(on ? juce::Colour(0xffe5873d) : highlighted ? palette.hover : palette.raised);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
        g.setColour(on ? juce::Colour(0xff17130a) : palette.muted);
        g.setFont(Theme::uiFont(12.0f, true));
        g.drawText("M", getLocalBounds(), juce::Justification::centred, false);
    }
};

double toDecibels(float gain)
{
    return juce::Decibels::gainToDecibels(gain, MeterBallistics::kFloorDb);
}
} // namespace

ChainStrip::ChainStrip(PluginChain& chain, bool isOutput)
    : chain_(chain), isOutput_(isOutput), fader_(std::make_unique<ChainFader>())
{
    fader_->setTitle(isOutput ? "Output level" : "Input level");
    fader_->setTooltip(isOutput ? "Level after the plugins" : "Level into the plugins");
    fader_->onValueChange = [this]
    {
        const auto gain = juce::Decibels::decibelsToGain(static_cast<float>(fader_->getValue()), MeterBallistics::kFloorDb);
        isOutput_ ? chain_.setOutputGain(gain) : chain_.setInputGain(gain);
        repaint();
    };
    addAndMakeVisible(*fader_);
    for (auto& meter : meters_)
        addAndMakeVisible(meter);
    if (isOutput)
    {
        mute_ = std::make_unique<ChainMuteButton>();
        mute_->onClick = [this] { chain_.setMuted(mute_->getToggleState()); };
        addAndMakeVisible(*mute_);
    }
    advance(0.0);
}

void ChainStrip::advance(double elapsedSec)
{
    for (int side = 0; side < 2; ++side)
        meters_[static_cast<std::size_t>(side)].advance(
            isOutput_ ? chain_.consumeOutputPeak(side) : chain_.consumeInputPeak(side), elapsedSec);

    const auto db = toDecibels(isOutput_ ? chain_.getOutputGain() : chain_.getInputGain());
    if (!fader_->isMouseButtonDown() && std::abs(fader_->getValue() - db) > 0.01)
    {
        fader_->setValue(db, juce::dontSendNotification);
        repaint();
    }
    if (mute_ != nullptr)
        mute_->setToggleState(chain_.isMuted(), juce::dontSendNotification);
}

void ChainStrip::resized()
{
    auto area = getLocalBounds().withTrimmedTop(24).withTrimmedBottom(7);
    readout_ = {};
    if (area.getHeight() >= 130)
        readout_ = area.removeFromBottom(16);
    if (mute_ != nullptr)
    {
        mute_->setBounds(area.removeFromBottom(18).withSizeKeepingCentre(34, 18));
        area.removeFromBottom(4);
    }
    area = area.withSizeKeepingCentre(48, area.getHeight());
    fader_->setBounds(area.removeFromLeft(26));
    area = area.reduced(0, juce::roundToInt(kCapHeight * 0.5f));
    meters_[1].setBounds(area.removeFromRight(7));
    area.removeFromRight(2);
    meters_[0].setBounds(area.removeFromRight(7));
}

void ChainStrip::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.line);
    g.fillRect(isOutput_ ? 0 : getWidth() - 1, 0, 1, getHeight());
    g.setColour(palette.text);
    g.setFont(Theme::uiFont(12.5f));
    g.drawText(isOutput_ ? "Output" : "Input", 0, 4, getWidth(), 20, juce::Justification::centred, false);
    if (!readout_.isEmpty())
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(11.0f));
        g.drawText(decibelText(fader_->getValue()), readout_, juce::Justification::centred, false);
    }
}

} // namespace toanjam
