#include "app/HeaderBar.h"

#include "app/Commands.h"
#include "app/Theme.h"

namespace toanjam
{

// Output meter with the master volume handle on top of it.
class HeaderBar::LevelControl final : public juce::Component,
                                      public juce::SettableTooltipClient
{
public:
    explicit LevelControl(TransportEngine& transport) : transport_(transport)
    {
        setTooltip("Master volume. Double-click to reset");
        setTitle("Master volume");
    }

    void update()
    {
        const auto peak = juce::jmax(transport_.consumeOutputPeak(), level_ * 0.86f);
        const auto gain = transport_.getChannel(ChannelId::master).gain;
        if (std::abs(peak - level_) > 0.002f || ! juce::exactlyEqual(gain, gain_))
        {
            level_ = peak;
            gain_ = gain;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const auto track = trackArea();
        g.setColour(palette.background);
        g.fillRoundedRectangle(track, 3.0f);

        const auto decibels = juce::Decibels::gainToDecibels(level_, -60.0f);
        const auto lit = track.withWidth(track.getWidth() * juce::jlimit(0.0f, 1.0f, (decibels + 60.0f) / 60.0f));
        g.setColour(decibels > -1.0f ? palette.record : palette.accent);
        g.fillRoundedRectangle(lit, 3.0f);

        g.setColour(palette.text);
        g.fillRoundedRectangle(juce::Rectangle<float>(5.0f, 18.0f)
                                   .withCentre({ track.getX() + track.getWidth() * gain_ / kMaxGain, track.getCentreY() }), 2.0f);
    }

    void mouseDown(const juce::MouseEvent& event) override { mouseDrag(event); }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        const auto track = trackArea();
        setGain(kMaxGain * (event.position.x - track.getX()) / track.getWidth());
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { setGain(1.0f); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        setGain(gain_ + wheel.deltaY * 0.25f);
    }

private:
    static constexpr float kMaxGain = 1.5f;

    juce::Rectangle<float> trackArea() const
    {
        return getLocalBounds().toFloat().reduced(4.0f, 0.0f).withSizeKeepingCentre(static_cast<float>(getWidth()) - 8.0f, 6.0f);
    }

    void setGain(float gain)
    {
        auto channel = transport_.getChannel(ChannelId::master);
        channel.gain = juce::jlimit(0.0f, kMaxGain, gain);
        transport_.setChannel(ChannelId::master, channel);
        update();
    }

    TransportEngine& transport_;
    float level_ = 0.0f;
    float gain_ = -1.0f;
};

HeaderBar::HeaderBar(SongDocument& document, TransportEngine& transport, juce::ApplicationCommandManager& commands)
    : document_(document)
    , display_(document, transport)
    , level_(std::make_unique<LevelControl>(transport))
{
    const auto add = [&](auto& list, Icon icon, const juce::String& tip, juce::CommandID command)
    {
        auto button = std::make_unique<IconButton>(icon, tip);
        button->setCommandToTrigger(&commands, command, true);
        addAndMakeVisible(*button);
        list.push_back(std::move(button));
    };
    add(fileButtons_, Icon::library, "Library", fileLibrary);
    add(fileButtons_, Icon::open, "Open", fileOpen);
    add(fileButtons_, Icon::save, "Save", fileSave);
    add(fileButtons_, Icon::undo, "Undo", editUndo);
    add(fileButtons_, Icon::redo, "Redo", editRedo);
    add(fileButtons_, Icon::tuner, "Tuner", toolsTuner);
    add(modeButtons_, Icon::edit, "Edit", viewEditor);
    add(modeButtons_, Icon::measure, "One measure at a time", viewMeasure);
    add(modeButtons_, Icon::view, "Read", viewReader);
    add(modeButtons_, Icon::sheet, "Tabs and chords", viewSheet);
    add(modeButtons_, Icon::highway, "3D", view3D);
    for (auto& button : modeButtons_)
        button->setFilledWhenOn(true);
    optionsButton_.setCommandToTrigger(&commands, viewHighwayOptions, true);
    addAndMakeVisible(optionsButton_);

    title_.setFont(Theme::uiFont(15.0f, true));
    artist_.setFont(Theme::uiFont(12.5f));
    for (auto* label : { &title_, &artist_ })
    {
        label->setBorderSize({});
        label->setMinimumHorizontalScale(0.8f);
        addAndMakeVisible(*label);
    }

    trackBox_.setTitle("Track");
    trackBox_.setTooltip("Track to show");
    trackBox_.onChange = [this]
    {
        if (const auto id = trackBox_.getSelectedId(); id > 0)
            document_.setActiveTrackIndex(static_cast<std::size_t>(id - 1));
    };
    addAndMakeVisible(trackBox_);
    addAndMakeVisible(display_);
    addAndMakeVisible(*level_);
    refreshSong();
}

HeaderBar::~HeaderBar() = default;

void HeaderBar::refreshSong()
{
    const auto song = document_.song();
    title_.setText((document_.isModified() ? "* " : "") + juce::String(juce::CharPointer_UTF8(song->title.c_str())),
                   juce::dontSendNotification);
    artist_.setText(juce::CharPointer_UTF8(song->artist.c_str()), juce::dontSendNotification);

    trackBox_.clear(juce::dontSendNotification);
    for (std::size_t i = 0; i < song->tracks.size(); ++i)
    {
        juce::String name(juce::CharPointer_UTF8(song->tracks[i].name.c_str()));
        trackBox_.addItem(name.isNotEmpty() ? name : "Track " + juce::String(i + 1), static_cast<int>(i) + 1);
    }
    trackBox_.setSelectedId(static_cast<int>(document_.activeTrackIndex()) + 1, juce::dontSendNotification);
    trackBox_.setEnabled(!song->tracks.empty());
}

void HeaderBar::update()
{
    display_.update();
    level_->update();
}

void HeaderBar::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.raised);
    g.fillRoundedRectangle(modeButtons_.front()->getBounds().getUnion(modeButtons_.back()->getBounds()).toFloat(), 5.0f);
    g.setColour(palette.line);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

void HeaderBar::resized()
{
    auto area = getLocalBounds().reduced(8, 7).withTrimmedBottom(1);
    for (auto& button : fileButtons_)
        button->setBounds(area.removeFromLeft(34));
    for (auto it = modeButtons_.rbegin(); it != modeButtons_.rend(); ++it)
        (*it)->setBounds(area.removeFromRight(40));
    area.removeFromRight(6);
    optionsButton_.setBounds(area.removeFromRight(34));

    // The readout stays centred until the window is too narrow for it.
    const auto width = 190;
    auto centre = getLocalBounds().withSizeKeepingCentre(width, area.getHeight());
    if (getWidth() < 1100)
        centre.setX(area.getRight() - width - 8 - (getWidth() < 900 ? 0 : 128));
    display_.setBounds(centre.withY(area.getY()));

    area.removeFromLeft(12);
    auto right = area.withLeft(centre.getRight() + 14).withTrimmedRight(10);
    level_->setBounds(right.withWidth(juce::jlimit(0, 160, right.getWidth())));

    auto left = area.withRight(centre.getX() - 12);
    trackBox_.setBounds(left.removeFromRight(juce::jlimit(90, 150, left.getWidth() / 3)).withSizeKeepingCentre(
        juce::jlimit(90, 150, (area.withRight(centre.getX() - 12).getWidth()) / 3), 28));
    left.removeFromRight(10);
    title_.setBounds(left.removeFromTop(left.getHeight() / 2 + 1));
    artist_.setBounds(left);
}

} // namespace toanjam
