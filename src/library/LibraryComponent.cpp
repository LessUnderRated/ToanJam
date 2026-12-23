#include "library/LibraryComponent.h"

#include "app/Theme.h"

namespace toanjam
{

LibraryComponent::LibraryComponent(SongLibrary& library)
    : library_(library)
{
    search_.setTextToShowWhenEmpty("Search title or artist", juce::Colours::grey);
    search_.setFont(Theme::uiFont(15.0f));
    search_.setJustification(juce::Justification::centredLeft);
    search_.setIndents(10, 0);
    search_.onTextChange = [this] { refresh(); };
    search_.onReturnKey = [this] { open(juce::jmax(0, table_.getSelectedRow())); };
    search_.onEscapeKey = [this] { if (onClose) onClose(); };
    status_.setJustificationType(juce::Justification::centredRight);
    folderButton_.onClick = [this] { showFolderMenu(); };
    closeButton_.onClick = [this] { if (onClose) onClose(); };

    auto& header = table_.getHeader();
    constexpr auto columnFlags = juce::TableHeaderComponent::visible | juce::TableHeaderComponent::resizable
        | juce::TableHeaderComponent::sortable;
    header.addColumn("Artist", artistColumn, 260, 80, -1, columnFlags);
    header.addColumn("Title", titleColumn, 380, 80, -1, columnFlags);
    header.addColumn("Type", typeColumn, 80, 50, -1, columnFlags);
    header.addColumn("Modified", modifiedColumn, 120, 80, -1, columnFlags);
    header.setStretchToFitActive(true);
    header.setSortColumnId(sortColumn_, sortForwards_);
    table_.setModel(this);
    table_.setRowHeight(28);
    table_.setHeaderHeight(28);
    table_.setTitle("Songs");

    addAndMakeVisible(search_);
    addAndMakeVisible(status_);
    addAndMakeVisible(folderButton_);
    addAndMakeVisible(closeButton_);
    addAndMakeVisible(table_);
    library_.addChangeListener(this);
    refresh();
}

LibraryComponent::~LibraryComponent()
{
    library_.removeChangeListener(this);
    table_.setModel(nullptr);
}

void LibraryComponent::setFolders(const juce::StringArray& folders)
{
    folders_ = folders;
    repaint();
}

void LibraryComponent::focusSearch()
{
    search_.grabKeyboardFocus();
    search_.selectAll();
}

void LibraryComponent::paint(juce::Graphics& g)
{
    g.fillAll(Theme::of(*this).background);
}

void LibraryComponent::paintOverChildren(juce::Graphics& g)
{
    if (!rows_.empty() || library_.isScanning())
        return;

    g.setColour(Theme::of(*this).muted);
    g.setFont(Theme::uiFont(15.0f));
    g.drawFittedText(folders_.isEmpty() ? "Add a folder with your songs to browse them here."
                                        : "No songs match.",
                     table_.getBounds().withTrimmedTop(60).removeFromTop(40), juce::Justification::centred, 2);
}

void LibraryComponent::resized()
{
    auto area = getLocalBounds().reduced(16, 12);
    auto top = area.removeFromTop(32);
    closeButton_.setBounds(top.removeFromRight(70));
    top.removeFromRight(8);
    folderButton_.setBounds(top.removeFromRight(80));
    top.removeFromRight(8);
    status_.setBounds(top.removeFromRight(170));
    search_.setBounds(top);
    area.removeFromTop(10);
    table_.setBounds(area);
}

bool LibraryComponent::keyPressed(const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey || !onClose)
        return false;
    onClose();
    return true;
}

int LibraryComponent::getNumRows()
{
    return static_cast<int>(rows_.size());
}

void LibraryComponent::paintRowBackground(juce::Graphics& g, int row, int, int, bool selected)
{
    const auto& palette = Theme::of(*this);
    if (selected)
        g.fillAll(palette.accent);
    else if (row % 2 == 1)
        g.fillAll(palette.surface);
}

void LibraryComponent::paintCell(juce::Graphics& g, int row, int column, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;

    const auto& entry = rows_[static_cast<std::size_t>(row)];
    juce::String text;
    switch (column)
    {
        case titleColumn: text = entry.title; break;
        case artistColumn: text = entry.artist; break;
        case typeColumn: text = entry.file.getFileExtension().substring(1).toUpperCase(); break;
        case modifiedColumn: text = entry.modified.formatted("%Y-%m-%d"); break;
        default: break;
    }

    const auto& palette = Theme::of(*this);
    const auto secondary = column == typeColumn || column == modifiedColumn;
    g.setColour(selected ? palette.onAccent : (secondary ? palette.muted : palette.text));
    g.setFont(Theme::uiFont(14.0f));
    g.drawText(text, 8, 0, width - 12, height, juce::Justification::centredLeft);
}

void LibraryComponent::cellDoubleClicked(int row, int, const juce::MouseEvent&) { open(row); }
void LibraryComponent::returnKeyPressed(int row) { open(row); }

void LibraryComponent::sortOrderChanged(int column, bool forwards)
{
    sortColumn_ = column;
    sortForwards_ = forwards;
    refresh();
}

void LibraryComponent::changeListenerCallback(juce::ChangeBroadcaster*) { refresh(); }

void LibraryComponent::refresh()
{
    const auto selected = table_.getSelectedRow();
    const auto selectedFile = juce::isPositiveAndBelow(selected, getNumRows())
        ? rows_[static_cast<std::size_t>(selected)].file : juce::File();

    rows_ = library_.entries();
    const auto total = rows_.size();
    const auto words = juce::StringArray::fromTokens(search_.getText().trim(), " ", "");
    std::erase_if(rows_, [&](const LibraryEntry& entry)
    {
        const auto text = entry.title + " " + entry.artist;
        return std::any_of(words.begin(), words.end(), [&](const auto& word) { return !text.containsIgnoreCase(word); });
    });

    std::stable_sort(rows_.begin(), rows_.end(), [this](const LibraryEntry& a, const LibraryEntry& b)
    {
        auto order = 0;
        if (sortColumn_ == artistColumn)
            order = a.artist.compareNatural(b.artist);
        else if (sortColumn_ == typeColumn)
            order = a.file.getFileExtension().compareIgnoreCase(b.file.getFileExtension());
        else if (sortColumn_ == modifiedColumn)
            order = a.modified < b.modified ? -1 : (b.modified < a.modified ? 1 : 0);
        if (order == 0)
            order = a.title.compareNatural(b.title);
        return sortForwards_ ? order < 0 : order > 0;
    });

    status_.setText(library_.isScanning() ? "Scanning, " + juce::String(total) + " found"
                                          : juce::String(rows_.size()) + (rows_.size() == 1 ? " song" : " songs"),
                    juce::dontSendNotification);
    table_.updateContent();
    table_.deselectAllRows();
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].file == selectedFile)
            table_.selectRow(static_cast<int>(i), true);
    repaint();
}

void LibraryComponent::open(int row)
{
    if (juce::isPositiveAndBelow(row, getNumRows()) && onOpen)
        onOpen(juce::File(rows_[static_cast<std::size_t>(row)].file));
}

void LibraryComponent::addFolder()
{
    chooser_ = std::make_unique<juce::FileChooser>("Add a song folder");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this](const juce::FileChooser& fc)
                          {
                              if (!fc.getResult().isDirectory())
                                  return;
                              folders_.addIfNotAlreadyThere(fc.getResult().getFullPathName());
                              if (onFoldersChanged)
                                  onFoldersChanged(folders_);
                          });
}

void LibraryComponent::showFolderMenu()
{
    juce::PopupMenu menu;
    menu.addItem("Add folder...", [this] { addFolder(); });
    menu.addItem("Rescan", !folders_.isEmpty(), false, [this] { if (onFoldersChanged) onFoldersChanged(folders_); });
    if (!folders_.isEmpty())
        menu.addSectionHeader("Remove from library");
    for (const auto& folder : folders_)
        menu.addItem(folder, [this, folder]
        {
            folders_.removeString(folder);
            if (onFoldersChanged)
                onFoldersChanged(folders_);
        });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(folderButton_));
}

} // namespace toanjam
