#include <JuceHeader.h>

#include "AudioTestTools.h"

namespace toanjam
{

using namespace audiotest;

namespace
{

// A sound card made of nothing. Input channel n carries the constant level (n + 1) / 10.
class FakeDevice final : public juce::AudioIODevice
{
public:
    FakeDevice(const juce::String& name, const juce::String& type, bool hasInput)
        : juce::AudioIODevice(name, type), inputCount_(hasInput ? 8 : 0) {}
    ~FakeDevice() override { close(); }

    juce::StringArray getOutputChannelNames() override { return { "Left", "Right" }; }
    juce::StringArray getInputChannelNames() override
    {
        juce::StringArray names;
        for (int i = 0; i < inputCount_; ++i)
            names.add("In " + juce::String(i + 1));
        return names;
    }
    juce::Array<double> getAvailableSampleRates() override { return { 44100.0, 48000.0, 96000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 64, 512, 2048 }; }
    int getDefaultBufferSize() override { return 512; }

    juce::String open(const juce::BigInteger& inputs, const juce::BigInteger& outputs, double rate, int block) override
    {
        inputs_ = inputs;
        inputs_.setRange(inputCount_, 1024, false);
        outputs_ = outputs;
        rate_ = rate;
        block_ = block;
        open_ = true;
        return {};
    }
    void close() override
    {
        stop();
        open_ = false;
    }
    bool isOpen() override { return open_; }
    void start(juce::AudioIODeviceCallback* callback) override
    {
        callback->audioDeviceAboutToStart(this);
        callback_ = callback;
    }
    void stop() override
    {
        if (auto* callback = std::exchange(callback_, nullptr))
            callback->audioDeviceStopped();
    }
    bool isPlaying() override { return callback_ != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return block_; }
    double getCurrentSampleRate() override { return rate_; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return outputs_; }
    juce::BigInteger getActiveInputChannels() const override { return inputs_; }
    int getOutputLatencyInSamples() override { return 300; }
    int getInputLatencyInSamples() override { return 200; }

    void run(double seconds)
    {
        juce::AudioBuffer<float> in(juce::jmax(1, inputs_.countNumberOfSetBits()), block_), out(2, block_);
        for (int packed = 0, channel = inputs_.findNextSetBit(0); channel >= 0; channel = inputs_.findNextSetBit(channel + 1))
            juce::FloatVectorOperations::fill(in.getWritePointer(packed++), static_cast<float>(channel + 1) * 0.1f, block_);
        for (int i = 0; i < seconds * rate_ / block_; ++i)
            callback_->audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(), inputs_.countNumberOfSetBits(),
                                                        out.getArrayOfWritePointers(), 2, block_, {});
    }

    // What an ASIO driver does when its control panel changes something.
    void driverReset(double rate, int block)
    {
        auto* callback = callback_;
        close();
        open(juce::BigInteger(inputs_), juce::BigInteger(outputs_), rate, block);
        start(callback);
    }

private:
    int inputCount_;
    juce::BigInteger inputs_, outputs_;
    double rate_ = 48000.0;
    int block_ = 512;
    bool open_ = false;
    juce::AudioIODeviceCallback* callback_ = nullptr;
};

class FakeDeviceType final : public juce::AudioIODeviceType
{
public:
    explicit FakeDeviceType(bool separate) : juce::AudioIODeviceType(separate ? "Fake" : "Fake ASIO"), separate_(separate) {}

    void scanForDevices() override {}
    juce::StringArray getDeviceNames(bool wantInputs) const override
    {
        if (!separate_)
            return { "Interface" };
        return wantInputs ? juce::StringArray { "Microphone", "Line in" } : juce::StringArray { "Speakers" };
    }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    int getIndexOfDevice(juce::AudioIODevice* device, bool asInput) const override
    {
        return device != nullptr ? getDeviceNames(asInput).indexOf(device->getName()) : -1;
    }
    bool hasSeparateInputsAndOutputs() const override { return separate_; }
    juce::AudioIODevice* createDevice(const juce::String& output, const juce::String& input) override
    {
        return new FakeDevice(output.isNotEmpty() ? output : input, getTypeName(), input.isNotEmpty() || !separate_);
    }

private:
    bool separate_;
};

} // namespace

class AudioEngineDeviceTests final : public juce::UnitTest
{
public:
    AudioEngineDeviceTests() : juce::UnitTest("Audio engine on a device", "audio") {}

    void runTest() override
    {
        testInputChoice();
        testDriverReset();
        testLostDevice();
        testSavedState();
    }

private:
    static FakeDevice& device(TransportEngine& engine)
    {
        return *dynamic_cast<FakeDevice*>(engine.getDeviceManager().getCurrentAudioDevice());
    }

    static void useFake(TransportEngine& engine, bool separate)
    {
        engine.getDeviceManager().addAudioDeviceType(std::make_unique<FakeDeviceType>(separate));
    }

    void testInputChoice()
    {
        for (const auto separate : { false, true })
        {
            beginTest(separate ? "separate input and output devices" : "one driver for both sides, as ASIO has it");
            TransportEngine engine;
            useFake(engine, separate);
            expectEquals(engine.openAudioDevice(), juce::String());
            expect(!engine.isInputEnabled() && device(engine).getActiveInputChannels().isZero());
            expectEquals(engine.setInputEnabled(true), juce::String());
            const auto setup = engine.getDeviceManager().getAudioDeviceSetup();
            expectEquals(setup.inputDeviceName, juce::String(separate ? "Microphone" : "Interface"));
            expect(engine.isInputEnabled());
            expectEquals(engine.getInputChannelNames().size(), 8);

            device(engine).run(0.1);
            expectWithinAbsoluteError(engine.consumeInputPeak(), 0.1f, 1.0e-6f);
            engine.setInputChannel(1, false);
            engine.consumeInputPeak();
            device(engine).run(0.1);
            expectWithinAbsoluteError(engine.consumeInputPeak(), 0.2f, 1.0e-6f);
            engine.setInputChannel(6, false); // opens the pair it belongs to
            engine.consumeInputPeak();
            device(engine).run(0.1);
            expectWithinAbsoluteError(engine.consumeInputPeak(), 0.7f, 1.0e-6f);
            float latest = 0.0f;
            engine.readInput(&latest, 1);
            expectWithinAbsoluteError(latest, 0.7f, 1.0e-6f);
            engine.setInputChannel(6, true);
            device(engine).run(0.1);
            engine.readInput(&latest, 1);
            expectWithinAbsoluteError(latest, 0.75f, 1.0e-6f);

            expectEquals(engine.setInputEnabled(false), juce::String());
            expect(!engine.isInputEnabled());
            expect(engine.getDeviceManager().getCurrentAudioDevice() != nullptr, "the output stays open");
        }

        beginTest("a channel picked in the device panel is used when the wanted one is off");
        TransportEngine engine;
        useFake(engine, false);
        engine.openAudioDevice();
        engine.setInputEnabled(true);
        auto setup = engine.getDeviceManager().getAudioDeviceSetup();
        setup.inputChannels.clear();
        setup.inputChannels.setBit(3);
        engine.getDeviceManager().setAudioDeviceSetup(setup, true);
        device(engine).run(0.1);
        engine.consumeInputPeak();
        device(engine).run(0.1);
        expectWithinAbsoluteError(engine.consumeInputPeak(), 0.4f, 1.0e-6f);
    }

    void testDriverReset()
    {
        beginTest("a driver reset to another rate and a large buffer keeps playing");
        const auto file = juce::File::createTempFile(".wav");
        TransportEngine engine;
        useFake(engine, false);
        auto song = emptySong(120.0, 30);
        song.tracks.push_back(guitarTrack({ note(0.0, 1.0, 2, 5), note(1.5, 40.0, 3, 5) }, 48));
        engine.setSong(share(song));
        engine.play(); // opens the device by itself
        device(engine).run(1.0);
        RecordingSettings settings;
        settings.file = file;
        expectEquals(engine.startRecording(settings), juce::String());
        device(engine).run(0.5);

        device(engine).driverReset(96000.0, 2048);
        expectEquals(engine.getSampleRate(), 96000.0);
        expect(engine.isPlaying());
        expect(!engine.getRecordingStatus().active, "the take ends with the old rate");
        expectWithinAbsoluteError(engine.getRecordingStatus().seconds, 0.5, 0.02);
        expect(file.getSize() > 100000);
        engine.consumePeak(ChannelId::track(0));
        device(engine).run(1.0);
        expectWithinAbsoluteError(engine.getPositionSec(), 2.5, 0.06);
        expect(engine.consumePeak(ChannelId::track(0)) > 0.02f, "the synth was rebuilt for the new rate");
        file.deleteFile();
    }

    void testLostDevice()
    {
        beginTest("when the device goes away the song runs on silently, and the next device picks it up");
        TransportEngine engine;
        useFake(engine, true);
        engine.setSong(share(emptySong(120.0, 30)));
        engine.play();
        device(engine).run(1.0);
        engine.getDeviceManager().closeAudioDevice();
        juce::Thread::sleep(400);
        const auto silent = engine.getPositionSec();
        expect(silent > 1.2 && silent < 1.7, "at " + juce::String(silent));
        expect(engine.isPlaying());
        engine.openAudioDevice();
        device(engine).run(1.0);
        expect(engine.getPositionSec() > silent + 0.8);
        engine.stop();
        expectEquals(engine.getPositionSec(), 0.0);
    }

    void testSavedState()
    {
        beginTest("device choices come back from XML with the input still shut");
        std::unique_ptr<juce::XmlElement> state;
        {
            TransportEngine engine;
            useFake(engine, true);
            engine.openAudioDevice();
            expect(engine.createDeviceState() == nullptr, "nothing chosen yet");
            engine.setInputEnabled(true);
            auto setup = engine.getDeviceManager().getAudioDeviceSetup();
            setup.inputDeviceName = "Line in";
            setup.bufferSize = 64;
            setup.sampleRate = 44100.0;
            engine.getDeviceManager().setAudioDeviceSetup(setup, true);
            state = engine.createDeviceState();
            expect(state != nullptr);
        }
        for (int i = 0; i < 2; ++i) // a session that never opens the input must not forget it
        {
            TransportEngine engine;
            useFake(engine, true);
            expectEquals(engine.openAudioDevice(state.get()), juce::String());
            expect(!engine.isInputEnabled());
            expectEquals(device(engine).getCurrentBufferSizeSamples(), 64);
            expectEquals(engine.getSampleRate(), 44100.0);
            state = engine.createDeviceState();
            if (i == 1)
            {
                engine.setInputEnabled(true);
                expectEquals(engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName, juce::String("Line in"));
            }
        }
    }
};

static AudioEngineDeviceTests audioEngineDeviceTests;

} // namespace toanjam
