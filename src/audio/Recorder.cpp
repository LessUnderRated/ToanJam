#include "audio/Recorder.h"

namespace toanjam
{

namespace
{
constexpr int kQueueFrames = 1 << 17;
constexpr int kWriteBlock = 4096;

void addScaled(float* destination, const float* source, int frames, float gain)
{
    for (int i = 0; i < frames; ++i)
        destination[i] += source[i] * gain;
}
} // namespace

Recording::Recording(const RecordingSettings& settings, std::unique_ptr<juce::AudioFormatWriter> writer, int roundTripFrames)
    : juce::Thread("Recording")
    , settings_(settings)
    , writer_(std::move(writer))
    , sampleRate_(writer_->getSampleRate())
    , fifo_(kQueueFrames)
    , queue_(laneCount, kQueueFrames)
    , mix_(2, kWriteBlock)
{
    using Source = RecordingSettings::Source;
    const auto hasInput = (settings.sources & (Source::inputLeft | Source::inputRight | Source::processedInput)) != 0;
    delay_.assign(static_cast<std::size_t>(hasInput ? juce::jmax(0, roundTripFrames) : 0) * 2, 0.0f);
    limiter_.prepare(sampleRate_);
    startThread();
}

Recording::~Recording()
{
    finish();
}

void Recording::push(const RecordBuses& buses, int frames)
{
    if (fifo_.getFreeSpace() < frames)
    {
        damaged_ = true;
        return;
    }

    using Source = RecordingSettings::Source;
    const auto wants = [this](Source source) { return (settings_.sources & source) != 0; };
    const auto scope = fifo_.write(frames);
    auto done = 0;
    for (const auto& [start, count] : { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
    {
        if (count <= 0)
            continue;
        float* lanes[laneCount];
        for (int lane = 0; lane < laneCount; ++lane)
        {
            lanes[lane] = queue_.getWritePointer(lane, start);
            std::fill_n(lanes[lane], count, 0.0f);
        }
        const auto add = [&, offset = done, size = count](const RecordBuses::Stereo& bus, Lane left, Lane right)
        {
            addScaled(lanes[left], bus.left + offset, size, 1.0f);
            addScaled(lanes[right], bus.right + offset, size, 1.0f);
        };

        const auto left = wants(Source::inputLeft), right = wants(Source::inputRight);
        if (left && right)
            add(buses.input, liveLeft, liveRight);
        else if (left)
            add({ buses.input.left, buses.input.left }, liveLeft, liveRight);
        else if (right)
            add({ buses.input.right, buses.input.right }, liveLeft, liveRight);
        if (wants(Source::processedInput))
            add(buses.processed, liveLeft, liveRight);
        if (wants(Source::score))
            add(buses.score, playedLeft, playedRight);
        if (wants(Source::backing))
            add(buses.backing, playedLeft, playedRight);
        if (wants(Source::metronome))
            add(buses.metronome, playedLeft, playedRight);
        done += count;
    }
    framesQueued_.fetch_add(frames, std::memory_order_relaxed);
}

void Recording::drain()
{
    while (fifo_.getNumReady() > 0)
    {
        const auto scope = fifo_.read(juce::jmin(kWriteBlock, fifo_.getNumReady()));
        for (const auto& [start, count] : { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
        {
            if (count <= 0)
                continue;
            auto* left = mix_.getWritePointer(0);
            auto* right = mix_.getWritePointer(1);
            for (int i = 0; i < count; ++i)
            {
                auto heardLeft = queue_.getSample(playedLeft, start + i);
                auto heardRight = queue_.getSample(playedRight, start + i);
                if (!delay_.empty())
                {
                    std::swap(heardLeft, delay_[delayIndex_]);
                    std::swap(heardRight, delay_[delayIndex_ + 1]);
                    delayIndex_ = (delayIndex_ + 2) % delay_.size();
                }
                left[i] = queue_.getSample(liveLeft, start + i) + heardLeft;
                right[i] = queue_.getSample(liveRight, start + i) + heardRight;
            }
            limiter_.process(left, right, count);
            meter_.push(mix_.getMagnitude(0, count));
            if (!writer_->writeFromAudioSampleBuffer(mix_, 0, count))
                damaged_ = true;
        }
    }
}

void Recording::run()
{
    while (!threadShouldExit())
    {
        drain();
        wait(15);
    }
    drain();
}

void Recording::finish()
{
    if (writer_ == nullptr)
        return;
    stopThread(-1);
    writer_.reset(); // closes the file
}

RecordingStatus Recording::status()
{
    RecordingStatus status;
    status.active = writer_ != nullptr;
    status.seconds = static_cast<double>(framesQueued_.load()) / sampleRate_;
    status.peak = meter_.consume();
    status.damaged = damaged_;
    status.file = settings_.file;
    return status;
}

} // namespace toanjam
