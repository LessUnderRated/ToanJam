#include "plugins/PluginPicker.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

PluginPicker::PluginPicker(PluginLibrary& library, Chosen chosen) : library_(library), chosen_(std::move(chosen))
{
    search_.setTextToShowWhenEmpty("Search plugins", juce::Colours::grey);
    search_.setTitle("Search plugins");
    search_.setFont(Theme::uiFont(14.0f));
    search_.setJustification(juce::Justification::centredLeft);
    search_.setIndents(10, 0);
    search_.onTextChange = [this] { search(search_.getText()); };
    search_.addKeyListener(this);
    list_.setModel(this);
    list_.setRowHeight(30);
    list_.setTitle("Plugins");
    scan_.onClick = [this] { library_.startScan(); };
    addAndMakeVisible(search_);
    addAndMakeVisible(list_);
    addChildComponent(scan_);
    library_.addListener(this);
    setSize(330, 340);
    libraryChanged();
}

PluginPicker::~PluginPicker()
{
    library_.removeListener(this);
    search_.removeKeyListener(this);
    list_.setModel(nullptr);
}

void PluginPicker::show(PluginLibrary& library, juce::Component& owner, juce::Rectangle<int> screenArea, Chosen chosen)
{
    auto* window = owner.getTopLevelComponent();
    auto& box = juce::CallOutBox::launchAsynchronously(std::make_unique<PluginPicker>(library, std::move(chosen)),
                                                       window->getLocalArea(nullptr, screenArea), window);
    box.setArrowSize(8.0f);
}

void PluginPicker::visibilityChanged()
{
    if (isShowing())
        search_.grabKeyboardFocus();
}

void PluginPicker::libraryChanged()
{
    library_.isScanning() ? startTimerHz(5) : stopTimer();
    search(search_.getText());
}

void PluginPicker::search(const juce::String& text)
{
    const auto words = juce::StringArray::fromTokens(text.trim(), " ", "");
    std::vector<juce::PluginDescription> found;
    for (const auto& plugin : library_.plugins())
    {
        const auto& description = plugin.description;
        const auto all = description.name + " " + description.manufacturerName + " " + description.category;
        if (plugin.enabled && !plugin.missing
            && std::all_of(words.begin(), words.end(), [&](const auto& word) { return all.containsIgnoreCase(word); }))
            found.push_back(description);
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b)
    { return a.isInstrument != b.isInstrument ? b.isInstrument : a.name.compareNatural(b.name) < 0; });

    rows_.clear();
    for (const auto& description : found)
    {
        if (rows_.empty() || rows_.back().plugin.isInstrument != description.isInstrument)
            rows_.push_back({ description.isInstrument ? "Instruments" : "Effects", {} });
        rows_.back().plugin.isInstrument = description.isInstrument;
        rows_.push_back({ {}, description });
    }
    const auto nothingKnown = library_.plugins().empty();
    list_.setVisible(!rows_.empty());
    scan_.setVisible(nothingKnown && !library_.isScanning());
    list_.updateContent();
    list_.selectRow(rows_.empty() ? -1 : 1);
    repaint();
}

juce::StringArray PluginPicker::visibleNames() const
{
    juce::StringArray names;
    for (const auto& row : rows_)
        if (row.heading.isEmpty())
            names.add(row.plugin.name);
    return names;
}

void PluginPicker::step(int direction)
{
    auto row = list_.getSelectedRow() + direction;
    if (juce::isPositiveAndBelow(row, getNumRows()) && rows_[static_cast<std::size_t>(row)].heading.isNotEmpty())
        row += direction;
    if (juce::isPositiveAndBelow(row, getNumRows()))
        list_.selectRow(row);
}

bool PluginPicker::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        step(key == juce::KeyPress::downKey ? 1 : -1);
    else if (key == juce::KeyPress::returnKey)
        choose(list_.getSelectedRow());
    else
        return false;
    return true;
}

void PluginPicker::choose(int row)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()) || rows_[static_cast<std::size_t>(row)].heading.isNotEmpty())
        return;
    // Closing the box deletes this component, so take what is still needed first.
    const auto plugin = rows_[static_cast<std::size_t>(row)].plugin;
    const auto chosen = chosen_;
    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
        box->dismiss();
    chosen(plugin);
}

void PluginPicker::paint(juce::Graphics& g)
{
    if (!rows_.empty())
        return;
    const auto& palette = Theme::of(*this);
    g.setColour(palette.muted);
    g.setFont(Theme::uiFont(13.0f));
    const auto progress = library_.progress();
    const auto text = library_.isScanning() ? "Looking for plugins, " + juce::String(progress.done) + " of " + juce::String(progress.total)
                      : library_.plugins().empty() ? juce::String("No plugins found yet")
                                                   : juce::String("No plugin matches");
    g.drawText(text, getLocalBounds().withTrimmedTop(110).withHeight(24), juce::Justification::centred, true);
}

void PluginPicker::resized()
{
    auto area = getLocalBounds().reduced(8);
    search_.setBounds(area.removeFromTop(30));
    area.removeFromTop(6);
    list_.setBounds(area);
    scan_.setBounds(getLocalBounds().withTrimmedTop(144).withHeight(28).withSizeKeepingCentre(150, 28));
}

void PluginPicker::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto& palette = Theme::of(*this);
    const auto& [heading, plugin] = rows_[static_cast<std::size_t>(row)];
    auto area = juce::Rectangle<int>(width, height).reduced(10, 0);
    if (heading.isNotEmpty())
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(11.5f, true));
        g.drawText(heading, area.withTrimmedTop(6), juce::Justification::centredLeft, false);
        return;
    }
    if (selected)
    {
        g.setColour(palette.accent);
        g.fillRoundedRectangle(juce::Rectangle<int>(width, height).reduced(2, 1).toFloat(), 5.0f);
    }
    g.setColour(selected ? palette.onAccent : palette.muted);
    g.setFont(Theme::uiFont(12.0f));
    const auto maker = area.removeFromRight(110);
    g.drawText(plugin.manufacturerName, maker, juce::Justification::centredRight, true);
    g.setColour(selected ? palette.onAccent : palette.text);
    g.setFont(Theme::uiFont(13.5f));
    g.drawText(plugin.name, area.withTrimmedRight(8), juce::Justification::centredLeft, true);
}

} // namespace toanjam
