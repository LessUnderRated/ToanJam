#include "audio/BackingTrack.h"

#include <cmath>
#include <limits>

namespace toanjam
{

namespace
{
constexpr int kDecodeBlock = 1 << 16;
constexpr int kZeroCrossings = 24;

double besselI0(double x)
{
    auto sum = 1.0, term = 1.0;
    for (int k = 1; term > sum * 1.0e-12; ++k)
    {
        term *= (x * 0.5 / k) * (x * 0.5 / k);
        sum += term;
    }
    return sum;
}
} // namespace

class BackingTrack::Decoder final : public juce::Thread
{
public:
    Decoder(BackingTrack& track, std::unique_ptr<juce::AudioFormatReader> reader)
        : juce::Thread("Backing decoder"), track_(track), reader_(std::move(reader))
    {
        startThread();
    }

    ~Decoder() override { stopThread(-1); }

    void run() override
    {
        const auto length = track_.lengthFrames();
        for (juce::int64 at = 0; at < length && !threadShouldExit(); at += kDecodeBlock)
        {
            const auto count = static_cast<int>(juce::jmin<juce::int64>(kDecodeBlock, length - at));
            reader_->read(&track_.samples_, static_cast<int>(at), count, at, true, true);
            track_.ready_.store(at + count, std::memory_order_release);
        }
        reader_.reset();
    }

private:
    BackingTrack& track_;
    std::unique_ptr<juce::AudioFormatReader> reader_;
};

BackingTrack::BackingTrack(juce::AudioBuffer<float> samples, double sampleRate, juce::int64 ready)
    : samples_(std::move(samples)), sampleRate_(sampleRate), ready_(ready)
{
}

BackingTrack::~BackingTrack() = default;

std::shared_ptr<BackingTrack> BackingTrack::open(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0 || reader->numChannels < 1
        || reader->lengthInSamples > std::numeric_limits<int>::max())
        return nullptr;

    juce::AudioBuffer<float> samples(juce::jlimit(1, 2, static_cast<int>(reader->numChannels)),
                                     static_cast<int>(reader->lengthInSamples));
    const auto rate = reader->sampleRate;
    std::shared_ptr<BackingTrack> track(new BackingTrack(std::move(samples), rate, 0));
    track->decoder_ = std::make_unique<Decoder>(*track, std::move(reader));
    return track;
}

std::shared_ptr<BackingTrack> BackingTrack::fromBuffer(juce::AudioBuffer<float> samples, double sampleRate)
{
    const auto length = samples.getNumSamples();
    return std::shared_ptr<BackingTrack>(new BackingTrack(std::move(samples), sampleRate, length));
}

BackingReader::BackingReader(std::shared_ptr<const BackingTrack> track, double deviceRate)
    : track_(std::move(track)), deviceRate_(deviceRate), ratio_(track_->sampleRate() / deviceRate)
{
    if (track_->sampleRate() == deviceRate)
        return;

    // Kaiser windowed sinc, cut off just below the lower of the two Nyquist limits.
    const auto cutoff = 0.96 * std::min(1.0, 1.0 / ratio_);
    halfWidth_ = static_cast<int>(std::ceil(kZeroCrossings / cutoff));
    const auto taps = halfWidth_ * 2;
    const auto windowScale = 1.0 / besselI0(9.0);
    kernel_.resize(static_cast<std::size_t>((kPhases + 1) * taps));
    for (int phase = 0; phase <= kPhases; ++phase)
    {
        auto* row = kernel_.data() + phase * taps;
        auto sum = 0.0;
        for (int tap = 0; tap < taps; ++tap)
        {
            const auto x = tap - (halfWidth_ - 1) - static_cast<double>(phase) / kPhases;
            const auto edge = x / halfWidth_;
            const auto window = std::abs(edge) < 1.0 ? besselI0(9.0 * std::sqrt(1.0 - edge * edge)) * windowScale : 0.0;
            const auto angle = juce::MathConstants<double>::pi * x * cutoff;
            const auto value = window * (std::abs(angle) < 1.0e-9 ? cutoff : cutoff * std::sin(angle) / angle);
            row[tap] = static_cast<float>(value);
            sum += value;
        }
        for (int tap = 0; tap < taps; ++tap)
            row[tap] = static_cast<float>(row[tap] / sum);
    }
}

void BackingReader::read(juce::int64 firstFrame, int frames, float* left, float* right) const
{
    if (kernel_.empty())
    {
        const auto from = juce::jlimit<juce::int64>(0, frames, -firstFrame);
        const auto to = juce::jlimit<juce::int64>(from, frames, track_->readyFrames() - firstFrame);
        float* outputs[] { left, right };
        for (int channel = 0; channel < 2; ++channel)
        {
            auto* output = outputs[channel];
            std::fill_n(output, from, 0.0f);
            if (to > from)
                std::copy_n(track_->channel(channel) + firstFrame + from, to - from, output + from);
            std::fill_n(output + to, frames - to, 0.0f);
        }
        return;
    }

    resample(firstFrame, frames, track_->channel(0), left);
    if (track_->channel(1) != track_->channel(0))
        resample(firstFrame, frames, track_->channel(1), right);
    else
        std::copy_n(left, frames, right);
}

void BackingReader::resample(juce::int64 firstFrame, int frames, const float* source, float* output) const
{
    const auto ready = track_->readyFrames();
    const auto taps = halfWidth_ * 2;
    for (int i = 0; i < frames; ++i)
    {
        const auto position = static_cast<double>(firstFrame + i) * ratio_;
        const auto whole = static_cast<juce::int64>(std::floor(position));
        const auto phase = (position - static_cast<double>(whole)) * kPhases;
        const auto row = static_cast<int>(phase);
        const auto blend = static_cast<float>(phase - row);
        const auto* a = kernel_.data() + row * taps;
        const auto* b = a + taps;

        const auto start = whole - (halfWidth_ - 1);
        const auto first = static_cast<int>(juce::jlimit<juce::int64>(0, taps, -start));
        const auto last = static_cast<int>(juce::jlimit<juce::int64>(first, taps, ready - start));
        auto sumA = 0.0f, sumB = 0.0f;
        for (int tap = first; tap < last; ++tap)
        {
            const auto sample = source[start + tap];
            sumA += sample * a[tap];
            sumB += sample * b[tap];
        }
        output[i] = sumA + blend * (sumB - sumA);
    }
}

} // namespace toanjam
