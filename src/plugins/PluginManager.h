#pragma once

#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "plugins/PluginLibrary.h"

namespace toanjam
{

// The preferences page for plugins: the list with a switch for each, scanning, and the folders
// that are searched. Needs about 520 x 400.
class PluginManager final : public juce::Component,
                            private juce::TableListBoxModel,
                            private PluginLibrary::Listener,
                            private juce::Timer
{
public:
    explicit PluginManager(PluginLibrary& library);
    ~PluginManager() override;

    void search(const juce::String& text);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    enum Column { onColumn = 1, nameColumn, makerColumn, kindColumn, statusColumn };

    struct Row
    {
        juce::PluginDescription plugin;
        juce::String file;
        juce::String name;
        juce::String kind;
        juce::String status;
        bool enabled = false;
        bool blocked = false;
    };
    class FolderList;

    int getNumRows() override { return static_cast<int>(rows_.size()); }
    void paintRowBackground(juce::Graphics& g, int row, int width, int height, bool selected) override;
    void paintCell(juce::Graphics& g, int row, int column, int width, int height, bool selected) override;
    juce::Component* refreshComponentForCell(int row, int column, bool selected, juce::Component* existing) override;
    void sortOrderChanged(int column, bool forwards) override;
    juce::String getCellTooltip(int row, int column) override;

    void libraryChanged() override;
    void timerCallback() override { showProgress(); }
    void refresh();
    void sortRows();
    void showProgress();
    juce::String summary() const;
    void addFolder();

    PluginLibrary& library_;
    std::vector<Row> rows_;
    int sortColumn_ = nameColumn;
    bool sortForwards_ = true;

    juce::TextEditor search_;
    juce::TextButton scan_ { "Scan" };
    juce::TextButton rescan_ { "Scan all again" };
    juce::TableListBox table_;
    juce::Label nothing_; // over an empty table
    juce::Label status_;
    double progress_ = 0.0;
    juce::Rectangle<int> progressBar_;
    juce::TextButton skip_ { "Skip" };
    juce::TextButton cancel_ { "Cancel" };
    juce::TextButton removeMissing_ { "Remove missing" };
    std::unique_ptr<FolderList> folders_;
    juce::TextButton addFolder_ { "Add folder" };
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace toanjam
