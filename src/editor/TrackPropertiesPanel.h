#pragma once

#include "editor/EditorPanels.h"
#include "editor/ScoreEdits.h"

namespace toanjam
{

// Everything about a track in one form: name, instrument, colour, clef, strings, tuning, capo.
class TrackPropertiesPanel final : public juce::Component
{
public:
    TrackPropertiesPanel(const juce::String& title, const juce::String& acceptText, edits::TrackProperties properties);

    std::function<void(const edits::TrackProperties&)> onAccept;
    std::function<void()> onCancel;

    const edits::TrackProperties& properties() const { return properties_; }
    void setStringCount(int count);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    struct Field
    {
        juce::String name;
        juce::Rectangle<int> area;
    };

    void applyPreset(int index);
    void rebuildStrings();
    void updatePresets();
    juce::Rectangle<int> swatch(int index) const;

    juce::String title_;
    edits::TrackProperties properties_;
    juce::TextEditor name_;
    juce::ComboBox instrument_, clef_, tuning_;
    Stepper strings_, capo_;
    std::vector<std::unique_ptr<Stepper>> pitches_; // highest string first, as on the tab
    PaletteButton accept_, cancel_ { "Cancel" };
    juce::Rectangle<int> swatches_;
    std::vector<Field> captions_;
};

} // namespace toanjam
