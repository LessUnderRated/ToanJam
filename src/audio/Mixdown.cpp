#include "audio/Mixdown.h"

#include "audio/AudioFileWriter.h"

namespace toanjam
{

namespace
{
constexpr int kBlock = 4096;
constexpr double kLongestTailSec = 4.0;
constexpr float kSilence = 3.0e-5f;
} // namespace

Mixdown::Mixdown(const MixdownSettings& settings, Parts parts)
    : settings_(settings)
    , parts_(std::move(parts))
    , sampleRate_(parts_.backing != nullptr ? parts_.backing->sampleRate() : 48000.0)
    , synth_(std::make_unique<ScoreSynth>(*parts_.plan, sampleRate_, parts_.soundFont))
    , core_(std::make_unique<EngineCore>())
{
    if (parts_.backing != nullptr)
        reader_ = std::make_unique<BackingReader>(parts_.backing, sampleRate_);

    auto& control = parts_.control;
    control.serial = 1;
    control.playing = true;
    control.playSerial = 1;
    control.seekSec = 0.0;
    control.seekSerial = 1;
    control.rate = 1.0;
    control.loop = {};
    control.trainer = {};
    control.metronome = settings.metronome;
    control.countInMeasures = 0;
    control.monitoring = false;
    control.strips[ChannelId::master] = {};
    control.plan = parts_.plan.get();
    control.synth = synth_.get();
    control.backing = reader_.get();
    control.playAlongInsert = control.pluginHostInsert = nullptr;
    control.recording = nullptr;

    core_->prepare(sampleRate_, 0.0, false);
    core_->send(control);
}

Mixdown::~Mixdown() = default;

juce::String Mixdown::run(const std::function<bool(double)>& progress)
{
    while (parts_.backing != nullptr && !parts_.backing->isReady())
    {
        if (!progress(0.0))
            return {};
        juce::Thread::sleep(20);
    }

    juce::String error;
    auto writer = createAudioFileWriter(settings_.file, sampleRate_, error);
    if (writer == nullptr)
        return error;

    juce::AudioBuffer<float> block(2, kBlock);
    const auto length = static_cast<juce::int64>(std::ceil(parts_.control.durationSec * sampleRate_));
    const auto longest = length + static_cast<juce::int64>(kLongestTailSec * sampleRate_);
    auto toSkip = core_->latencyFrames();
    for (juce::int64 written = 0; written < longest;)
    {
        if (!progress(juce::jmin(1.0, static_cast<double>(written) / static_cast<double>(juce::jmax<juce::int64>(1, length)))))
        {
            writer.reset();
            settings_.file.deleteFile();
            return {};
        }
        core_->process(nullptr, nullptr, block.getArrayOfWritePointers(), 2, kBlock, 0.0);
        const auto frames = static_cast<int>(juce::jmin<juce::int64>(kBlock - toSkip, longest - written));
        if (written > length && block.getMagnitude(toSkip, frames) < kSilence)
            break;
        if (!writer->writeFromAudioSampleBuffer(block, toSkip, frames))
            return "Could not write to " + settings_.file.getFullPathName();
        written += frames;
        toSkip = 0;
    }
    if (!writer->flush() && writer->getFormatName().containsIgnoreCase("wav"))
        return "Could not finish " + settings_.file.getFullPathName();
    progress(1.0);
    return {};
}

} // namespace toanjam
