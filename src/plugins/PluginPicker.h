#pragma once

#include <functional>
#include <vector>

#include <JuceHeader.h>

#include "plugins/PluginLibrary.h"

namespace toanjam
{

// The menu plugins are added from: type to search, then Enter or a click.
class PluginPicker final : public juce::Component,
                           private juce::ListBoxModel,
                           private juce::KeyListener,
                           private PluginLibrary::Listener,
                           private juce::Timer
{
public:
    using Chosen = std::function<void(const juce::PluginDescription&)>;

    PluginPicker(PluginLibrary& library, Chosen chosen);
    ~PluginPicker() override;

    // Opens over the window that holds owner, pointing at an area of the screen.
    static void show(PluginLibrary& library, juce::Component& owner, juce::Rectangle<int> screenArea, Chosen chosen);

    void search(const juce::String& text);
    juce::StringArray visibleNames() const; // without the group headings

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;

private:
    struct Row
    {
        juce::String heading; // or a plugin
        juce::PluginDescription plugin;
    };

    int getNumRows() override { return static_cast<int>(rows_.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override { choose(row); }
    void returnKeyPressed(int row) override { choose(row); }
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;
    void libraryChanged() override;
    void timerCallback() override { repaint(); }
    void step(int direction);
    void choose(int row);

    PluginLibrary& library_;
    const Chosen chosen_;
    std::vector<Row> rows_;
    juce::TextEditor search_;
    juce::ListBox list_;
    juce::TextButton scan_ { "Scan for plugins" };
};

} // namespace toanjam
