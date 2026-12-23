#include "plugins/PluginNode.h"

#include <cmath>

namespace toanjam
{

namespace
{
constexpr double kRunOutSec = 4.0;
constexpr int kSides = 2;

// Side inputs and extra outputs stay off, and the main ones become stereo where possible.
std::unique_ptr<juce::AudioPluginInstance> withLayout(std::unique_ptr<juce::AudioPluginInstance> plugin)
{
    plugin->disableNonMainBuses();
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto mono = juce::AudioChannelSet::mono();
    for (const auto& [in, out] : { std::pair { stereo, stereo }, std::pair { mono, stereo }, std::pair { mono, mono } })
    {
        auto layout = plugin->getBusesLayout();
        if (plugin->getMainBusNumInputChannels() > 0)
            layout.inputBuses.getReference(0) = in;
        if (plugin->getMainBusNumOutputChannels() > 0)
            layout.outputBuses.getReference(0) = out;
        if (plugin->setBusesLayout(layout))
            break;
    }
    return plugin;
}

NodePorts portsOf(const juce::AudioPluginInstance& plugin)
{
    return { plugin.getMainBusNumInputChannels() > 0, plugin.getMainBusNumOutputChannels() > 0, plugin.acceptsMidi(),
             plugin.producesMidi() };
}

bool allFinite(const juce::AudioBuffer<float>& audio, int frames)
{
    for (int side = 0; side < kSides; ++side)
    {
        const auto* samples = audio.getReadPointer(side);
        for (int i = 0; i < frames; ++i)
            if (!std::isfinite(samples[i]))
                return false;
    }
    return true;
}
} // namespace

PluginNode::PluginNode(std::unique_ptr<juce::AudioPluginInstance> plugin)
    : plugin_(withLayout(std::move(plugin)))
    , description_(plugin_->getPluginDescription())
    , ports_(portsOf(*plugin_))
{
    for (int channel = 1; channel <= 16; ++channel)
    {
        notesOff_.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), 0); // sustain pedal up
        notesOff_.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
    }
    ownMidi_.ensureSize(4096);
    plugin_->addListener(this);
}

PluginNode::PluginNode(const juce::PluginDescription& missing, NodePorts ports, juce::MemoryBlock state)
    : description_(missing)
    , ports_(ports)
    , missingState_(std::move(state))
{
}

PluginNode::~PluginNode()
{
    if (plugin_ != nullptr)
        plugin_->removeListener(this);
    cancelPendingUpdate();
}

juce::MemoryBlock PluginNode::state() const
{
    if (plugin_ == nullptr)
        return missingState_;
    juce::MemoryBlock state;
    plugin_->getStateInformation(state);
    return state;
}

void PluginNode::prepare(double sampleRate, int maximumFrames, bool offline)
{
    sampleRate_ = sampleRate;
    if (plugin_ != nullptr)
    {
        plugin_->setProcessingPrecision(juce::AudioProcessor::singlePrecision);
        plugin_->setNonRealtime(offline);
        plugin_->setRateAndBufferSizeDetails(sampleRate, maximumFrames);
        plugin_->prepareToPlay(sampleRate, maximumFrames);
        work_.setSize(juce::jmax(kSides, plugin_->getTotalNumInputChannels(), plugin_->getTotalNumOutputChannels()), maximumFrames);
    }
    dry_.setSize(kSides, maximumFrames);
    dry_.clear();
    wet_.reset(sampleRate, kFadeSec);
    wet_.setCurrentAndTargetValue(isBypassed() ? 0.0f : 1.0f);
    runOutFrames_ = 0;
    delay_.setSize(kSides, 0);
    adoptLatency();
}

void PluginNode::release()
{
    if (plugin_ != nullptr)
        plugin_->releaseResources();
}

void PluginNode::setOffline(bool offline)
{
    if (plugin_ != nullptr)
        plugin_->setNonRealtime(offline);
}

void PluginNode::adoptLatency()
{
    const auto samples = plugin_ != nullptr ? plugin_->getLatencySamples() : 0;
    if (samples == latency())
        return;
    delay_.setSize(kSides, samples);
    delay_.clear();
    delayPosition_ = 0;
}

void PluginNode::audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details)
{
    if (details.latencyChanged)
        triggerAsyncUpdate();
}

void PluginNode::handleAsyncUpdate()
{
    if (plugin_->getLatencySamples() != latency() && onLatencyChanged)
        onLatencyChanged();
}

void PluginNode::delayDry(const juce::AudioBuffer<float>& audio)
{
    const auto frames = audio.getNumSamples();
    const auto length = latency();
    auto position = delayPosition_;
    for (int side = 0; side < kSides; ++side)
    {
        if (length == 0)
        {
            dry_.copyFrom(side, 0, audio, side, 0, frames);
            continue;
        }
        const auto* in = audio.getReadPointer(side);
        auto* out = dry_.getWritePointer(side);
        auto* ring = delay_.getWritePointer(side);
        position = delayPosition_;
        for (int i = 0; i < frames; ++i)
        {
            out[i] = ring[position];
            ring[position] = in[i];
            if (++position == length)
                position = 0;
        }
    }
    delayPosition_ = position;
}

// Leaves the plugin's output in the first two channels of work_. False if it could not run.
bool PluginNode::runPlugin(const juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, juce::AudioPlayHead* playHead)
{
    const juce::ScopedTryLock lock(plugin_->getCallbackLock());
    if (!lock.isLocked() || plugin_->isSuspended())
        return false;

    const auto frames = audio.getNumSamples();
    work_.clear(0, frames);
    if (ports_.audioIn && plugin_->getMainBusNumInputChannels() == 1)
    {
        work_.addFrom(0, 0, audio, 0, 0, frames, 0.5f);
        work_.addFrom(0, 0, audio, 1, 0, frames, 0.5f);
    }
    else if (ports_.audioIn)
    {
        for (int side = 0; side < kSides; ++side)
            work_.copyFrom(side, 0, audio, side, 0, frames);
    }

    const auto channels = juce::jmax(plugin_->getTotalNumInputChannels(), plugin_->getTotalNumOutputChannels());
    juce::AudioBuffer<float> block(work_.getArrayOfWritePointers(), juce::jmin(channels, work_.getNumChannels()), frames);
    plugin_->setPlayHead(playHead);
    plugin_->processBlock(block, midi);
    if (plugin_->getMainBusNumOutputChannels() == 1)
        work_.copyFrom(1, 0, work_, 0, 0, frames);
    if (!allFinite(work_, frames))
        work_.clear(0, frames);
    return true;
}

void PluginNode::process(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, juce::AudioPlayHead* playHead)
{
    const auto frames = audio.getNumSamples();
    if (plugin_ == nullptr)
    {
        if (!ports_.audioIn)
            audio.clear();
        return;
    }

    const auto bypassed = isBypassed();
    const auto entering = bypassed && wet_.getTargetValue() > 0.0f;
    wet_.setTargetValue(bypassed ? 0.0f : 1.0f);
    if (entering)
        runOutFrames_ = static_cast<int>(kRunOutSec * sampleRate_);
    delayDry(audio); // silence for instruments, whose input is never fed

    // Entering a bypass lets go of held notes, since their ends will not arrive.
    auto& events = bypassed ? ownMidi_ : midi;
    if (bypassed)
        ownMidi_.clear();
    if (releaseNotes_.exchange(false, std::memory_order_relaxed) || entering)
        events.addEvents(notesOff_, 0, frames, 0);

    if (bypassed && !wet_.isSmoothing())
    {
        audio.clear();
        if (runOutFrames_ > 0)
        {
            runOutFrames_ -= frames;
            runPlugin(audio, ownMidi_, playHead);
        }
        for (int side = 0; side < kSides; ++side)
            audio.copyFrom(side, 0, dry_, side, 0, frames);
        return;
    }

    // A plugin that cannot run right now is left out of the way.
    const auto& played = runPlugin(audio, events, playHead) ? work_ : dry_;
    if (!wet_.isSmoothing())
    {
        for (int side = 0; side < kSides; ++side)
            audio.copyFrom(side, 0, played, side, 0, frames);
        return;
    }
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int i = 0; i < frames; ++i)
    {
        const auto wet = wet_.getNextValue();
        left[i] = dry_.getSample(0, i) + wet * (played.getSample(0, i) - dry_.getSample(0, i));
        right[i] = dry_.getSample(1, i) + wet * (played.getSample(1, i) - dry_.getSample(1, i));
    }
}

} // namespace toanjam
