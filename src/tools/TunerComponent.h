#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "modules/PanelSettings.h"
#include "modules/VisibleTimer.h"
#include "song/SongDocument.h"
#include "tools/PitchDetector.h"
#include "tools/TunerReading.h"

namespace toanjam
{

// Tuner for a single note at a time: any pitch, or the strings of the active track with its
// tuning and capo. Feed it live input through pushSamples.
class TunerComponent final : public juce::Component,
                             private SongDocument::Listener
{
public:
    static constexpr double kMinReferenceHz = 415.0;
    static constexpr double kMaxReferenceHz = 466.0;

    explicit TunerComponent(SongDocument& document);
    ~TunerComponent() override;

    // From the audio thread. Never blocks; while the tuner is hidden the queue fills and
    // further samples are dropped.
    void pushSamples(const float* samples, int numSamples, double sampleRate) noexcept;

    double referenceHz() const { return referenceHz_; }
    void setReferenceHz(double hertz);
    std::function<void(double)> onReferenceChanged; // to keep the setting

    void setPerString(bool perString);
    void chooseString(std::optional<int> stringIndex); // empty = whichever is closest

    // Shows a detected pitch, or lets the last one fade when there is none.
    void show(const PitchEstimate& estimate, double elapsedSec);
    const std::optional<TunerReading>& reading() const { return reading_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void songReplaced() override { trackChanged(); }
    void songEdited() override { trackChanged(); }
    void activeTrackChanged() override { trackChanged(); }
    void trackChanged();
    void tick();
    void drawGauge(juce::Graphics& g) const;
    void drawStrobe(juce::Graphics& g) const;
    void drawStrings(juce::Graphics& g) const;
    juce::Rectangle<float> stringArea(int stringIndex) const;
    juce::String nameOf(int midi, bool withOctave) const;
    juce::Colour stateColour() const;

    SongDocument& document_;
    juce::SharedResourcePointer<PanelSettings> settings_;

    // Audio thread to message thread.
    static constexpr int kFifoSize = 1 << 16;
    juce::AbstractFifo fifo_ { kFifoSize };
    std::vector<float> fifoData_ = std::vector<float>(static_cast<std::size_t>(kFifoSize));
    std::atomic<double> sampleRate_ { 0.0 };

    std::unique_ptr<PitchDetector> detector_;
    std::vector<float> window_; // the most recent samples, oldest first
    double lastTickSec_ = 0.0;

    juce::TextButton chromaticButton_ { "Chromatic" };
    juce::TextButton stringsButton_ { "Strings" };
    juce::Slider referenceSlider_;
    juce::Rectangle<int> gaugeArea_;
    juce::Rectangle<int> strobeArea_;
    juce::Rectangle<int> stringsArea_;

    double referenceHz_ = 440.0;
    bool perString_ = true;
    std::optional<int> chosenString_;
    std::vector<int> openPitches_;
    PitchSmoother smoother_;
    std::optional<TunerReading> reading_;
    double needleCents_ = 0.0;
    double heardHz_ = 0.0;
    double silentSec_ = 0.0;
    double strobePhase_ = 0.0;
    std::vector<bool> tuned_; // strings that have been in tune since the tuning was set

    VisibleTimer timer_;
};

} // namespace toanjam
