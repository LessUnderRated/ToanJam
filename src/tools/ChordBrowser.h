#pragma once

#include <vector>

#include <JuceHeader.h>

#include "modules/NeckView.h"
#include "modules/PanelSettings.h"
#include "song/SongDocument.h"
#include "theory/Voicings.h"
#include "tools/Preview.h"

namespace toanjam
{

// Looks chords up both ways: pick a name to get ranked shapes for the active track's tuning,
// or click a shape on the neck to learn its name.
class ChordBrowser final : public juce::Component,
                           private SongDocument::Listener
{
public:
    explicit ChordBrowser(SongDocument& document);
    ~ChordBrowser() override;

    std::function<void(const ScoreChord&)> onInsert; // the shape on the neck, for the cursor's beat
    std::function<void(const Preview&)> onPreview;

    void setChord(int rootPitchClass, int chordIndex);
    void setShape(std::vector<int> frets); // per string, -1 = not played; names what it finds
    const std::vector<int>& shape() const { return shape_; }
    juce::String chordName() const;
    ScoreChord scoreChord() const;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class VoicingList;

    void songReplaced() override { trackChanged(); }
    void songEdited() override { trackChanged(); }
    void activeTrackChanged() override { trackChanged(); }
    void trackChanged();
    void lookUp(); // voicings for the chosen name
    void chooseVoicing(int index);
    void toggleFret(StringFret position);
    void shapeChanged();
    theory::Chord chosenChord() const;

    SongDocument& document_;
    juce::SharedResourcePointer<PanelSettings> settings_;

    juce::ComboBox rootBox_;
    juce::ComboBox typeBox_;
    juce::TextButton clearButton_ { "Clear" };
    juce::TextButton playButton_ { "Play" };
    juce::TextButton insertButton_ { "Insert at cursor" };
    NeckView neckView_;
    juce::Viewport viewport_;
    std::unique_ptr<VoicingList> list_;
    juce::Rectangle<int> titleArea_;

    theory::Neck neck_;
    std::vector<int> shape_;
    std::vector<theory::Chord> names_; // of the shape, most likely first
};

} // namespace toanjam
