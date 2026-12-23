#include "audio/TransportEngine.h"

#include "audio/AudioFileWriter.h"

namespace toanjam
{

namespace
{
constexpr float kDefaultMasterGain = 0.5f;
constexpr float kMaxGain = 1.5f;
constexpr const char* kInputDeviceAttribute = "audioInputDeviceName";
constexpr const char* kInputChannelsAttribute = "audioDeviceInChans";

using Lock = std::lock_guard<std::recursive_mutex>;
} // namespace

TransportEngine::TransportEngine(Output output)
    : output_(output)
    , core_(std::make_unique<EngineCore>())
    , plan_(std::make_shared<const SongPlan>())
    , silentDevice_([this](float* const* outputs, int count, int frames, double hostSec)
                    { core_->process(nullptr, nullptr, outputs, count, frames, hostSec); })
{
    channels_[ChannelId::master].gain = kDefaultMasterGain;
    updateStrips();
    if (output_ == Output::manual)
        prepareCore(sampleRate_, 0.0, false);
}

TransportEngine::~TransportEngine()
{
    closing_ = true;
    stopTimer();
    if (deviceOpened_)
        deviceManager_.removeAudioCallback(this);
    deviceManager_.closeAudioDevice();
    silentDevice_.stop();
}

// ---------------------------------------------------------------- Talking to the audio thread

void TransportEngine::send()
{
    ++control_.serial;
    core_->send(control_);
    collectRetired();
}

void TransportEngine::retire(std::shared_ptr<const void> object)
{
    if (object == nullptr || !consuming_)
        return;
    retired_.push_back({ std::move(object), control_.serial + 1 });
    if (output_ == Output::device)
        startTimer(100);
}

void TransportEngine::collectRetired()
{
    const auto applied = core_->appliedSerial();
    std::erase_if(retired_, [applied](const Retired& retired) { return retired.serial <= applied; });
    if (retired_.empty())
        stopTimer();
}

void TransportEngine::timerCallback()
{
    const Lock lock(mutex_);
    collectRetired();
}

void TransportEngine::prepareCore(double sampleRate, double latencySec, bool followHostTime)
{
    const Lock lock(mutex_);
    core_->prepare(sampleRate, latencySec, followHostTime);
    consuming_ = true;
    retired_.clear();

    if (sampleRate != sampleRate_)
    {
        sampleRate_ = sampleRate;
        finishRecording(); // a file cannot change its rate halfway
        control_.recording = nullptr;
        for (const auto& [id, processor] : inserts_)
        {
            processor->releaseResources();
            prepareInsert(*processor);
        }
        if (backing_ != nullptr)
            reader_ = std::make_shared<const BackingReader>(backing_, sampleRate_);
        control_.backing = reader_.get();
        updateSynth();
        retired_.clear();
    }
    send();
}

void TransportEngine::ensureRunning()
{
    if (output_ == Output::device && !deviceOpened_)
        openAudioDevice();
}

// ---------------------------------------------------------------- Song

void TransportEngine::setListener(Listener listener)
{
    listener_ = std::move(listener);
}

void TransportEngine::setSong(std::shared_ptr<const Song> song)
{
    const Lock lock(mutex_);
    song_ = std::move(song);
    retire(plan_);
    plan_ = std::make_shared<const SongPlan>(song_ != nullptr ? buildSongPlan(*song_) : SongPlan {});
    control_.plan = plan_.get();
    updateSynth();

    durationOverride_.reset();
    updateDuration();
    updateStrips();
    send();
}

void TransportEngine::updateSynth()
{
    if (synth_ != nullptr && synth_->fits(*plan_, sampleRate_, soundFont_))
        return;
    auto synth = std::make_shared<ScoreSynth>(*plan_, sampleRate_, soundFont_, synth_.get());
    retire(std::exchange(synth_, std::move(synth)));
    control_.synth = synth_.get();
}

void TransportEngine::setSoundFont(std::shared_ptr<const SoundFont> font)
{
    const Lock lock(mutex_);
    soundFont_ = std::move(font);
    updateSynth();
    send();
}

std::shared_ptr<const SoundFont> TransportEngine::getSoundFont() const { return soundFont_; }

void TransportEngine::loadBackingFile(const std::string& path)
{
    auto track = path.empty() ? nullptr : BackingTrack::open(juce::File(juce::String::fromUTF8(path.c_str())));

    const Lock lock(mutex_);
    retire(reader_);
    retire(backing_);
    backing_ = std::move(track);
    reader_ = backing_ != nullptr ? std::make_shared<const BackingReader>(backing_, sampleRate_) : nullptr;
    control_.backing = reader_.get();
    updateDuration();
    send();
}

bool TransportEngine::hasBackingAudio() const
{
    return backing_ != nullptr;
}

bool TransportEngine::isBackingReady() const
{
    return backing_ != nullptr && backing_->isReady();
}

void TransportEngine::updateDuration()
{
    const auto backing = backing_ != nullptr ? backing_->lengthSec() : 0.0;
    control_.durationSec = juce::jmax(durationOverride_.value_or(plan_->durationSec), backing);
    durationSec_ = control_.durationSec;
}

void TransportEngine::setDurationSec(double durationSec)
{
    const Lock lock(mutex_);
    durationOverride_ = juce::jmax(0.0, durationSec);
    updateDuration();
    send();
}

double TransportEngine::getDurationSec() const
{
    return durationSec_.load();
}

// ---------------------------------------------------------------- Transport

// Playback that ran out of song stops on the audio thread; take note before the next command.
void TransportEngine::settle()
{
    if (control_.playing && !isPlaying())
    {
        control_.playing = false;
        playing_ = false;
    }
}

void TransportEngine::play()
{
    ensureRunning();
    const Lock lock(mutex_);
    settle();
    if (control_.playing)
        return;
    control_.playing = true;
    playSerial_ = ++control_.playSerial;
    playing_ = true;
    send();
}

void TransportEngine::pause()
{
    const Lock lock(mutex_);
    control_.playing = false;
    playing_ = false;
    playSerial_ = ++control_.playSerial;
    send();
}

void TransportEngine::stop()
{
    const Lock lock(mutex_);
    ++control_.trainerSerial;
    expectRate(true);
    pause();
    seek(0.0);
}

void TransportEngine::togglePlayPause()
{
    if (isPlaying())
        pause();
    else
        play();
}

void TransportEngine::seek(double positionSec)
{
    const Lock lock(mutex_);
    settle();
    control_.seekSec = juce::jlimit(0.0, durationSec_.load(), positionSec);
    ++control_.seekSerial;
    soughtSec_ = control_.seekSec;
    seekSerial_ = control_.seekSerial;
    send();
}

bool TransportEngine::isPlaying() const
{
    return playing_.load() && core_->clock().read(hostSeconds()).endedSerial != playSerial_.load();
}

double TransportEngine::getPositionSec() const
{
    const auto reading = core_->clock().read(hostSeconds());
    // Right after a seek the audio thread may not have heard of it yet.
    const auto position = reading.seekSerial == seekSerial_.load() ? reading.songSec : soughtSec_.load();
    return juce::jlimit(0.0, durationSec_.load(), position);
}

int TransportEngine::getCountInBeatsRemaining() const
{
    return isPlaying() ? core_->clock().read(hostSeconds()).countInBeats : 0;
}

void TransportEngine::expectRate(bool trainerRestarts)
{
    const auto trained = control_.trainer.enabled && control_.loop.isActive();
    if (trained && !trainerRestarts)
        return;
    expectedRate_ = trained ? control_.trainer.startRate : control_.rate;
    expectedRateSerial_ = control_.serial + 1;
}

void TransportEngine::setPlaybackRate(double rate)
{
    const Lock lock(mutex_);
    control_.rate = juce::jlimit(0.25, 2.0, rate);
    expectRate(false);
    send();
}

double TransportEngine::getPlaybackRate() const
{
    if (core_->appliedSerial() < expectedRateSerial_.load())
        return expectedRate_.load();
    return core_->clock().read(hostSeconds()).rate;
}

void TransportEngine::setLoopRegion(double startSec, double endSec, bool enabled)
{
    const Lock lock(mutex_);
    const auto wasActive = control_.loop.isActive();
    control_.loop = { juce::jmax(0.0, juce::jmin(startSec, endSec)), juce::jmax(0.0, startSec, endSec), enabled };
    expectRate(!wasActive);
    send();
}

void TransportEngine::clearLoop()
{
    const Lock lock(mutex_);
    control_.loop.enabled = false;
    expectRate(false);
    send();
}

LoopRegion TransportEngine::getLoopRegion() const { return control_.loop; }

void TransportEngine::setSpeedTrainer(const SpeedTrainer& trainer)
{
    const Lock lock(mutex_);
    control_.trainer = trainer;
    control_.trainer.startRate = juce::jlimit(0.25, 2.0, trainer.startRate);
    control_.trainer.targetRate = juce::jlimit(0.25, 2.0, trainer.targetRate);
    control_.trainer.repeatsPerStep = juce::jmax(1, trainer.repeatsPerStep);
    ++control_.trainerSerial;
    expectRate(true);
    send();
}

SpeedTrainer TransportEngine::getSpeedTrainer() const { return control_.trainer; }

void TransportEngine::setMetronomeEnabled(bool enabled)
{
    const Lock lock(mutex_);
    control_.metronome = enabled;
    send();
}

bool TransportEngine::isMetronomeEnabled() const { return control_.metronome; }

void TransportEngine::setCountInMeasures(int measures)
{
    const Lock lock(mutex_);
    control_.countInMeasures = juce::jlimit(0, 4, measures);
    send();
}

int TransportEngine::getCountInMeasures() const { return control_.countInMeasures; }

void TransportEngine::setCountInOnLoop(bool enabled)
{
    const Lock lock(mutex_);
    control_.countInOnLoop = enabled;
    send();
}

bool TransportEngine::isCountInOnLoop() const { return control_.countInOnLoop; }

void TransportEngine::advanceFrame()
{
    const auto position = getPositionSec();
    if (listener_ && (isPlaying() || position != lastShownSec_))
    {
        lastShownSec_ = position;
        listener_();
    }
}

// ---------------------------------------------------------------- Mixer

ChannelState TransportEngine::getDefaultChannel(ChannelId id) const
{
    ChannelState state;
    const auto index = static_cast<std::size_t>(id.value - ChannelId::firstTrack);
    if (id.value < ChannelId::firstTrack || song_ == nullptr || index >= song_->tracks.size())
        return state;
    const auto& track = song_->tracks[index];
    state.gain = juce::jlimit(0.0f, kMaxGain, track.volume);
    state.pan = juce::jlimit(-1.0f, 1.0f, track.pan);
    state.muted = track.muted || !song_->backingAudioPath.value_or(std::string()).empty();
    return state;
}

ChannelState TransportEngine::getChannel(ChannelId id) const
{
    const auto it = channels_.find(id.value);
    return it != channels_.end() ? it->second : getDefaultChannel(id);
}

void TransportEngine::setChannel(ChannelId id, const ChannelState& state)
{
    const Lock lock(mutex_);
    auto& channel = channels_[id.value];
    channel = state;
    channel.gain = juce::jlimit(0.0f, kMaxGain, state.gain);
    channel.pan = juce::jlimit(-1.0f, 1.0f, state.pan);
    updateStrips();
    send();
}

void TransportEngine::resetTrackChannels()
{
    const Lock lock(mutex_);
    std::erase_if(channels_, [](const auto& entry) { return entry.first >= ChannelId::firstTrack; });
    updateStrips();
    send();
}

void TransportEngine::updateStrips()
{
    for (int i = 0; i < kNumStrips; ++i)
    {
        ChannelId id;
        id.value = i;
        control_.strips[static_cast<std::size_t>(i)] = getChannel(id);
    }
}

float TransportEngine::consumePeak(ChannelId id)
{
    return id.value >= 0 && id.value < kNumStrips ? core_->meter(id.value).consume() : 0.0f;
}

void TransportEngine::setOutputGain(float gain)
{
    auto master = getChannel(ChannelId::master);
    master.gain = gain;
    setChannel(ChannelId::master, master);
}

float TransportEngine::getOutputGain() const { return getChannel(ChannelId::master).gain; }
float TransportEngine::consumeOutputPeak() { return core_->outputMeter().consume(); }

void TransportEngine::setBackingEq(const BackingEq& eq)
{
    const Lock lock(mutex_);
    control_.eq = eq;
    send();
}

BackingEq TransportEngine::getBackingEq() const { return control_.eq; }

void TransportEngine::prepareInsert(juce::AudioProcessor& processor) const
{
    processor.setPlayConfigDetails(2, 2, sampleRate_, kChunkFrames);
    processor.prepareToPlay(sampleRate_, kChunkFrames);
}

void TransportEngine::setInsert(ChannelId id, std::shared_ptr<juce::AudioProcessor> processor)
{
    jassert(id == ChannelId::playAlong || id == ChannelId::pluginHost);
    const Lock lock(mutex_);
    auto& slot = inserts_[id.value];
    if (slot == processor)
        return;

    if (processor != nullptr)
        prepareInsert(*processor);
    if (auto old = std::exchange(slot, processor); old != nullptr)
        // Owns nothing but the duty to shut the processor down when its last block is over.
        retire(std::shared_ptr<void>(old.get(), [old](void*) { old->releaseResources(); }));
    (id == ChannelId::playAlong ? control_.playAlongInsert : control_.pluginHostInsert) = slot.get();
    if (slot == nullptr)
        inserts_.erase(id.value);
    send();
}

// ---------------------------------------------------------------- Device

juce::AudioDeviceManager& TransportEngine::getDeviceManager() { return deviceManager_; }
double TransportEngine::getSampleRate() const { return sampleRate_; }

juce::String TransportEngine::openAudioDevice(const juce::XmlElement* savedState)
{
    if (output_ == Output::manual)
        return {};

    // The input side stays shut until it is asked for, but its choice is remembered.
    std::unique_ptr<juce::XmlElement> state;
    if (savedState != nullptr)
    {
        state = std::make_unique<juce::XmlElement>(*savedState);
        savedInputDevice_ = state->getStringAttribute(kInputDeviceAttribute);
        state->removeAttribute(kInputDeviceAttribute);
        state->removeAttribute(kInputChannelsAttribute);
    }
    const auto error = deviceManager_.initialise(0, 2, state.get(), true);
    if (!deviceOpened_)
        deviceManager_.addAudioCallback(this);
    deviceOpened_ = true;
    if (deviceManager_.getCurrentAudioDevice() == nullptr)
        audioDeviceStopped();
    return error;
}

std::unique_ptr<juce::XmlElement> TransportEngine::createDeviceState() const
{
    auto state = deviceManager_.createStateXml();
    if (state != nullptr && state->getStringAttribute(kInputDeviceAttribute).isEmpty() && savedInputDevice_.isNotEmpty())
        state->setAttribute(kInputDeviceAttribute, savedInputDevice_);
    return state;
}

void TransportEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    silentDevice_.stop();
    const auto rate = device->getCurrentSampleRate();
    updateInputMap(device);
    roundTripSec_ = (device->getOutputLatencyInSamples() + device->getInputLatencyInSamples()) / rate;
    prepareCore(rate, device->getOutputLatencyInSamples() / rate, true);
}

void TransportEngine::audioDeviceStopped()
{
    if (closing_)
        return;
    silentDevice_.stop();
    roundTripSec_ = 0.0;
    prepareCore(sampleRate_, SilentDevice::latencySec, true);
    silentDevice_.start(sampleRate_);
}

void TransportEngine::audioDeviceIOCallbackWithContext(const float* const* inputs, int inputCount, float* const* outputs,
                                                       int outputCount, int frames, const juce::AudioIODeviceCallbackContext&)
{
    const auto pick = [&](int index) { return index >= 0 && index < inputCount ? inputs[index] : nullptr; };
    core_->process(pick(leftInputIndex_.load()), pick(rightInputIndex_.load()), outputs, outputCount, frames, hostSeconds());
}

// ---------------------------------------------------------------- Input

// The device hands over only its active channels, packed together.
void TransportEngine::updateInputMap(const juce::AudioIODevice* device)
{
    const auto active = device != nullptr ? device->getActiveInputChannels() : juce::BigInteger();
    const auto packedIndex = [&active](int channel)
    {
        return active[channel] ? active.getBitRange(0, channel).countNumberOfSetBits() : -1;
    };
    const auto pair = inputChannel_ & ~1;
    auto left = packedIndex(pair);
    auto right = packedIndex(pair + 1);
    // Whatever was picked in the device panel beats silence.
    auto& wanted = (inputChannel_ & 1) != 0 ? right : left;
    if (wanted < 0 && !active.isZero())
        wanted = 0;
    leftInputIndex_ = left;
    rightInputIndex_ = right;
}

juce::AudioDeviceManager::AudioDeviceSetup TransportEngine::setupWithInput(bool enabled) const
{
    auto setup = deviceManager_.getAudioDeviceSetup();
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    auto* type = deviceManager_.getCurrentDeviceTypeObject();
    if (!enabled || type == nullptr)
    {
        setup.inputDeviceName.clear();
        return setup;
    }

    setup.inputChannels.setRange(inputChannel_ & ~1, 2, true);
    if (!type->hasSeparateInputsAndOutputs())
        setup.inputDeviceName = setup.outputDeviceName; // ASIO: one driver does both
    else if (setup.inputDeviceName.isEmpty())
    {
        const auto names = type->getDeviceNames(true);
        setup.inputDeviceName = names.contains(savedInputDevice_) ? savedInputDevice_ : names[type->getDefaultDeviceIndex(true)];
    }
    return setup;
}

juce::String TransportEngine::changeInput(bool enabled)
{
    const auto before = deviceManager_.getAudioDeviceSetup();
    const auto after = setupWithInput(enabled);
    if (enabled && after.inputDeviceName.isEmpty())
        return "No audio input found";

    const auto error = deviceManager_.setAudioDeviceSetup(after, true);
    if (error.isNotEmpty())
        deviceManager_.setAudioDeviceSetup(before, true); // keep the sound that worked
    else if (enabled)
        savedInputDevice_ = after.inputDeviceName;
    return error;
}

juce::String TransportEngine::setInputEnabled(bool enabled)
{
    if (output_ == Output::manual)
        return {};
    ensureRunning();
    if (enabled == isInputEnabled())
        return {};
    return changeInput(enabled);
}

bool TransportEngine::isInputEnabled() const
{
    const auto* device = deviceManager_.getCurrentAudioDevice();
    return device != nullptr && !device->getActiveInputChannels().isZero();
}

juce::StringArray TransportEngine::getInputChannelNames() const
{
    auto* device = deviceManager_.getCurrentAudioDevice();
    return device != nullptr ? device->getInputChannelNames() : juce::StringArray();
}

void TransportEngine::setInputChannel(int deviceChannel, bool stereo)
{
    {
        const Lock lock(mutex_);
        inputChannel_ = juce::jmax(0, deviceChannel);
        inputStereo_ = stereo;
        control_.inputSide = stereo ? InputSide::both : (inputChannel_ & 1) != 0 ? InputSide::right : InputSide::left;
        send();
    }
    const auto* device = deviceManager_.getCurrentAudioDevice();
    if (isInputEnabled() && !device->getActiveInputChannels()[inputChannel_])
        changeInput(true);
    else
        updateInputMap(device);
}

int TransportEngine::getInputChannel() const { return inputChannel_; }
bool TransportEngine::isInputStereo() const { return inputStereo_; }

float TransportEngine::consumeInputPeak()
{
    const auto left = core_->inputMeter(0).consume(), right = core_->inputMeter(1).consume();
    switch (control_.inputSide)
    {
        case InputSide::left: return left;
        case InputSide::right: return right;
        case InputSide::both: break;
    }
    return juce::jmax(left, right);
}

std::int64_t TransportEngine::readInput(float* destination, int count) const
{
    jassert(count <= InputTap::capacity / 2);
    return core_->inputTap().copyLatest(destination, count);
}

void TransportEngine::setMonitoringEnabled(bool enabled)
{
    const Lock lock(mutex_);
    control_.monitoring = enabled;
    send();
}

bool TransportEngine::isMonitoringEnabled() const { return control_.monitoring; }

// ---------------------------------------------------------------- Recording

juce::String TransportEngine::startRecording(const RecordingSettings& settings)
{
    if (settings.sources == 0)
        return "Choose something to record";
    ensureRunning();
    stopRecording();

    const Lock lock(mutex_);
    juce::String error;
    auto writer = createAudioFileWriter(settings.file, sampleRate_, error);
    if (writer == nullptr)
        return error;
    const auto roundTrip = juce::roundToInt(roundTripSec_ * sampleRate_) + core_->latencyFrames();
    recording_ = std::make_shared<Recording>(settings, std::move(writer), roundTrip);
    control_.recording = recording_.get();
    send();
    return {};
}

void TransportEngine::stopRecording()
{
    const Lock lock(mutex_);
    if (recording_ == nullptr)
        return;

    control_.recording = nullptr;
    retire(recording_);
    send();
    // Let the audio thread hand over its last block. It only ever touches the queue, so
    // giving up on a stuck device is safe.
    if (output_ == Output::device)
        for (int i = 0; i < 100 && core_->appliedSerial() < control_.serial; ++i)
            juce::Thread::sleep(2);
    finishRecording();
}

void TransportEngine::finishRecording()
{
    if (recording_ == nullptr)
        return;
    recording_->finish();
    lastRecording_ = recording_->status();
    recording_.reset();
}

RecordingStatus TransportEngine::getRecordingStatus()
{
    return recording_ != nullptr ? recording_->status() : lastRecording_;
}

std::unique_ptr<Mixdown> TransportEngine::createMixdown(const MixdownSettings& settings) const
{
    return std::make_unique<Mixdown>(settings, Mixdown::Parts { plan_, backing_, soundFont_, control_ });
}

// ---------------------------------------------------------------- Manual rendering

void TransportEngine::render(juce::AudioBuffer<float>& output, const juce::AudioBuffer<float>* input)
{
    jassert(output_ == Output::manual);
    const auto channel = [input](int index) { return input != nullptr && index < input->getNumChannels() ? input->getReadPointer(index) : nullptr; };
    core_->process(channel(0), channel(1), output.getArrayOfWritePointers(), output.getNumChannels(), output.getNumSamples(), 0.0);
    collectRetired();
}

void TransportEngine::changeManualRate(double sampleRate)
{
    jassert(output_ == Output::manual);
    prepareCore(sampleRate, 0.0, false);
}

} // namespace toanjam
