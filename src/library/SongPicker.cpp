#include "library/SongPicker.h"

#include "app/Theme.h"

namespace toanjam
{

SongPicker::SongPicker(std::vector<Choice> choices, std::function<void(std::size_t)> chosen)
    : choices_(std::move(choices))
    , chosen_(std::move(chosen))
{
    search_.setTextToShowWhenEmpty("Search title or artist", juce::Colours::grey);
    search_.setFont(Theme::uiFont(15.0f));
    search_.setJustification(juce::Justification::centredLeft);
    search_.setIndents(10, 0);
    search_.onTextChange = [this] { search(search_.getText()); };
    search_.onReturnKey = [this] { open(juce::jmax(0, list_.getSelectedRow())); };
    openButton_.onClick = [this] { open(list_.getSelectedRow()); };
    list_.setModel(this);
    list_.setRowHeight(44);
    list_.setTitle("Songs");

    addAndMakeVisible(search_);
    addAndMakeVisible(list_);
    addAndMakeVisible(openButton_);
    setSize(460, 480);
    search({});
}

SongPicker::~SongPicker()
{
    list_.setModel(nullptr);
}

void SongPicker::show(const juce::String& archiveName, std::vector<Choice> choices, juce::Component& owner,
                      std::function<void(std::size_t)> chosen)
{
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = archiveName;
    options.dialogBackgroundColour = Theme::of(owner).surface;
    options.content.setOwned(new SongPicker(std::move(choices), std::move(chosen)));
    options.componentToCentreAround = &owner;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

void SongPicker::search(const juce::String& text)
{
    const auto words = juce::StringArray::fromTokens(text.trim(), " ", "");
    rows_.clear();
    for (std::size_t i = 0; i < choices_.size(); ++i)
    {
        const auto all = choices_[i].title + " " + choices_[i].artist;
        if (std::all_of(words.begin(), words.end(), [&](const auto& word) { return all.containsIgnoreCase(word); }))
            rows_.push_back(i);
    }
    list_.updateContent();
    list_.selectRow(0);
    list_.repaint();
    openButton_.setEnabled(!rows_.empty());
}

void SongPicker::open(int row)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    // Closing the window deletes this component, so take what is still needed first.
    const auto index = rows_[static_cast<std::size_t>(row)];
    const auto chosen = chosen_;
    if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
        window->exitModalState(0);
    chosen(index);
}

void SongPicker::paint(juce::Graphics& g)
{
    g.fillAll(Theme::of(*this).surface);
}

void SongPicker::resized()
{
    auto area = getLocalBounds().reduced(14);
    search_.setBounds(area.removeFromTop(32));
    area.removeFromTop(10);
    openButton_.setBounds(area.removeFromBottom(32).removeFromRight(100));
    area.removeFromBottom(10);
    list_.setBounds(area);
}

void SongPicker::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;

    const auto& palette = Theme::of(*this);
    const auto& choice = choices_[rows_[static_cast<std::size_t>(row)]];
    if (selected)
        g.fillAll(palette.accent);
    auto area = juce::Rectangle<int>(width, height).reduced(10, 4);
    g.setColour(selected ? palette.onAccent : palette.text);
    g.setFont(Theme::uiFont(14.0f));
    g.drawText(choice.title, area.removeFromTop(area.getHeight() / 2), juce::Justification::centredLeft);
    g.setColour(selected ? palette.onAccent : palette.muted);
    g.setFont(Theme::uiFont(12.5f));
    g.drawText(choice.artist, area, juce::Justification::centredLeft);
}

} // namespace toanjam
