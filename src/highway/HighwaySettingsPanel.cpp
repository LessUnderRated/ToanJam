#include "highway/HighwaySettingsPanel.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kWidth = 320;
constexpr int kRowHeight = 30;
constexpr int kGroupGap = 14;
constexpr int kMargin = 16;
constexpr int kLabelWidth = 128;
constexpr int kValueWidth = 46;

// Buttons side by side of which exactly one is on.
class ChoiceBar final : public juce::Component
{
public:
    std::function<void(int)> onPick;

    explicit ChoiceBar(const juce::StringArray& names)
    {
        for (int i = 0; i < names.size(); ++i)
        {
            auto* button = buttons_.add(new juce::TextButton(names[i]));
            button->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0)
                                      | (i + 1 < names.size() ? juce::Button::ConnectedOnRight : 0));
            button->onClick = [this, i] { onPick(i); };
            addAndMakeVisible(button);
        }
    }

    void show(int picked)
    {
        for (int i = 0; i < buttons_.size(); ++i)
            buttons_[i]->setToggleState(i == picked, juce::dontSendNotification);
    }

    void resized() override
    {
        for (int i = 0; i < buttons_.size(); ++i)
            buttons_[i]->setBounds(getWidth() * i / buttons_.size(), 0,
                                   getWidth() * (i + 1) / buttons_.size() - getWidth() * i / buttons_.size(), getHeight());
    }

private:
    juce::OwnedArray<juce::TextButton> buttons_;
};
} // namespace

HighwaySettingsPanel::HighwaySettingsPanel(const HighwaySettings& settings)
    : settings_(settings)
{
    addChoice("Look", &HighwaySettings::look, { "Stage", "Lane" });
    addChoice("Camera height", &HighwaySettings::cameraHeight, { "Low", "High" });
    addSlider("Notes open", &HighwaySettings::revealSeconds, HighwaySettings::kMinReveal, HighwaySettings::kMaxReveal, true);
    addSlider("Note transparency", &HighwaySettings::noteTransparency, 0.0f, HighwaySettings::kMaxTransparency, false);
    addSlider("String transparency", &HighwaySettings::stringTransparency, 0.0f, HighwaySettings::kMaxTransparency, false);
    addSwitch("Left-handed", &HighwaySettings::leftHanded);
    addSwitch("Low string at the bottom", &HighwaySettings::lowStringAtBottom);
    addChoice("Camera moves", &HighwaySettings::camera, { "Never", "With the hand" });
    rows_.back().startsGroup = true;
    addSlider("Notes visible", &HighwaySettings::visibleSeconds, HighwaySettings::kMinSeconds, HighwaySettings::kMaxSeconds, true);
    addChoice("Background", &HighwaySettings::backdrop, { "Stars", "Snow", "None" });
    rows_.back().startsGroup = true;
    addChoice("Glow", &HighwaySettings::glow, { "None", "Soft" });
    addSwitch("Colour-blind safe colours", &HighwaySettings::colourBlindPalette);
    addSwitch("Show the other guitar", &HighwaySettings::ghostNotes);
    addSlider("Grid brightness", &HighwaySettings::gridBrightness, 0.0f, 2.0f, false);
    rows_.back().startsGroup = true;
    addSlider("String brightness", &HighwaySettings::stringBrightness, 0.0f, 2.0f, false);

    resetButton_.onClick = [this]
    {
        settings_ = {};
        refresh();
        changed();
    };
    addAndMakeVisible(resetButton_);

    refresh();
    auto height = 2 * kMargin + kGroupGap + kRowHeight;
    for (const auto& row : rows_)
        height += kRowHeight + (row.startsGroup ? kGroupGap : 0);
    setSize(kWidth, height);
}

HighwaySettingsPanel::~HighwaySettingsPanel() = default;

HighwaySettingsPanel::Row& HighwaySettingsPanel::addRow(const juce::String& label, std::unique_ptr<juce::Component> control,
                                                       std::function<void()> refreshRow)
{
    addAndMakeVisible(*control);
    control->setTitle(label);
    rows_.push_back({ label, std::move(control), std::move(refreshRow), {}, false, {} });
    return rows_.back();
}

template <typename Value>
void HighwaySettingsPanel::addChoice(const juce::String& label, Value HighwaySettings::*field, const juce::StringArray& names)
{
    auto bar = std::make_unique<ChoiceBar>(names);
    bar->onPick = [this, field](int picked)
    {
        settings_.*field = static_cast<Value>(picked);
        refresh();
        changed();
    };
    auto refreshRow = [this, field, control = bar.get()] { control->show(static_cast<int>(settings_.*field)); };
    addRow(label, std::move(bar), std::move(refreshRow));
}

void HighwaySettingsPanel::addSwitch(const juce::String& label, bool HighwaySettings::*field)
{
    auto toggle = std::make_unique<juce::ToggleButton>(label);
    toggle->onClick = [this, field, control = toggle.get()]
    {
        settings_.*field = control->getToggleState();
        changed();
    };
    auto refreshRow = [this, field, control = toggle.get()]
    { control->setToggleState(settings_.*field, juce::dontSendNotification); };
    addRow(label, std::move(toggle), std::move(refreshRow)).label.clear(); // the switch writes it itself
}

void HighwaySettingsPanel::addSlider(const juce::String& label, float HighwaySettings::*field, float low, float high, bool seconds)
{
    auto slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
    slider->getProperties().set("compactSeek", true);
    slider->setRange(low, high, seconds ? 0.1 : 0.05);
    slider->setDoubleClickReturnValue(true, HighwaySettings {}.*field);
    slider->onValueChange = [this, field, control = slider.get()]
    {
        settings_.*field = static_cast<float>(control->getValue());
        repaint();
        changed();
    };
    auto refreshRow = [this, field, control = slider.get()] { control->setValue(settings_.*field, juce::dontSendNotification); };
    addRow(label, std::move(slider), std::move(refreshRow)).value = [this, field, seconds]
    {
        const auto value = settings_.*field;
        return seconds ? juce::String(value, 1) + " s" : juce::String(juce::roundToInt(value * 100.0f)) + "%";
    };
}

void HighwaySettingsPanel::setSettings(const HighwaySettings& settings)
{
    settings_ = settings;
    refresh();
}

void HighwaySettingsPanel::changed()
{
    if (onChange)
        onChange(settings_);
}

void HighwaySettingsPanel::refresh()
{
    for (const auto& row : rows_)
        row.refresh();
    repaint();
}

void HighwaySettingsPanel::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setFont(Theme::uiFont(13.0f));
    for (const auto& row : rows_)
    {
        g.setColour(palette.text);
        g.drawText(row.label, row.bounds, juce::Justification::centredLeft);
        if (row.value)
        {
            g.setColour(palette.muted);
            g.drawText(row.value(), row.bounds, juce::Justification::centredRight);
        }
        if (row.startsGroup)
        {
            g.setColour(palette.line);
            g.fillRect(row.bounds.getX(), row.bounds.getY() - kGroupGap / 2, row.bounds.getWidth(), 1);
        }
    }
}

void HighwaySettingsPanel::resized()
{
    auto area = getLocalBounds().reduced(kMargin);
    for (auto& row : rows_)
    {
        if (row.startsGroup)
            area.removeFromTop(kGroupGap);
        row.bounds = area.removeFromTop(kRowHeight);
        auto control = row.bounds;
        if (row.label.isNotEmpty())
            control.removeFromLeft(kLabelWidth);
        if (row.value)
            control.removeFromRight(kValueWidth);
        row.control->setBounds(dynamic_cast<ChoiceBar*>(row.control.get()) != nullptr ? control.reduced(0, 2) : control);
    }
    area.removeFromTop(kGroupGap);
    resetButton_.setBounds(area.removeFromTop(kRowHeight));
}

} // namespace toanjam
