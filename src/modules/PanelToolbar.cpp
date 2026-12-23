#include "modules/PanelToolbar.h"

#include "app/Icons.h"
#include "app/Theme.h"
#include "modules/NoteEntry.h"
#include "modules/ScaleBox.h"

namespace toanjam
{

namespace
{
constexpr int kControlHeight = 24;
constexpr int kGap = 8;
constexpr int kGroupGap = 18;

struct DurationChoice
{
    Duration duration;
    const char* name;
};

const std::vector<DurationChoice>& durationChoices()
{
    static const std::vector<DurationChoice> choices {
        { { 1 }, "Whole" }, { { 2 }, "Half" }, { { 4 }, "Quarter" }, { { 8 }, "Eighth" }, { { 16 }, "16th" },
        { { 32 }, "32nd" }, { { 64 }, "64th" },
        { { 2, 1 }, "Dotted half" }, { { 4, 1 }, "Dotted quarter" }, { { 8, 1 }, "Dotted eighth" },
        { { 16, 1 }, "Dotted 16th" },
        { { 4, 0, 3, 2 }, "Quarter triplet" }, { { 8, 0, 3, 2 }, "Eighth triplet" }, { { 16, 0, 3, 2 }, "16th triplet" } };
    return choices;
}
} // namespace

StepButton::StepButton(bool forward, const juce::String& tooltip) : juce::Button(tooltip), forward_(forward)
{
    setTooltip(tooltip);
    setTitle(tooltip);
}

void StepButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto& palette = Theme::of(*this);
    const auto area = getLocalBounds().toFloat();
    if (highlighted || down)
    {
        g.setColour(down ? palette.line : palette.hover);
        g.fillRoundedRectangle(area, 5.0f);
    }
    const auto quarterTurn = juce::MathConstants<float>::halfPi * (forward_ ? -1.0f : 1.0f);
    g.addTransform(juce::AffineTransform::rotation(quarterTurn, area.getCentreX(), area.getCentreY()));
    drawIcon(g, Icon::chevronDown, area.withSizeKeepingCentre(18.0f, 18.0f),
             isEnabled() ? palette.text : palette.muted.withAlpha(0.5f));
}

PanelToolbar::PanelToolbar(SongDocument& document, int parts) : document_(document), parts_(parts)
{
    if (parts_ & track)
    {
        addLabelled(trackLabel_, trackBox_);
        trackBox_.setTitle("Score track");
        trackBox_.onChange = [this]
        {
            if (const auto index = trackBox_.getSelectedItemIndex(); index >= 0)
                document_.setActiveTrackIndex(static_cast<std::size_t>(index));
        };
    }
    if (parts_ & steps)
    {
        onStep = [this](int direction)
        { document_.setCursor(steppedCursor(*document_.score(), document_.cursor(), direction)); };
        for (auto* button : { &previous_, &next_ })
        {
            addAndMakeVisible(*button);
            button->setRepeatSpeed(400, 90);
            button->onClick = [this, direction = button == &next_ ? 1 : -1] { onStep(direction); };
        }
    }
    if (parts_ & duration)
    {
        addLabelled(durationLabel_, durationBox_);
        durationBox_.setTitle("Duration of new notes");
        durationBox_.setTooltip("Length of the notes you add here");
        const auto& choices = durationChoices();
        for (std::size_t i = 0; i < choices.size(); ++i)
        {
            if (i > 0 && (choices[i].duration.dots != choices[i - 1].duration.dots
                          || choices[i].duration.tupletNotes != choices[i - 1].duration.tupletNotes))
                durationBox_.addSeparator();
            durationBox_.addItem(choices[i].name, static_cast<int>(i) + 1);
        }
        durationBox_.onChange = [this]
        {
            auto values = settings_->values();
            values.entryDuration = durationChoices()[static_cast<std::size_t>(durationBox_.getSelectedId() - 1)].duration;
            settings_->set(values);
        };
    }
    if (parts_ & scale)
    {
        addLabelled(scaleLabel_, scaleBox_);
        addAndMakeVisible(rootBox_);
        rootBox_.setTitle("Scale root");
        scaleBox_.setTitle("Scale overlay");
        fillRootBox(rootBox_);
        fillScaleBox(scaleBox_);
        rootBox_.onChange = scaleBox_.onChange = [this]
        {
            auto values = settings_->values();
            values.scaleRoot = rootBox_.getSelectedId() - 1;
            values.scaleType = scaleBox_.getSelectedId() == kNoScaleId ? -1 : scaleBox_.getSelectedId() - 1;
            settings_->set(values);
        };
    }

    document_.addListener(this);
    settings_->addChangeListener(this);
    refresh();
}

PanelToolbar::~PanelToolbar()
{
    settings_->removeChangeListener(this);
    document_.removeListener(this);
}

void PanelToolbar::addLabelled(juce::Label& label, juce::Component& control)
{
    label.setFont(Theme::uiFont(13.0f));
    label.setBorderSize({});
    label.setJustificationType(juce::Justification::centredLeft);
    addChildComponent(label);
    addAndMakeVisible(control);
}

void PanelToolbar::addTool(juce::Component& tool, int width)
{
    tools_.push_back({ &tool, width });
    addAndMakeVisible(tool);
    resized();
}

void PanelToolbar::addTool(juce::ToggleButton& toggle)
{
    constexpr int switchWidth = 40;
    addTool(toggle, switchWidth + juce::roundToInt(std::ceil(
        juce::GlyphArrangement::getStringWidth(Theme::uiFont(13.0f), toggle.getButtonText()))));
}

void PanelToolbar::refresh()
{
    juce::StringArray names;
    for (const auto& scoreTrack : document_.score()->tracks)
        names.add(scoreTrack.name.empty() ? juce::String("Track ") + juce::String(names.size() + 1)
                                          : juce::String::fromUTF8(scoreTrack.name.c_str()));
    if (names != trackNames_)
    {
        trackNames_ = names;
        trackBox_.clear(juce::dontSendNotification);
        trackBox_.addItemList(names, 1);
    }
    trackBox_.setSelectedItemIndex(static_cast<int>(document_.activeTrackIndex()), juce::dontSendNotification);

    const auto& values = settings_->values();
    const auto& choices = durationChoices();
    for (std::size_t i = 0; i < choices.size(); ++i)
        if (choices[i].duration == values.entryDuration)
            durationBox_.setSelectedId(static_cast<int>(i) + 1, juce::dontSendNotification);
    rootBox_.setSelectedId(values.scaleRoot + 1, juce::dontSendNotification);
    rootBox_.setEnabled(values.scaleType >= 0);
    scaleBox_.setSelectedId(values.scaleType >= 0 ? values.scaleType + 1 : kNoScaleId, juce::dontSendNotification);
}

void PanelToolbar::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.line);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

void PanelToolbar::resized()
{
    auto area = getLocalBounds().reduced(10, 0);
    auto toolWidth = 0;
    for (const auto& tool : tools_)
        toolWidth += tool.width + kGroupGap;
    auto tools = area.removeFromRight(juce::jmax(0, toolWidth - kGroupGap));
    area.removeFromRight(kGroupGap);
    for (const auto& tool : tools_)
    {
        tool.component->setBounds(tools.removeFromLeft(tool.width).withSizeKeepingCentre(tool.width, kControlHeight));
        tools.removeFromLeft(kGroupGap);
    }

    // Captions are the first thing to go when space runs out, then the boxes narrow.
    const auto labelled = area.getWidth() >= 760;
    const auto tight = area.getWidth() < 520;
    const auto place = [&](juce::Component& component, int width)
    {
        component.setBounds(area.removeFromLeft(width).withSizeKeepingCentre(width, kControlHeight));
        area.removeFromLeft(kGap);
    };
    const auto caption = [&](juce::Label& label)
    {
        label.setVisible(labelled);
        if (labelled)
            place(label, juce::roundToInt(juce::GlyphArrangement::getStringWidth(label.getFont(), label.getText())) + 2);
    };

    if (parts_ & track)
    {
        caption(trackLabel_);
        place(trackBox_, tight ? 116 : 160);
    }
    if (parts_ & steps)
    {
        place(previous_, 26);
        area.removeFromLeft(-kGap + 2);
        place(next_, 26);
        area.removeFromLeft(kGroupGap - kGap);
    }
    if (parts_ & duration)
    {
        caption(durationLabel_);
        place(durationBox_, tight ? 96 : 122);
        area.removeFromLeft(kGroupGap - kGap);
    }
    if (parts_ & scale)
    {
        caption(scaleLabel_);
        place(rootBox_, 76);
        place(scaleBox_, juce::jlimit(90, 170, area.getWidth()));
    }
}

} // namespace toanjam
