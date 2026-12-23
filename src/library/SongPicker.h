#pragma once

#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// Chooses one song out of an archive that holds several.
class SongPicker final : public juce::Component,
                         private juce::ListBoxModel
{
public:
    struct Choice
    {
        juce::String title;
        juce::String artist;
    };

    // chosen gets the index into choices.
    SongPicker(std::vector<Choice> choices, std::function<void(std::size_t)> chosen);
    ~SongPicker() override;

    // Opens in its own window over owner.
    static void show(const juce::String& archiveName, std::vector<Choice> choices, juce::Component& owner,
                     std::function<void(std::size_t)> chosen);

    void search(const juce::String& text);
    int getNumRows() override { return static_cast<int>(rows_.size()); }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { open(row); }
    void returnKeyPressed(int row) override { open(row); }
    void selectedRowsChanged(int) override { openButton_.setEnabled(list_.getNumSelectedRows() > 0); }
    void open(int row);

    const std::vector<Choice> choices_;
    std::vector<std::size_t> rows_; // choices that match the search
    std::function<void(std::size_t)> chosen_;
    juce::TextEditor search_;
    juce::ListBox list_;
    juce::TextButton openButton_ { "Open" };
};

} // namespace toanjam
