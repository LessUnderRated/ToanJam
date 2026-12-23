#pragma once

#include <vector>

#include <JuceHeader.h>

#include "fx/FxSession.h"

namespace toanjam
{

// Searchable list of all presets, shown in a call-out. Choosing one, also with the arrow
// keys, loads it at once so it can be heard; Return or a double click closes the list.
class FxPresetBrowser final : public juce::Component,
                              private juce::ListBoxModel,
                              private juce::TextEditor::Listener,
                              private juce::KeyListener
{
public:
    explicit FxPresetBrowser(FxSession& session);
    ~FxPresetBrowser() override;

    void setSearch(const juce::String& text);
    int numResults() const; // presets, not counting headings

    std::function<void()> onDone;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override { visibilityChanged(); }

private:
    struct Row
    {
        juce::String heading; // either this
        juce::String name;    // or a preset
        juce::String note;
    };

    int getNumRows() override { return static_cast<int>(rows_.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged(int row) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { finish(); }
    juce::String getNameForRow(int row) override;
    void textEditorTextChanged(juce::TextEditor&) override { filter(); }
    void textEditorReturnKeyPressed(juce::TextEditor&) override { finish(); }
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;

    void filter();
    void step(int direction);
    void finish();

    FxSession& session_;
    juce::TextEditor search_;
    juce::ListBox list_ { {}, this };
    std::vector<Row> rows_;
};

} // namespace toanjam
