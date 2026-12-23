#pragma once

#include <JuceHeader.h>

#include "library/SongLibrary.h"

namespace toanjam
{

// Searchable, sortable table of every song in the library folders.
class LibraryComponent final : public juce::Component,
                               private juce::TableListBoxModel,
                               private juce::ChangeListener
{
public:
    explicit LibraryComponent(SongLibrary& library);
    ~LibraryComponent() override;

    void setFolders(const juce::StringArray& folders); // shown only; the owner starts the scan
    void focusSearch();

    std::function<void(const juce::File&)> onOpen;
    std::function<void(const juce::StringArray&)> onFoldersChanged;
    std::function<void()> onClose;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    enum Column { titleColumn = 1, artistColumn, typeColumn, modifiedColumn };

    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell(juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void cellDoubleClicked(int row, int column, const juce::MouseEvent&) override;
    void returnKeyPressed(int row) override;
    void sortOrderChanged(int column, bool forwards) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    void refresh();
    void open(int row);
    void addFolder();
    void showFolderMenu();

    SongLibrary& library_;
    juce::StringArray folders_;
    std::vector<LibraryEntry> rows_;
    int sortColumn_ = artistColumn;
    bool sortForwards_ = true;

    juce::TextEditor search_;
    juce::Label status_;
    juce::TextButton folderButton_ { "Folders" };
    juce::TextButton closeButton_ { "Close" };
    juce::TableListBox table_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace toanjam
