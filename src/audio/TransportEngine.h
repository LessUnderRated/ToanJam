#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <JuceHeader.h>

#include "audio/AudioTypes.h"
#include "audio/BackingTrack.h"
#include "audio/Mixdown.h"
#include "audio/Recorder.h"
#include "audio/SilentDevice.h"
#include "song/SongTypes.h"

namespace toanjam
{

// Playback, mixing, input and recording. Call everything from the message thread, except the
// functions marked "any thread". Changes take effect within a block and never wait for the
// audio thread; the behaviour of loops and the trainer while playing is described at EngineCore.
class TransportEngine final : private juce::AudioIODeviceCallback, private juce::Timer
{
public:
    using Listener = std::function<void()>;

    enum class Output
    {
        device, // a sound card, or a silent stand-in when there is none
        manual  // nothing runs by itself; call render(). For tests.
    };

    explicit TransportEngine(Output output = Output::device);
    ~TransportEngine() override;

    void setListener(Listener listener); // called by advanceFrame() while the playhead moves

    // Notes for the synth, beats for the click. Cheap enough for every step of a drag, and
    // playback, loop and mixer carry on across it.
    void setSong(std::shared_ptr<const Song> song);
    // Recorded instruments for the score tracks; null goes back to the built-in synth. Load
    // big banks on a background thread with SoundFont::load() and hand them over here.
    void setSoundFont(std::shared_ptr<const SoundFont> font);
    std::shared_ptr<const SoundFont> getSoundFont() const;

    void setLoopRegion(double startSec, double endSec, bool enabled);
    void clearLoop();
    LoopRegion getLoopRegion() const;
    void setSpeedTrainer(const SpeedTrainer& trainer);
    SpeedTrainer getSpeedTrainer() const;

    void setMetronomeEnabled(bool enabled);
    bool isMetronomeEnabled() const;
    void setCountInMeasures(int measures); // 0 = off
    int getCountInMeasures() const;
    void setCountInOnLoop(bool enabled); // also count in each time the loop comes round
    bool isCountInOnLoop() const;
    // Beats left in the running count-in, 0 when not counting. Any thread.
    int getCountInBeatsRemaining() const;

    // A score track nobody has set follows the song: its volume and pan, and muted when the
    // song brings its own recording. resetTrackChannels() returns all of them to that.
    void setChannel(ChannelId id, const ChannelState& state);
    ChannelState getChannel(ChannelId id) const;
    ChannelState getDefaultChannel(ChannelId id) const;
    void resetTrackChannels();
    float consumePeak(ChannelId id);

    void setBackingEq(const BackingEq& eq);
    BackingEq getBackingEq() const;

    double getPositionSec() const;  // what is heard right now; any thread, any frame rate
    double getPlaybackRate() const; // the live rate, also under the trainer; any thread
    bool isPlaying() const;         // any thread
    double getDurationSec() const;  // any thread
    bool hasBackingAudio() const;
    bool isBackingReady() const; // all of it is decoded; until then the later parts are silent

    void setDurationSec(double durationSec);
    void setPlaybackRate(double rate); // 0.25-2
    void setOutputGain(float gain);    // the master channel's gain
    float getOutputGain() const;
    float consumeOutputPeak(); // after the limiter; does not disturb the master channel's meter
    void loadBackingFile(const std::string& path); // empty or unreadable = none
    void seek(double positionSec);
    void play();
    void pause();
    void stop();
    void togglePlayPause();

    void advanceFrame();

    // ---- Device. Nothing is opened before openAudioDevice() or the first play().
    // Takes the state createDeviceState() gave earlier, or null for the default output.
    juce::String openAudioDevice(const juce::XmlElement* savedState = nullptr); // returns an error or nothing
    std::unique_ptr<juce::XmlElement> createDeviceState() const; // null while on defaults
    juce::AudioDeviceManager& getDeviceManager();
    double getSampleRate() const;

    // ---- Input. The guitar comes from one device channel, or from it and its neighbour.
    juce::String setInputEnabled(bool enabled); // opens or closes the input side; returns an error or nothing
    bool isInputEnabled() const;
    juce::StringArray getInputChannelNames() const;
    void setInputChannel(int deviceChannel, bool stereo);
    int getInputChannel() const;
    bool isInputStereo() const;
    float consumeInputPeak(); // before any processing
    // The newest dry input, mono, oldest sample first. Returns the count of samples ever
    // received, so a tuner can tell whether anything is new. Any thread.
    std::int64_t readInput(float* destination, int count) const;

    // Hear the input through the play-along channel. The input has to be opened as well.
    void setMonitoringEnabled(bool enabled);
    bool isMonitoringEnabled() const;
    // Puts a processor into the play-along channel (a built-in effect chain) or the plugin
    // host channel behind it. The engine sets it to two in, two out, and prepares it again when
    // the device changes. The previous one is let go once the audio thread is done with it.
    void setInsert(ChannelId id, std::shared_ptr<juce::AudioProcessor> processor);

    // ---- Recording
    juce::String startRecording(const RecordingSettings& settings); // returns an error or nothing
    void stopRecording(); // the file is complete on return
    RecordingStatus getRecordingStatus();
    // The song as mixed now, ready to run on a background thread.
    std::unique_ptr<Mixdown> createMixdown(const MixdownSettings& settings) const;

    // ---- Output::manual only
    void render(juce::AudioBuffer<float>& output, const juce::AudioBuffer<float>* input = nullptr);
    void changeManualRate(double sampleRate); // what a device does when it restarts

private:
    struct Retired
    {
        std::shared_ptr<const void> object;
        std::uint64_t serial;
    };

    void audioDeviceIOCallbackWithContext(const float* const* inputs, int inputCount, float* const* outputs, int outputCount,
                                          int frames, const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void timerCallback() override;

    void ensureRunning();
    void prepareCore(double sampleRate, double latencySec, bool followHostTime);
    void send();
    void settle();
    void expectRate(bool trainerRestarts);
    void updateStrips();
    void retire(std::shared_ptr<const void> object);
    void collectRetired();
    void updateDuration();
    void updateSynth();
    void finishRecording();
    void updateInputMap(const juce::AudioIODevice* device);
    juce::String changeInput(bool enabled);
    void prepareInsert(juce::AudioProcessor& processor) const;
    juce::AudioDeviceManager::AudioDeviceSetup setupWithInput(bool enabled) const;

    const Output output_;
    Listener listener_;
    double lastShownSec_ = -1.0;

    // Guards the sending side against a device restarting on another thread. The audio
    // thread never takes it.
    mutable std::recursive_mutex mutex_;
    std::unique_ptr<EngineCore> core_;
    EngineControl control_;
    bool consuming_ = false; // something calls process()
    std::vector<Retired> retired_;

    std::shared_ptr<const Song> song_;
    std::shared_ptr<const SongPlan> plan_;
    std::shared_ptr<ScoreSynth> synth_;
    std::shared_ptr<const SoundFont> soundFont_;
    std::shared_ptr<const BackingTrack> backing_;
    std::shared_ptr<const BackingReader> reader_;
    std::map<int, ChannelState> channels_;
    std::map<int, std::shared_ptr<juce::AudioProcessor>> inserts_;
    std::shared_ptr<Recording> recording_;
    RecordingStatus lastRecording_;

    juce::AudioDeviceManager deviceManager_;
    SilentDevice silentDevice_;
    bool deviceOpened_ = false;
    bool closing_ = false;
    juce::String savedInputDevice_;
    int inputChannel_ = 0;
    bool inputStereo_ = false;
    std::atomic<int> leftInputIndex_ { -1 };
    std::atomic<int> rightInputIndex_ { -1 };
    double sampleRate_ = 48000.0;
    double roundTripSec_ = 0.0;

    std::optional<double> durationOverride_;
    std::atomic<double> durationSec_ { 0.0 };
    std::atomic<bool> playing_ { false };
    std::atomic<std::uint32_t> playSerial_ { 0 };
    std::atomic<double> soughtSec_ { 0.0 };
    std::atomic<std::uint32_t> seekSerial_ { 0 };
    std::atomic<double> expectedRate_ { 1.0 };
    std::atomic<std::uint64_t> expectedRateSerial_ { 0 };
};

} // namespace toanjam
