#include "app/Preferences.h"

#include "app/ColourButton.h"
#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kListWidth = 170;
constexpr int kMaxPageWidth = 560;
} // namespace

Preferences::Preferences()
{
    list_.setModel(this);
    list_.setRowHeight(34);
    list_.setTitle("Pages");
    addAndMakeVisible(list_);
    setSize(760, 520);
}

Preferences::~Preferences()
{
    list_.setModel(nullptr);
}

void Preferences::addPage(const juce::String& name, std::unique_ptr<juce::Component> page)
{
    addChildComponent(*page);
    pages_.push_back({ name, std::move(page) });
    list_.updateContent();
    resized();
    if (pages_.size() == 1)
        list_.selectRow(0);
}

void Preferences::showPage(const juce::String& name)
{
    for (int i = 0; i < getNumRows(); ++i)
        if (pages_[static_cast<std::size_t>(i)].name == name)
            showPage(i);
}

void Preferences::selectedRowsChanged(int row)
{
    for (int i = 0; i < getNumRows(); ++i)
        pages_[static_cast<std::size_t>(i)].component->setVisible(i == row);
}

void Preferences::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto& palette = Theme::of(*this);
    if (selected)
    {
        g.setColour(palette.raised);
        g.fillRoundedRectangle(juce::Rectangle<int>(width, height).reduced(6, 2).toFloat(), 5.0f);
    }
    g.setColour(selected ? palette.text : palette.muted);
    g.setFont(Theme::uiFont(14.0f, selected));
    g.drawText(pages_[static_cast<std::size_t>(row)].name, 18, 0, width - 24, height, juce::Justification::centredLeft);
}

void Preferences::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.background);
    g.fillRect(getLocalBounds().removeFromLeft(kListWidth));
}

void Preferences::resized()
{
    auto area = getLocalBounds();
    list_.setBounds(area.removeFromLeft(kListWidth).withTrimmedTop(10));
    area.reduce(28, 22);
    for (auto& page : pages_)
        page.component->setBounds(area);
}

std::unique_ptr<juce::Label> SettingsPage::makeLabel(const juce::String& text)
{
    auto label = std::make_unique<juce::Label>(juce::String(), text);
    label->setFont(Theme::uiFont(14.0f));
    label->setBorderSize({});
    return label;
}

void SettingsPage::add(Row row)
{
    if (row.label != nullptr)
        addAndMakeVisible(*row.label);
    if (row.control != nullptr)
        addAndMakeVisible(*row.control);
    rows_.push_back(std::move(row));
    resized();
}

void SettingsPage::addHeading(const juce::String& text)
{
    add({ nullptr, std::make_unique<juce::GroupComponent>(juce::String(), text), rows_.empty() ? 34 : 50, 0 });
}

void SettingsPage::addSwitch(const juce::String& text, bool on, std::function<void(bool)> changed)
{
    auto toggle = std::make_unique<juce::ToggleButton>(text);
    toggle->setToggleState(on, juce::dontSendNotification);
    toggle->onClick = [button = toggle.get(), changed = std::move(changed)] { changed(button->getToggleState()); };
    add({ nullptr, std::move(toggle) });
}

void SettingsPage::addChoice(const juce::String& text, const juce::StringArray& choices, int selected,
                             std::function<void(int)> changed)
{
    auto box = std::make_unique<juce::ComboBox>(text);
    box->addItemList(choices, 1);
    box->setSelectedItemIndex(selected, juce::dontSendNotification);
    box->setTitle(text);
    box->onChange = [choice = box.get(), changed = std::move(changed)] { changed(choice->getSelectedItemIndex()); };
    add({ makeLabel(text), std::move(box), 36, 190 });
}

void SettingsPage::addButton(const juce::String& text, const juce::String& name, std::function<void()> clicked)
{
    auto button = std::make_unique<juce::TextButton>(name);
    button->onClick = std::move(clicked);
    add({ makeLabel(text), std::move(button), 36, 190 });
}

void SettingsPage::addColour(const juce::String& text, juce::Colour colour, juce::Colour original, std::function<void(juce::Colour)> changed)
{
    add({ makeLabel(text), std::make_unique<ColourButton>(text, colour, original, std::move(changed)), 36, 190 });
}

void SettingsPage::addText(const juce::String& text)
{
    auto label = makeLabel(text);
    label->setJustificationType(juce::Justification::topLeft);
    label->setMinimumHorizontalScale(1.0f);
    const auto lines = juce::StringArray::fromLines(text).size();
    add({ std::move(label), nullptr, 8 + 20 * lines, 0 });
}

void SettingsPage::resized()
{
    auto area = getLocalBounds();
    area.setWidth(juce::jmin(area.getWidth(), kMaxPageWidth));
    for (auto& row : rows_)
    {
        auto line = area.removeFromTop(row.height);
        if (dynamic_cast<juce::GroupComponent*>(row.control.get()) != nullptr)
            line = line.removeFromBottom(30); // space above a heading, not below
        if (row.controlWidth > 0)
            row.control->setBounds(line.removeFromRight(row.controlWidth).reduced(0, 4));
        else if (row.control != nullptr)
            row.control->setBounds(line);
        if (row.label != nullptr)
            row.label->setBounds(line);
    }
}

} // namespace toanjam
