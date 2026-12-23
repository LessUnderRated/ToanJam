#pragma once

#include <vector>

#include "modules/ModulePanel.h"

namespace toanjam
{

// The playback rates a trainer goes through, ending exactly on its target.
std::vector<double> trainerRates(const SpeedTrainer& trainer);

// Loops a passage and speeds it up step by step until it is at full tempo.
class SpeedTrainerPanel final : public ModulePanel
{
public:
    SpeedTrainerPanel(SongDocument& document, TransportEngine& transport);

    // Hands the loop and the trainer to the transport without starting playback.
    void apply(bool enabled);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void contentChanged() override;
    void playbackMoved(double positionSec, bool playing) override;
    void frame() override;

    void start();
    void loopBars();        // sends the chosen bars to the transport
    void readLoop();        // shows the transport's loop as bars
    SpeedTrainer trainer() const;
    int currentStep() const;
    juce::String clock(double seconds) const;

    juce::Label fromLabel_ { {}, "From bar" };
    juce::Label toLabel_ { {}, "to bar" };
    juce::Slider fromBar_;
    juce::Slider toBar_;
    juce::TextButton hereButton_ { "From playhead" };
    juce::Label startLabel_ { {}, "Start at" };
    juce::Label stepLabel_ { {}, "Go up by" };
    juce::Label repeatsLabel_ { {}, "Loops per step" };
    juce::Label targetLabel_ { {}, "Until" };
    juce::Slider startRate_;
    juce::Slider step_;
    juce::Slider repeats_;
    juce::Slider targetRate_;
    juce::TextButton startButton_ { "Start" };
    juce::Rectangle<int> chartArea_;
    juce::Rectangle<int> summaryArea_;

    LoopRegion shownLoop_;
    double shownRate_ = 0.0;
    double loopProgress_ = 0.0;
};

} // namespace toanjam
