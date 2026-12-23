#pragma once

#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "modules/NeckView.h"
#include "modules/PanelSettings.h"
#include "modules/PanelToolbar.h"
#include "song/SongDocument.h"
#include "theory/Scales.h"
#include "tools/FretDiagram.h"
#include "tools/Preview.h"

namespace toanjam
{

// Any scale in any key on any tuning: the whole neck or one hand position at a time.
class ScaleBrowser final : public juce::Component,
                           private SongDocument::Listener
{
public:
    explicit ScaleBrowser(SongDocument& document);
    ~ScaleBrowser() override;

    std::function<void(const Preview&)> onPreview;
    std::function<void(const juce::Image&)> onPrint; // called with the page below

    void setScale(int rootPitchClass, int scaleIndex);
    void setPosition(int index); // -1 = the whole neck

    // The scale as a landscape page: notes, the whole neck and every position.
    juce::Image renderPage(int widthPixels = 2200) const;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void songReplaced() override { trackChanged(); }
    void songEdited() override { trackChanged(); }
    void activeTrackChanged() override { trackChanged(); }
    void trackChanged();
    void refresh();
    void step(int direction);
    Preview preview() const;
    theory::Scale scale() const;
    FretDiagram diagramFor(const theory::ScalePosition& position) const;
    juce::String labelFor(int pitch) const;
    std::vector<NeckView::Mark> marksFor(const std::optional<theory::ScalePosition>& position, bool paper) const;
    juce::String notesText() const;
    juce::String formulaText() const;

    SongDocument& document_;
    juce::SharedResourcePointer<PanelSettings> settings_;

    juce::ComboBox rootBox_;
    juce::ComboBox scaleBox_;
    juce::ComboBox tuningBox_;
    juce::ComboBox positionBox_;
    StepButton previous_ { false, "Previous position" };
    StepButton next_ { true, "Next position" };
    juce::ToggleButton intervals_ { "Intervals" };
    juce::TextButton playButton_ { "Play" };
    juce::TextButton printButton_ { "Print" };
    NeckView neckView_;
    juce::Rectangle<int> titleArea_;

    theory::Neck neck_;
    std::vector<theory::ScalePosition> positions_;
    int position_ = -1;
};

} // namespace toanjam
