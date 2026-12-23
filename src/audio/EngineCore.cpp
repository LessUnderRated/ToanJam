#include "audio/EngineCore.h"

#include <cmath>
#include <limits>

namespace toanjam
{

namespace
{
constexpr double kGainRampSec = 0.015;
constexpr double kEndToleranceSec = 0.002;

const SongPlan& emptyPlan()
{
    static const SongPlan plan;
    return plan;
}
} // namespace

void EngineCore::prepare(double sampleRate, double latencySec, bool followHostTime)
{
    const auto position = positionSec();
    sampleRate_ = sampleRate;
    gainStep_ = static_cast<float>(1.0 / (sampleRate * kGainRampSec));
    backing_.prepare(sampleRate);
    equalizer_.prepare(sampleRate);
    metronome_.prepare(sampleRate);
    limiter_.prepare(sampleRate);
    clock_.prepare(sampleRate, latencySec + limiter_.latencyFrames() / sampleRate, followHostTime);

    // The sender rebuilds what depends on the sample rate; play goes on with its next state.
    control_.plan = &emptyPlan();
    control_.synth = nullptr;
    control_.backing = nullptr;
    control_.recording = nullptr;
    backing_.setReader(nullptr);
    if (mode_ != Mode::stopped)
        modeBeforePrepare_ = mode_;
    mode_ = Mode::stopped;
    beginStretch(position, false);
    snapStrips_ = true;
}

// ---------------------------------------------------------------- Control

void EngineCore::applyControl()
{
    // A crossfade in progress needs both decks; the few milliseconds it takes go unnoticed.
    const auto& next = mailbox_.read();
    if (next.serial == control_.serial || backing_.isFading())
        return;

    const auto before = control_;
    control_ = next;
    if (control_.plan == nullptr)
        control_.plan = &emptyPlan();

    if (control_.trainerSerial != before.trainerSerial || (control_.loop.isActive() && !before.loop.isActive()))
    {
        trainerRate_ = control_.trainer.startRate;
        repeats_ = 0;
    }

    applyStrips();
    const auto now = positionSec();
    if (control_.plan != before.plan || control_.synth != before.synth)
    {
        if (control_.synth != nullptr)
            control_.synth->relocate(*control_.plan, now - 0.5 * secPerFrame_);
        metronome_.relocate(*control_.plan, now - 0.5 * secPerFrame_);
    }
    if (control_.backing != before.backing)
    {
        backing_.setReader(control_.backing);
        if (mode_ == Mode::rolling)
            backing_.play(now, rate_);
    }

    applyTransport(before);
}

void EngineCore::applyStrips()
{
    auto anySolo = control_.strips[ChannelId::backing].solo;
    for (std::size_t i = ChannelId::firstTrack; i < control_.strips.size(); ++i)
        anySolo = anySolo || control_.strips[i].solo;
    for (std::size_t i = 0; i < strips_.size(); ++i)
        strips_[i].setTarget(control_.strips[i], anySolo && (i == ChannelId::backing || i >= ChannelId::firstTrack));
    if (std::exchange(snapStrips_, false)) // nothing has sounded yet, so nothing to fade from
        for (auto& strip : strips_)
            strip.snapToTarget();
}

void EngineCore::applyTransport(const EngineControl& before)
{
    const auto sought = control_.seekSerial != before.seekSerial;
    const auto commanded = control_.playSerial != before.playSerial;
    if (sought || commanded)
        rate_ = wantedRate();

    const auto& loop = control_.loop;
    const auto loopChanged = loop.enabled != before.loop.enabled || loop.startSec != before.loop.startSec
                          || loop.endSec != before.loop.endSec;
    if (loopChanged)
    {
        backing_.disarmLoop();
        outsideLoop_ = false;
        if (!sought && mode_ == Mode::rolling && loopAhead() && positionSec() >= loopEndSec())
            roll(loop.startSec, true);
    }

    auto position = positionSec();
    if (sought)
    {
        position = juce::jlimit(0.0, juce::jmax(0.0, control_.durationSec), control_.seekSec);
        outsideLoop_ = loop.isActive() && position >= loopEndSec() - kEndToleranceSec;
        clock_.setSeekSerial(control_.seekSerial);
    }

    const auto resuming = modeBeforePrepare_;
    modeBeforePrepare_ = Mode::stopped;
    if (!control_.playing)
    {
        if (commanded || sought)
            halt(position, sought);
    }
    else if ((commanded && mode_ == Mode::stopped) || (sought && mode_ == Mode::countingIn) || resuming == Mode::countingIn)
        start(position);
    else if ((sought && mode_ == Mode::rolling) || resuming == Mode::rolling)
        roll(position, sought);
    else if (sought)
        halt(position, true); // ran to the end earlier and has only been moved since
}

void EngineCore::updateRate()
{
    if (rate_ == wantedRate() || backing_.isFading())
        return;

    const auto position = positionSec();
    rate_ = wantedRate();
    if (mode_ == Mode::countingIn)
        return countIn(position, false);
    if (mode_ == Mode::rolling)
        backing_.play(position, rate_);
    beginStretch(position, false);
}

double EngineCore::rateAfterLoop() const
{
    if (!trainerActive() || (repeats_ + 1) % juce::jmax(1, control_.trainer.repeatsPerStep) != 0)
        return wantedRate();
    const auto target = control_.trainer.targetRate;
    const auto step = std::abs(control_.trainer.step);
    return trainerRate_ < target ? juce::jmin(target, trainerRate_ + step) : juce::jmax(target, trainerRate_ - step);
}

// ---------------------------------------------------------------- Transport

void EngineCore::beginStretch(double songSec, bool jumped)
{
    stretchSec_ = songSec;
    stretchFrames_ = 0;
    secPerFrame_ = rate_ / sampleRate_;
    clock_.beginStretch(songSec, mode_ == Mode::rolling ? secPerFrame_ : 0.0, rate_, jumped);
}

void EngineCore::start(double songSec)
{
    if (control_.loop.isActive() && songSec >= loopEndSec() - kEndToleranceSec)
        songSec = control_.loop.startSec;
    else if (songSec >= control_.durationSec - kEndToleranceSec)
        songSec = 0.0;
    outsideLoop_ = false;

    if (control_.countInMeasures > 0)
        countIn(songSec, true);
    else
        roll(songSec, true);
}

void EngineCore::countIn(double songSec, bool jumped)
{
    mode_ = Mode::countingIn;
    beginStretch(songSec, jumped);
    const auto frames = metronome_.startCountIn(*control_.plan, songSec, control_.countInMeasures, rate_);
    countInFrames_ = std::llround(frames);
    clock_.beginCountIn(songSec, rate_, metronome_.countInFramesPerBeat(), frames, jumped);
}

void EngineCore::roll(double songSec, bool jumped)
{
    mode_ = Mode::rolling;
    backing_.play(songSec, rate_);
    if (control_.synth != nullptr)
        control_.synth->jump(*control_.plan, songSec);
    metronome_.jump(*control_.plan, songSec);
    beginStretch(songSec, jumped);
}

void EngineCore::halt(double songSec, bool jumped)
{
    if (mode_ != Mode::stopped)
    {
        backing_.stop();
        metronome_.stopCountIn();
        if (control_.synth != nullptr)
            control_.synth->releaseAll();
    }
    mode_ = Mode::stopped;
    beginStretch(songSec, jumped);
}

void EngineCore::turnLoop()
{
    const auto next = rateAfterLoop();
    ++repeats_;
    trainerRate_ = trainerActive() ? next : trainerRate_;
    rate_ = next;

    const auto start = control_.loop.startSec;
    if (control_.countInOnLoop && control_.countInMeasures > 0)
    {
        backing_.stop();
        if (control_.synth != nullptr)
            control_.synth->releaseAll();
        countIn(start, false);
        return;
    }
    backing_.loop(start, rate_);
    if (control_.synth != nullptr)
        control_.synth->jump(*control_.plan, start);
    metronome_.jump(*control_.plan, start);
    beginStretch(start, false);
}

int EngineCore::framesUntil(double songSec) const
{
    const auto frames = std::llround((songSec - positionSec()) / secPerFrame_);
    return static_cast<int>(juce::jlimit<long long>(0, std::numeric_limits<int>::max(), frames));
}

// ---------------------------------------------------------------- Audio

void EngineCore::renderSources(int frames)
{
    auto done = 0;
    while (done < frames)
    {
        PlaySpan span;
        span.offset = done;
        span.frames = frames - done;
        span.startSec = positionSec();
        span.secPerFrame = secPerFrame_;

        if (mode_ == Mode::rolling)
        {
            const auto looping = loopAhead();
            const auto left = framesUntil(looping ? loopEndSec() : control_.durationSec);
            if (left <= 0)
            {
                if (looping)
                {
                    turnLoop();
                }
                else
                {
                    clock_.setEndedSerial(control_.playSerial);
                    halt(control_.durationSec, false);
                }
                continue;
            }
            span.rolling = true;
            span.frames = juce::jmin(span.frames, left);
            if (looping)
            {
                span.endSec = loopEndSec() - kSnapToleranceSec;
                if (!control_.countInOnLoop || control_.countInMeasures == 0)
                    backing_.armLoop(control_.loop.startSec, rateAfterLoop(), left);
            }
        }
        else if (mode_ == Mode::countingIn)
        {
            if (countInFrames_ <= 0)
            {
                roll(positionSec(), false);
                continue;
            }
            span.frames = static_cast<int>(juce::jmin<std::int64_t>(span.frames, countInFrames_));
            countInFrames_ -= span.frames;
        }

        backing_.render(backingBus_.left.data() + done, backingBus_.right.data() + done, span.frames);
        if (control_.synth != nullptr)
            control_.synth->render(*control_.plan, span);
        if (mode_ == Mode::countingIn)
            metronome_.renderCountIn(done, span.frames, clickBus_.left.data(), clickBus_.right.data());
        else
            metronome_.render(*control_.plan, span, control_.metronome, clickBus_.left.data(), clickBus_.right.data());

        if (span.rolling)
            stretchFrames_ += span.frames;
        clock_.advance(span.frames);
        done += span.frames;
    }
}

void EngineCore::runInsert(juce::AudioProcessor& processor, Bus& bus, int frames)
{
    // The processor's owner may be rewiring it; skip the block rather than wait.
    const juce::ScopedTryLock lock(processor.getCallbackLock());
    if (!lock.isLocked() || processor.isSuspended())
        return;

    float* channels[] { bus.left.data(), bus.right.data() };
    juce::AudioBuffer<float> buffer(channels, 2, frames);
    noMidi_.clear();
    processor.processBlock(buffer, noMidi_);
    for (auto* channel : channels)
        for (int i = 0; i < frames; ++i)
            if (!std::isfinite(channel[i]))
                channel[i] = 0.0f;
}

void EngineCore::renderInput(const float* left, const float* right, int frames)
{
    const std::array sources { std::pair { left, &inputBus_.left }, std::pair { right, &inputBus_.right } };
    for (std::size_t side = 0; side < sources.size(); ++side)
    {
        const auto& [source, bus] = sources[side];
        auto peak = 0.0f;
        for (std::size_t i = 0; i < static_cast<std::size_t>(frames); ++i)
        {
            (*bus)[i] = source != nullptr && std::isfinite(source[i]) ? source[i] : 0.0f;
            peak = std::max(peak, std::abs((*bus)[i]));
        }
        inputMeters_[side].push(peak);
    }

    // One side alone goes to both ears; the tuner always hears the guitar as one signal.
    const auto& a = control_.inputSide == InputSide::right ? inputBus_.right : inputBus_.left;
    const auto& b = control_.inputSide == InputSide::left ? inputBus_.left : inputBus_.right;
    Buffer mono;
    for (std::size_t i = 0; i < static_cast<std::size_t>(frames); ++i)
        mono[i] = control_.inputSide == InputSide::both ? 0.5f * (a[i] + b[i]) : a[i];
    inputTap_.push(mono.data(), frames);

    if (control_.monitoring)
    {
        std::copy_n(a.begin(), frames, processedBus_.left.begin());
        std::copy_n(b.begin(), frames, processedBus_.right.begin());
        if (control_.playAlongInsert != nullptr)
            runInsert(*control_.playAlongInsert, processedBus_, frames);
    }
    strips_[ChannelId::playAlong].process(processedBus_.left.data(), processedBus_.right.data(), frames, gainStep_);

    // The plugin host follows the play-along channel and also runs without input, since
    // it can hold instruments played over MIDI.
    if (control_.pluginHostInsert != nullptr)
    {
        runInsert(*control_.pluginHostInsert, processedBus_, frames);
        strips_[ChannelId::pluginHost].process(processedBus_.left.data(), processedBus_.right.data(), frames, gainStep_);
    }
}

void EngineCore::renderChunk(const float* inputLeft, const float* inputRight, float* left, float* right, int frames)
{
    applyControl();
    updateRate();

    for (auto* bus : { &backingBus_, &scoreBus_, &clickBus_, &processedBus_ })
        bus->clear();
    if (control_.synth != nullptr)
        control_.synth->beginChunk(*control_.plan, strips_, mode_ == Mode::rolling, positionSec());
    renderSources(frames);

    const auto strip = [this](ChannelId::Fixed id) -> MixerStrip& { return strips_[static_cast<std::size_t>(id)]; };
    equalizer_.process(control_.eq, backingBus_.left.data(), backingBus_.right.data(), frames);
    strip(ChannelId::backing).process(backingBus_.left.data(), backingBus_.right.data(), frames, gainStep_);
    strip(ChannelId::metronome).process(clickBus_.left.data(), clickBus_.right.data(), frames, gainStep_);
    if (control_.synth != nullptr)
        control_.synth->mixInto(scoreBus_.left.data(), scoreBus_.right.data(), frames, strips_);
    renderInput(inputLeft, inputRight, frames);

    if (control_.recording != nullptr)
        control_.recording->push({ inputBus_.view(), processedBus_.view(), scoreBus_.view(), backingBus_.view(), clickBus_.view() }, frames);

    for (std::size_t i = 0; i < static_cast<std::size_t>(frames); ++i)
    {
        left[i] = backingBus_.left[i] + scoreBus_.left[i] + clickBus_.left[i] + processedBus_.left[i];
        right[i] = backingBus_.right[i] + scoreBus_.right[i] + clickBus_.right[i] + processedBus_.right[i];
    }
    strip(ChannelId::master).process(left, right, frames, gainStep_);
    limiter_.process(left, right, frames);

    auto peak = 0.0f;
    for (int i = 0; i < frames; ++i)
        peak = std::max(peak, std::max(std::abs(left[i]), std::abs(right[i])));
    outputMeter_.push(peak);
}

void EngineCore::process(const float* inputLeft, const float* inputRight, float* const* outputs, int outputCount,
                         int frames, double hostSec)
{
    const juce::ScopedNoDenormals noDenormals;
    Buffer left, right;
    for (int done = 0; done < frames;)
    {
        const auto count = juce::jmin(kChunkFrames, frames - done);
        renderChunk(inputLeft != nullptr ? inputLeft + done : nullptr, inputRight != nullptr ? inputRight + done : nullptr,
                    left.data(), right.data(), count);
        if (outputCount == 1)
            for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i)
                left[i] = 0.5f * (left[i] + right[i]);
        for (int channel = 0; channel < outputCount; ++channel)
        {
            if (outputs[channel] == nullptr)
                continue;
            if (channel < 2)
                std::copy_n(channel == 0 ? left.data() : right.data(), count, outputs[channel] + done);
            else
                std::fill_n(outputs[channel] + done, count, 0.0f);
        }
        done += count;
    }
    clock_.publish(hostSec, frames);
    appliedSerial_.store(control_.serial, std::memory_order_release);
}

} // namespace toanjam
