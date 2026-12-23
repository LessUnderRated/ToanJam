#pragma once

#include <functional>
#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "modules/NoteEntry.h"
#include "theory/Neck.h"

namespace toanjam
{

// Where strings and frets fall inside an area. Frets here count from the nut.
struct NeckGeometry
{
    juce::Rectangle<float> board; // from the nut to the last fret
    float openWidth = 30.0f;      // room behind the nut for open notes
    int strings = 6;
    int lastFret = 24;
    bool leftHanded = false;

    float wireX(int fret) const; // 0 = nut
    float noteX(int fret) const; // middle of the space a finger uses
    float stringY(int string) const; // the lowest string is at the bottom
    float stringSpacing() const { return board.getHeight() / static_cast<float>(strings); }
    std::optional<StringFret> hit(juce::Point<float> point) const;
};

// A guitar or bass neck lying on its side with notes on it. Marks and clicks use frets
// counted from the capo, like the score does.
class NeckView final : public juce::Component
{
public:
    enum class Look { wood, paper }; // paper is for printing

    struct Mark
    {
        StringFret position;
        juce::String text;
        juce::Colour fill;
        juce::Colour ink;
        bool small = false;

        bool operator==(const Mark&) const = default;
    };

    explicit NeckView(Look look = Look::wood);
    ~NeckView() override;

    void setNeck(const theory::Neck& neck, int lastFret = theory::Neck::kLastFret);
    void setLeftHanded(bool leftHanded);
    void setMiddleCOctave(int octave);
    void setScaleMarks(std::vector<Mark> marks); // drawn under the notes
    void setNotes(std::vector<Mark> notes);

    const NeckGeometry& geometry() const { return geometry_; }
    juce::Rectangle<float> markBounds(const Mark& mark) const;

    std::function<void(StringFret)> onClick;

    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    class Board;

    void layout();
    void drawMark(juce::Graphics& g, const Mark& mark) const;
    void setHover(std::optional<StringFret> position);
    std::optional<StringFret> positionAt(juce::Point<float> point) const; // from the capo
    float physicalNoteX(int fret) const;

    const Look look_;
    theory::Neck neck_;
    int middleCOctave_ = 4;
    NeckGeometry geometry_;
    std::unique_ptr<Board> board_; // cached picture of everything that stays put
    std::vector<Mark> scaleMarks_;
    std::vector<Mark> notes_;
    std::optional<StringFret> hover_;
};

} // namespace toanjam
