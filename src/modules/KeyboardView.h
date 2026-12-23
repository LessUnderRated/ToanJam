#pragma once

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// Where the keys of a piano fall. Black keys sit between their neighbours like on the real thing.
struct KeyboardGeometry
{
    static constexpr int kFirstKey = 21; // A0
    static constexpr int kLastKey = 108; // C8

    float whiteWidth = 24.0f;
    float height = 120.0f;

    static bool isBlack(int key);
    float totalWidth() const;
    juce::Rectangle<float> keyArea(int key) const;
    std::optional<int> hit(juce::Point<float> point) const;
};

// The keys themselves: scale tint, sounding notes, octave names. Scrolled by its owner.
class KeyboardView final : public juce::Component
{
public:
    struct Mark
    {
        juce::String text;
        juce::Colour fill;
        bool operator==(const Mark&) const = default;
    };

    void setGeometry(const KeyboardGeometry& geometry);
    const KeyboardGeometry& geometry() const { return geometry_; }
    void setNotes(std::map<int, Mark> notes);
    void setScaleMarks(std::map<int, Mark> marks); // key to name, root in a brighter fill
    void setPlayableRange(int lowest, int highest); // keys outside are dimmed
    void setMiddleCOctave(int octave);

    std::function<void(int key)> onClick;

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void repaintKey(int key);
    void drawKey(juce::Graphics& g, int key) const;

    KeyboardGeometry geometry_;
    std::map<int, Mark> notes_;
    std::map<int, Mark> scale_;
    int lowestPlayable_ = 0;
    int highestPlayable_ = 127;
    int middleCOctave_ = 4;
    std::optional<int> hover_;
};

} // namespace toanjam
