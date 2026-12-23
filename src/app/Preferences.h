#pragma once

#include <memory>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// Preferences window content: a list of pages on the left, the chosen one on the right.
class Preferences final : public juce::Component,
                          private juce::ListBoxModel
{
public:
    Preferences();
    ~Preferences() override;

    void addPage(const juce::String& name, std::unique_ptr<juce::Component> page);
    void showPage(int index) { list_.selectRow(index); }
    void showPage(const juce::String& name);
    int getNumRows() override { return static_cast<int>(pages_.size()); }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct Page
    {
        juce::String name;
        std::unique_ptr<juce::Component> component;
    };

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged(int row) override;

    std::vector<Page> pages_;
    juce::ListBox list_;
};

// A column of labelled controls, for the simple pages.
class SettingsPage final : public juce::Component
{
public:
    void addHeading(const juce::String& text);
    void addSwitch(const juce::String& text, bool on, std::function<void(bool)> changed);
    // changed gets the index into choices.
    void addChoice(const juce::String& text, const juce::StringArray& choices, int selected, std::function<void(int)> changed);
    void addButton(const juce::String& text, const juce::String& button, std::function<void()> clicked);
    void addColour(const juce::String& text, juce::Colour colour, juce::Colour original, std::function<void(juce::Colour)> changed);
    void addText(const juce::String& text);

    void resized() override;

private:
    struct Row
    {
        std::unique_ptr<juce::Component> label; // null when the control carries its own text
        std::unique_ptr<juce::Component> control;
        int height = 32;
        int controlWidth = 0; // 0 = the full width
    };

    std::unique_ptr<juce::Label> makeLabel(const juce::String& text);
    void add(Row row);

    std::vector<Row> rows_;
};

} // namespace toanjam
