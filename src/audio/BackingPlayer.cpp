#include "audio/BackingPlayer.h"

#include <cmath>

#include "audio/PlaySpan.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4702)
#endif
#include "../../third_party/signalsmith-stretch/signalsmith-stretch.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace toanjam
{

namespace
{
constexpr double kFadeSec = 0.006;
constexpr int kMaxInputFrames = kChunkFrames * 4;
} // namespace

class BackingPlayer::Deck
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = sampleRate;
        active_ = false;
        stretch_.configure(2, static_cast<int>(sampleRate * 0.1), static_cast<int>(sampleRate * 0.025), true);
        history_.setSize(2, stretch_.seekLength());
    }

    bool isActive() const { return active_; }
    bool isFading() const { return active_ && fadeFrames_ > 0; }
    void silence() { active_ = false; }

    // Starts so that its first frame sounds after delay frames, at a level rising to full.
    void begin(const BackingReader& reader, double songSec, double rate, juce::int64 delay, int fadeFrames)
    {
        active_ = true;
        delay_ = delay;
        rate_ = rate;
        gain_ = 0.0f;
        fadeTo(1.0f, fadeFrames);

        next_ = std::llround(songSec * sampleRate_);
        inputDebt_ = 0.0;
        if (rate_ != 1.0)
            prime(reader);
    }

    void fadeTo(float target, int frames, juce::int64 delay = 0)
    {
        target_ = target;
        fadeDelay_ = delay;
        fadeFrames_ = frames;
        step_ = frames > 0 ? (target - gain_) / static_cast<float>(frames) : 0.0f;
        if (frames <= 0)
            gain_ = target;
    }

    void render(const BackingReader& reader, float* left, float* right, int frames)
    {
        const auto skipped = static_cast<int>(std::min<juce::int64>(delay_, frames));
        delay_ -= skipped;
        left += skipped;
        right += skipped;
        frames -= skipped;
        if (frames <= 0)
            return;

        std::array<float, kChunkFrames> outLeft, outRight;
        if (rate_ == 1.0)
        {
            reader.read(next_, frames, outLeft.data(), outRight.data());
            next_ += frames;
        }
        else
        {
            stretchInto(reader, outLeft.data(), outRight.data(), frames);
        }

        for (int i = 0; i < frames; ++i)
        {
            if (fadeDelay_ > 0)
            {
                --fadeDelay_;
            }
            else if (fadeFrames_ > 0)
            {
                gain_ += step_;
                if (--fadeFrames_ == 0)
                    gain_ = target_;
            }
            left[i] += outLeft[static_cast<std::size_t>(i)] * gain_;
            right[i] += outRight[static_cast<std::size_t>(i)] * gain_;
        }
        if (fadeFrames_ == 0 && gain_ == 0.0f)
            active_ = false;
    }

private:
    // Fills the vocoder with the sound around the start point and throws away what it
    // says before the start point comes out, which cancels its latency.
    void prime(const BackingReader& reader)
    {
        const auto lead = stretch_.outputLatency() + stretch_.intervalSamples();
        const auto from = next_ - std::llround(stretch_.intervalSamples() * rate_) + stretch_.inputLatency();
        const auto history = stretch_.seekLength();
        reader.read(from - history, history, history_.getWritePointer(0), history_.getWritePointer(1));
        stretch_.reset();
        stretch_.seek(history_.getArrayOfReadPointers(), history, rate_);
        next_ = from;

        std::array<float, kChunkFrames> unusedLeft, unusedRight;
        for (int done = 0; done < lead; done += kChunkFrames)
            stretchInto(reader, unusedLeft.data(), unusedRight.data(), std::min(kChunkFrames, lead - done));
    }

    void stretchInto(const BackingReader& reader, float* left, float* right, int frames)
    {
        inputDebt_ += frames * rate_;
        const auto inputFrames = static_cast<int>(std::floor(inputDebt_ + 0.5));
        inputDebt_ -= inputFrames;

        std::array<float, kMaxInputFrames> inLeft, inRight;
        reader.read(next_, inputFrames, inLeft.data(), inRight.data());
        next_ += inputFrames;
        const float* inputs[] { inLeft.data(), inRight.data() };
        float* outputs[] { left, right };
        stretch_.process(inputs, inputFrames, outputs, frames);
    }

    signalsmith::stretch::SignalsmithStretch<float> stretch_ { 1 };
    juce::AudioBuffer<float> history_;
    double sampleRate_ = 48000.0;
    double rate_ = 1.0;
    juce::int64 next_ = 0; // next frame to read
    double inputDebt_ = 0.0;
    juce::int64 delay_ = 0;
    bool active_ = false;
    float gain_ = 0.0f;
    float target_ = 0.0f;
    float step_ = 0.0f;
    juce::int64 fadeDelay_ = 0;
    int fadeFrames_ = 0;
};

BackingPlayer::BackingPlayer()
{
    for (auto& deck : decks_)
        deck = std::make_unique<Deck>();
}

BackingPlayer::~BackingPlayer() = default;

void BackingPlayer::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    fadeFrames_ = static_cast<int>(sampleRate * kFadeSec);
    for (auto& deck : decks_)
        deck->prepare(sampleRate);
    armed_ = false;
}

void BackingPlayer::setReader(const BackingReader* reader)
{
    reader_ = reader;
    for (auto& deck : decks_)
        deck->silence();
    armed_ = false;
}

bool BackingPlayer::isFading() const
{
    return decks_[0]->isFading() || decks_[1]->isFading();
}

void BackingPlayer::play(double songSec, double rate)
{
    disarmLoop();
    if (reader_ == nullptr)
        return;
    decks_[static_cast<std::size_t>(current_)]->fadeTo(0.0f, fadeFrames_);
    current_ = 1 - current_;
    // The very start of the file is meant to begin abruptly; anywhere else that would click.
    decks_[static_cast<std::size_t>(current_)]->begin(*reader_, songSec, rate, 0, songSec > 0.0 ? fadeFrames_ : 0);
}

void BackingPlayer::stop()
{
    disarmLoop();
    decks_[static_cast<std::size_t>(current_)]->fadeTo(0.0f, fadeFrames_);
}

void BackingPlayer::armLoop(double songSec, double rate, juce::int64 framesAhead)
{
    if (armed_ || reader_ == nullptr || framesAhead > fadeFrames_ + 2 * kChunkFrames || isFading())
        return;
    const auto fade = static_cast<int>(std::min<juce::int64>(fadeFrames_, framesAhead));
    decks_[static_cast<std::size_t>(1 - current_)]->begin(*reader_, songSec - fade * rate / sampleRate_, rate,
                                                         framesAhead - fade, fade);
    decks_[static_cast<std::size_t>(current_)]->fadeTo(0.0f, fade, framesAhead - fade);
    armed_ = true;
}

void BackingPlayer::loop(double songSec, double rate)
{
    if (!armed_)
        return play(songSec, rate);
    decks_[static_cast<std::size_t>(current_)]->silence();
    current_ = 1 - current_;
    armed_ = false;
}

void BackingPlayer::disarmLoop()
{
    if (!armed_)
        return;
    decks_[static_cast<std::size_t>(1 - current_)]->silence();
    decks_[static_cast<std::size_t>(current_)]->fadeTo(1.0f, fadeFrames_);
    armed_ = false;
}

void BackingPlayer::render(float* left, float* right, int frames)
{
    if (reader_ == nullptr)
        return;
    for (auto& deck : decks_)
        if (deck->isActive())
            deck->render(*reader_, left, right, frames);
}

} // namespace toanjam
