#pragma once

#include "editor/PaletteButton.h"
#include "score/Score.h"

// Small forms the editor shows in a call-out next to what they change.
namespace toanjam
{

// A number with minus and plus; the mouse wheel works too.
class Stepper final : public juce::Component
{
public:
    Stepper(int minimum, int maximum, int value);

    std::function<void(int)> onChange;
    std::function<juce::String(int)> describe; // how to write the value

    int value() const { return value_; }
    void setValue(int value, bool notify);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    int minimum_, maximum_, value_;
    PaletteButton less_ { "-" }, more_ { "+" };
};

// One line of text; Return or the button accepts, an empty line clears.
class TextPrompt final : public juce::Component
{
public:
    TextPrompt(const juce::String& title, const juce::String& initial, const juce::String& allowedCharacters = {});

    std::function<void(const juce::String&)> onAccept;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

private:
    void accept();

    juce::String title_;
    juce::TextEditor editor_;
    PaletteButton ok_ { "Apply" };
};

class TimeSignaturePanel final : public juce::Component
{
public:
    TimeSignaturePanel(int numerator, int denominator);

    std::function<void(int numerator, int denominator)> onChange;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void choose(int numerator, int denominator);

    int numerator_, denominator_;
    std::vector<std::unique_ptr<PaletteButton>> common_;
    Stepper upper_, lower_;
};

class GracePanel final : public juce::Component
{
public:
    // `fret` is the main note's, where a new grace note starts from.
    GracePanel(const std::optional<GraceNote>& grace, int fret);

    std::function<void(const std::optional<GraceNote>&)> onChange;

    void resized() override;

private:
    void change(const std::function<void(GraceNote&)>& apply);
    void refresh();

    std::optional<GraceNote> grace_;
    GraceNote next_; // what switching on starts with
    PaletteButton off_ { "Off" }, before_ { "Before the beat" }, on_ { "On the beat" };
    PaletteButton plain_ { "Plain" }, hammer_ { "Hammer / pull" }, slide_ { "Slide" }, dead_ { "Dead" };
    Stepper fret_;
};

class TrillPanel final : public juce::Component
{
public:
    TrillPanel(int fretsAbove, int denominator);

    std::function<void(int fretsAbove, int denominator)> onChange; // 0 frets = off

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void changed();

    int frets_, denominator_;
    std::vector<std::unique_ptr<PaletteButton>> intervals_, speeds_;
};

// Lays buttons side by side as one connected control.
void layOutSegments(juce::Rectangle<int> row, const std::vector<PaletteButton*>& buttons);

} // namespace toanjam
