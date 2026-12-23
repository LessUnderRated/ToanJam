#include "modules/MixerPanel.h"

#include <cmath>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kMinStripWidth = 92;
constexpr int kMaxStripWidth = 124;
constexpr int kNameHeight = 22;
constexpr int kReadoutHeight = 16;
constexpr float kFaderCapHeight = 11.0f;

juce::String gainText(float gain)
{
    const auto db = juce::Decibels::gainToDecibels(gain, MeterBallistics::kFloorDb);
    return db <= MeterBallistics::kFloorDb + 0.05f ? juce::String("-inf") : (db > 0.04f ? "+" : "") + juce::String(db, 1);
}

juce::String panText(double pan)
{
    const auto percent = juce::roundToInt(std::abs(pan) * 100.0);
    return percent == 0 ? juce::String("C") : (pan < 0.0 ? "L" : "R") + juce::String(percent);
}

class PanKnob final : public juce::Slider
{
public:
    PanKnob()
    {
        setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        setRange(-1.0, 1.0, 0.01);
        setDoubleClickReturnValue(true, 0.0);
        setMouseDragSensitivity(160);
        setTitle("Pan");
        textFromValueFunction = [](double v) { return panText(v); };
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const auto size = static_cast<float>(juce::jmin(getWidth(), getHeight())) - 2.0f;
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(size, size).reduced(2.0f);
        const auto centre = area.getCentre();
        const auto radius = area.getWidth() * 0.5f;
        constexpr auto sweep = juce::MathConstants<float>::pi * 0.75f;
        const auto angle = static_cast<float>(getValue()) * sweep;

        const auto arc = [&](float from, float to, juce::Colour colour)
        {
            juce::Path path;
            path.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from, to, true);
            g.setColour(colour);
            g.strokePath(path, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        arc(-sweep, sweep, palette.line.interpolatedWith(palette.muted, 0.25f));
        if (std::abs(angle) > 0.02f)
            arc(juce::jmin(0.0f, angle), juce::jmax(0.0f, angle), palette.accent);

        g.setColour(isMouseOverOrDragging() ? palette.hover : palette.raised);
        g.fillEllipse(area.reduced(4.0f));
        g.setColour(palette.text);
        g.drawLine({ centre.getPointOnCircumference(radius * 0.25f, angle), centre.getPointOnCircumference(radius - 5.0f, angle) }, 2.0f);
    }
};

class Fader final : public juce::Slider
{
public:
    Fader()
    {
        setSliderStyle(juce::Slider::LinearVertical);
        setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        setNormalisableRange({ MeterBallistics::kFloorDb, kFaderTopDb,
                               [](double, double, double position) { return static_cast<double>(faderDecibels(static_cast<float>(position))); },
                               [](double, double, double db) { return static_cast<double>(faderPosition(static_cast<float>(db))); } });
        setDoubleClickReturnValue(true, 0.0);
        setSliderSnapsToMousePosition(false);
        setTitle("Volume");
        textFromValueFunction = [](double db) { return gainText(juce::Decibels::decibelsToGain(static_cast<float>(db), MeterBallistics::kFloorDb)) + " dB"; };
    }

    float gain() const { return juce::Decibels::decibelsToGain(static_cast<float>(getValue()), MeterBallistics::kFloorDb); }
    void setGain(float gain) { setValue(juce::Decibels::gainToDecibels(gain, MeterBallistics::kFloorDb), juce::dontSendNotification); }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const auto travel = getLocalBounds().toFloat().reduced(0.0f, kFaderCapHeight * 0.5f);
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

        const auto cap = juce::Rectangle<float>(juce::jmin(26.0f, travel.getWidth()), kFaderCapHeight)
                             .withCentre({ centre, yAt(static_cast<float>(getValue())) });
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.fillRoundedRectangle(cap.translated(0.0f, 1.5f), 3.0f);
        g.setColour(palette.muted.interpolatedWith(palette.text, isMouseOverOrDragging() ? 0.8f : 0.45f).withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle(cap, 3.0f);
        g.setColour(palette.background);
        g.fillRect(cap.withSizeKeepingCentre(cap.getWidth() - 6.0f, 1.5f));
    }
};

// M and S: small, and lit in the colour that says what they do.
class StateButton final : public juce::Button
{
public:
    StateButton(const juce::String& text, const juce::String& tooltip, juce::Colour Palette::*on) : juce::Button(tooltip), text_(text), on_(on)
    {
        setClickingTogglesState(true);
        setTooltip(tooltip);
        setTitle(tooltip);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto& palette = Theme::of(*this);
        const auto on = getToggleState();
        g.setColour(on ? palette.*on_ : (highlighted ? palette.hover : palette.raised));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
        g.setColour(on ? Palette::inkOn(palette.*on_) : palette.muted);
        g.setFont(Theme::uiFont(12.0f, true));
        g.drawText(text_, getLocalBounds(), juce::Justification::centred, false);
    }

private:
    const juce::String text_;
    juce::Colour Palette::*const on_;
};
} // namespace

class MixerPanel::Strip final : public juce::Component
{
public:
    Strip(TransportEngine& transport, ChannelId id, const juce::String& name) : transport_(transport), id_(id), name_(name)
    {
        for (auto* child : std::initializer_list<juce::Component*> { &pan_, &fader_, &meter_, &mute_ })
            addAndMakeVisible(*child);
        if (id_.value != ChannelId::master)
            addAndMakeVisible(solo_);

        fader_.onValueChange = mute_.onClick = solo_.onClick = pan_.onValueChange = [this]
        {
            ChannelState state;
            state.gain = fader_.gain();
            state.pan = static_cast<float>(pan_.getValue());
            state.muted = mute_.getToggleState();
            state.solo = solo_.getToggleState();
            transport_.setChannel(id_, state);
            repaint();
        };
        readChannel();
    }

    ChannelId id() const { return id_; }
    std::function<void()> onNameClick;

    void setLook(const juce::String& name, juce::Colour colour, bool active)
    {
        if (name == name_ && colour == colour_ && active == active_)
            return;
        name_ = name;
        colour_ = colour;
        active_ = active;
        repaint();
    }

    // Follows changes made elsewhere, such as muting in the track list.
    void readChannel()
    {
        const auto state = transport_.getChannel(id_);
        const auto before = std::pair(fader_.getValue(), pan_.getValue());
        if (!fader_.isMouseButtonDown())
            fader_.setGain(state.gain);
        if (!pan_.isMouseButtonDown())
            pan_.setValue(state.pan, juce::dontSendNotification);
        mute_.setToggleState(state.muted, juce::dontSendNotification);
        solo_.setToggleState(state.solo, juce::dontSendNotification);
        if (before != std::pair(fader_.getValue(), pan_.getValue()))
            repaint();
    }

    void advanceMeter(double elapsedSec) { meter_.advance(transport_.consumePeak(id_), elapsedSec); }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedTop(3 + kNameHeight).withTrimmedBottom(6);
        area = area.withSizeKeepingCentre(kMinStripWidth - 18, area.getHeight());
        auto side = area.removeFromLeft(34);
        area.removeFromLeft(4);
        readout_ = {};
        panReadout_ = {};
        if (area.getHeight() >= 130)
        {
            readout_ = area.removeFromBottom(kReadoutHeight);
            side.removeFromBottom(kReadoutHeight);
        }
        meter_.setBounds(area.removeFromRight(8).reduced(0, juce::roundToInt(kFaderCapHeight * 0.5f)));
        fader_.setBounds(area);

        pan_.setBounds(side.removeFromTop(34));
        if (area.getHeight() >= 110)
            panReadout_ = side.removeFromTop(16);
        const auto buttonHeight = juce::jlimit(16, 22, (side.getHeight() - 4) / 2);
        if (solo_.isVisible())
        {
            solo_.setBounds(side.removeFromBottom(buttonHeight));
            side.removeFromBottom(4);
        }
        mute_.setBounds(side.removeFromBottom(buttonHeight));
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        g.fillAll(active_ ? palette.raised.interpolatedWith(palette.surface, 0.35f) : palette.surface);
        g.setColour(palette.line);
        g.fillRect(getLocalBounds().removeFromRight(1));
        g.setColour(colour_.isTransparent() ? palette.line : colour_);
        g.fillRect(getLocalBounds().removeFromTop(3).withTrimmedRight(1));

        g.setColour(active_ || colour_.isTransparent() ? palette.text : palette.text.withAlpha(0.8f));
        g.setFont(Theme::uiFont(12.5f, active_));
        g.drawText(name_, 6, 4, getWidth() - 12, kNameHeight - 2, juce::Justification::centred, true);

        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(11.0f));
        if (!readout_.isEmpty())
            g.drawText(gainText(fader_.gain()), readout_.expanded(4, 0), juce::Justification::centred, false);
        if (!panReadout_.isEmpty())
            g.drawText(panText(pan_.getValue()), panReadout_, juce::Justification::centred, false);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (event.mouseWasClicked() && onNameClick)
            onNameClick();
    }

private:
    TransportEngine& transport_;
    const ChannelId id_;
    juce::String name_;
    juce::Colour colour_;
    bool active_ = false;
    PanKnob pan_;
    Fader fader_;
    LevelMeter meter_;
    StateButton mute_ { "M", "Mute", &Palette::mute };
    StateButton solo_ { "S", "Solo", &Palette::highlight };
    juce::Rectangle<int> readout_;
    juce::Rectangle<int> panReadout_;
};

MixerPanel::MixerPanel(SongDocument& document, TransportEngine& transport) : ModulePanel(document, transport)
{
    setIdleRate(30); // live input still moves the meters
    for (const auto& [id, name] : { std::pair { ChannelId::metronome, "Metronome" }, std::pair { ChannelId::playAlong, "Play-along FX" },
                                    std::pair { ChannelId::pluginHost, "Plugin host" }, std::pair { ChannelId::backing, "Backing" } })
        channels_.push_back(std::make_unique<Strip>(transport_, id, name));
    for (auto& strip : channels_)
        strips_.addAndMakeVisible(*strip);
    master_ = std::make_unique<Strip>(transport_, ChannelId::master, "Master");

    viewport_.setViewedComponent(&strips_, false);
    viewport_.setScrollBarsShown(false, true);
    addAndMakeVisible(viewport_);
    addAndMakeVisible(*master_);
}

MixerPanel::~MixerPanel() = default;

void MixerPanel::contentChanged()
{
    const auto& tracks = document_.score()->tracks;
    if (tracks.size() != trackStrips_)
    {
        channels_.resize(channels_.size() - trackStrips_);
        trackStrips_ = tracks.size();
        for (std::size_t i = 0; i < tracks.size(); ++i)
        {
            auto strip = std::make_unique<Strip>(transport_, ChannelId::track(i), juce::String());
            strip->onNameClick = [this, i] { document_.setActiveTrackIndex(i); };
            strips_.addAndMakeVisible(*strip);
            channels_.push_back(std::move(strip));
        }
        resized();
    }
    const auto first = channels_.size() - trackStrips_;
    for (std::size_t i = 0; i < tracks.size(); ++i)
        channels_[first + i]->setLook(juce::String::fromUTF8(tracks[i].name.c_str()), Theme::of(*this).ofTrack(tracks[i].colourArgb),
                                      i == document_.activeTrackIndex());
}

void MixerPanel::frame()
{
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto elapsed = juce::jlimit(0.0, 0.25, now - std::exchange(lastFrameSec_, now));
    const auto advance = [=](Strip& strip)
    {
        strip.readChannel();
        strip.advanceMeter(elapsed);
    };
    for (auto& strip : channels_)
        advance(*strip);
    advance(*master_);
}

void MixerPanel::resized()
{
    // Strips share the width there is, and scroll once they would get too narrow to use.
    auto area = getLocalBounds();
    const auto count = static_cast<int>(channels_.size());
    const auto stripWidth = juce::jlimit(kMinStripWidth, kMaxStripWidth, area.getWidth() / (count + 1));
    const auto content = count * stripWidth;
    const auto scrolls = content > area.getWidth() - stripWidth;
    const auto height = area.getHeight() - (scrolls ? viewport_.getScrollBarThickness() : 0);
    viewport_.setBounds(area.removeFromLeft(juce::jmin(content, area.getWidth() - stripWidth)));
    master_->setBounds(area.removeFromLeft(stripWidth).withHeight(height));
    strips_.setSize(content, height);
    for (int i = 0; i < count; ++i)
        channels_[static_cast<std::size_t>(i)]->setBounds(i * stripWidth, 0, stripWidth, height);
}

} // namespace toanjam
