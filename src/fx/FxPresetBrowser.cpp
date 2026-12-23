#include "fx/FxPresetBrowser.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kRowHeight = 38;
constexpr int kSearchHeight = 30;
constexpr int kPadding = 10;
constexpr const char* kOwn = "Yours";
} // namespace

FxPresetBrowser::FxPresetBrowser(FxSession& session) : session_(session)
{
    search_.setTextToShowWhenEmpty("Search presets", Theme::of(*this).muted);
    search_.setFont(Theme::uiFont(13.5f));
    search_.setIndents(8, 6);
    search_.setTitle("Search presets");
    search_.addListener(this);
    search_.addKeyListener(this);
    list_.setRowHeight(kRowHeight);
    list_.setTitle("Presets");
    addAndMakeVisible(search_);
    addAndMakeVisible(list_);
    setSize(360, 420);
    filter(); // last, so the list can scroll to the loaded preset
}

void FxPresetBrowser::setSearch(const juce::String& text)
{
    search_.setText(text, false);
    filter();
}

FxPresetBrowser::~FxPresetBrowser() { search_.removeKeyListener(this); }

void FxPresetBrowser::visibilityChanged()
{
    if (isShowing())
        search_.grabKeyboardFocus();
}

int FxPresetBrowser::numResults() const
{
    return static_cast<int>(std::count_if(rows_.begin(), rows_.end(), [](const Row& row) { return row.name.isNotEmpty(); }));
}

// Every word has to be somewhere in the name, the note or the group.
void FxPresetBrowser::filter()
{
    const auto words = juce::StringArray::fromTokens(search_.getText(), false);
    rows_.clear();
    for (const juce::String group : { kOwn, "Guitar", "Bass" })
    {
        const auto start = rows_.size();
        for (const auto& entry : session_.library().entries())
        {
            const auto& preset = entry.preset;
            if ((entry.isFactory() ? preset.instrument : juce::String(kOwn)) != group)
                continue;
            const auto text = preset.name + " " + preset.note + " " + preset.instrument + " " + group;
            if (std::all_of(words.begin(), words.end(), [&](const juce::String& word) { return text.containsIgnoreCase(word); }))
                rows_.push_back({ {}, preset.name, preset.note });
        }
        if (rows_.size() > start)
            rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(start), Row { group, {}, {} });
    }
    list_.setVisible(!rows_.empty());
    list_.updateContent();
    list_.deselectAllRows();
    for (int i = 0; i < getNumRows(); ++i)
        if (rows_[static_cast<std::size_t>(i)].name.isNotEmpty() && rows_[static_cast<std::size_t>(i)].name == session_.presetName())
            list_.selectRow(i);
    repaint();
}

juce::String FxPresetBrowser::getNameForRow(int row)
{
    if (row < 0 || row >= getNumRows())
        return {};
    const auto& r = rows_[static_cast<std::size_t>(row)];
    return r.heading + r.name;
}

void FxPresetBrowser::selectedRowsChanged(int row)
{
    if (row >= 0 && row < getNumRows() && rows_[static_cast<std::size_t>(row)].name.isNotEmpty())
        session_.load(rows_[static_cast<std::size_t>(row)].name);
}

void FxPresetBrowser::step(int direction)
{
    const auto count = getNumRows();
    auto row = list_.getSelectedRow();
    if (row < 0)
        row = direction > 0 ? -1 : count;
    do
        row += direction;
    while (row >= 0 && row < count && rows_[static_cast<std::size_t>(row)].name.isEmpty());
    if (row >= 0 && row < count)
        list_.selectRow(row);
}

bool FxPresetBrowser::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    if (key != juce::KeyPress::upKey && key != juce::KeyPress::downKey)
        return false;
    step(key == juce::KeyPress::downKey ? 1 : -1);
    return true;
}

// With a search typed and nothing chosen, Return takes the first result.
void FxPresetBrowser::finish()
{
    if (list_.getSelectedRow() < 0)
        step(1);
    if (onDone)
        onDone();
    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
        box->dismiss();
}

void FxPresetBrowser::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row >= getNumRows())
        return;
    const auto& palette = Theme::of(*this);
    const auto& r = rows_[static_cast<std::size_t>(row)];
    auto area = juce::Rectangle<int>(0, 0, width, height).reduced(10, 3);
    if (r.name.isEmpty())
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(12.0f, true));
        g.drawText(r.heading, area.withTrimmedTop(8), juce::Justification::bottomLeft, false);
        return;
    }
    if (selected)
    {
        g.setColour(palette.accent);
        g.fillRoundedRectangle(juce::Rectangle<int>(0, 0, width, height).reduced(2, 1).toFloat(), 5.0f);
    }
    g.setColour(selected ? palette.onAccent : palette.text);
    g.setFont(Theme::uiFont(13.0f, selected));
    g.drawText(r.name, area.removeFromTop(area.getHeight() / 2 + 1), juce::Justification::centredLeft, true);
    g.setColour(selected ? palette.onAccent : palette.muted);
    g.setFont(Theme::uiFont(11.0f));
    g.drawText(r.note, area, juce::Justification::centredLeft, true);
}

void FxPresetBrowser::paint(juce::Graphics& g)
{
    if (rows_.empty())
    {
        const auto& palette = Theme::of(*this);
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(13.0f));
        g.drawText("No preset matches \"" + search_.getText() + "\"", list_.getBounds(), juce::Justification::centred, true);
    }
}

void FxPresetBrowser::resized()
{
    auto area = getLocalBounds().reduced(kPadding);
    search_.setBounds(area.removeFromTop(kSearchHeight));
    area.removeFromTop(8);
    list_.setBounds(area);
}

} // namespace toanjam
