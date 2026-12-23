#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include <JuceHeader.h>

#include "audio/Mailbox.h"
#include "fx/FxSettings.h"
#include "fx/dsp/CabinetImpulse.h"
#include "fx/dsp/Convolver.h"
#include "fx/dsp/FxPath.h"

namespace toanjam
{

// The guitar's effects as one stereo processor. Knobs glide; whatever cannot glide is faded
// over in about 70 ms while old echoes and reverb ring out. The sound does not depend on the
// block size, and the audio thread neither allocates nor waits.
class FxChain final : public juce::AudioProcessor
{
public:
    enum class Change
    {
        edit,  // a knob or switch: glide where possible
        recall // another preset: always fade over, so nothing sweeps past
    };

    FxChain();

    // ---- Message thread
    void setSettings(const FxSettings& settings, Change change);
    const FxSettings& settings() const { return settings_; }
    void setImpulseFolder(const juce::File& folder); // where FxSettings::cabinetFile is looked for
    bool isImpulseMissing() const { return impulseMissing_.load(); } // asked for but unreadable; a built-in cabinet stands in

    // ---- Any thread
    void setTempo(double bpm) { bpm_.store(bpm); } // as heard, so with the playback rate worked in
    double tempo() const { return bpm_.load(); }

    float consumeInputPeak() { return inputPeak_.exchange(0.0f); } // of the raw input
    float consumeOutputPeak(int side) { return outputPeak_[static_cast<std::size_t>(side)].exchange(0.0f); }
    int consumeClippedSamples() { return clipped_.exchange(0); } // input samples at full scale
    bool isGateOpen() const { return gateOpen_.load(); }
    float compressorReductionDb() const { return reductionDb_.load(); }

    // ---- juce::AudioProcessor
    const juce::String getName() const override { return "ToanJam effects"; }
    void prepareToPlay(double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlock;
    void reset() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    double getTailLengthSeconds() const override { return 12.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override;

private:
    static constexpr int kPaths = 3;

    struct Order
    {
        FxValues values;
        const fx::Impulse* impulse = nullptr;
        std::uint32_t recall = 0;
        std::uint32_t serial = 0;
    };

    struct Dropped
    {
        std::shared_ptr<const fx::Impulse> impulse;
        std::uint32_t serial; // of the first order that no longer uses it
    };

    // Message side, under mutex_ because a device may restart on a thread of its own.
    void send();
    void updateImpulse();
    void collectDropped();
    int latencyFrames() const;

    // Audio side.
    void step();
    void switchPaths();

    mutable std::mutex mutex_; // never taken by the audio thread
    FxSettings settings_;
    juce::File impulseFolder_;
    std::map<juce::String, fx::ImpulseSamples> files_; // impulse files read so far
    std::shared_ptr<const fx::Impulse> impulse_;
    juce::String impulseKey_;
    std::atomic<bool> impulseMissing_ { false };
    std::vector<Dropped> dropped_;
    std::uint32_t recalls_ = 0;
    std::uint32_t serial_ = 0;
    fx::Clock clock_;

    Mailbox<Order> orders_;
    std::atomic<std::uint32_t> taken_ { 0 };
    std::array<std::atomic<const fx::Impulse*>, kPaths + 1> inUse_ {};
    std::atomic<double> bpm_ { 120.0 };

    Order wanted_;
    std::array<fx::FxPath, kPaths> paths_;
    std::array<std::uint32_t, kPaths> pathRecall_ {};
    int playing_ = -1;  // index of the path that is heard
    int incoming_ = -1; // index of the path that is about to be
    int stepAt_ = 0;

    std::atomic<float> inputPeak_ { 0.0f };
    std::array<std::atomic<float>, 2> outputPeak_ {};
    std::atomic<int> clipped_ { 0 };
    std::atomic<bool> gateOpen_ { false };
    std::atomic<float> reductionDb_ { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxChain)
};

} // namespace toanjam
