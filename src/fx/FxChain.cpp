#include "fx/FxChain.h"

#include "fx/FxPreset.h"

namespace toanjam
{

namespace
{
constexpr float kFullScale = 0.998f;
constexpr float kInputLimit = 16.0f;
constexpr double kOutputLimit = 4.0; // every knob at its end adds up to 80 dB; nobody behind the chain should get that

// Whether one set of values can glide into the other, or needs a path of its own.
bool canGlide(const FxValues& a, const FxValues& b)
{
    if (a.enabled != b.enabled)
        return false;
    for (const auto param : { FxParam::driveType, FxParam::ampVoicing, FxParam::cabModel, FxParam::modType,
                              FxParam::delayPingPong, FxParam::reverbType })
        if (a.isOn(infoFor(param).module) && a[param] != b[param])
            return false;

    // The order matters only between modules that are on.
    auto other = b.order.begin();
    for (const auto module : a.order)
    {
        if (!a.isOn(module))
            continue;
        while (!b.isOn(*other))
            ++other;
        if (*other++ != module)
            return false;
    }
    return true;
}

void raise(std::atomic<float>& peak, float value)
{
    if (value > peak.load(std::memory_order_relaxed))
        peak.store(value, std::memory_order_relaxed);
}
} // namespace

FxChain::FxChain()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo()).withOutput("Output", juce::AudioChannelSet::stereo()))
{
    prepareToPlay(48000.0, 512);
}

// ---------------------------------------------------------------- Message side

void FxChain::setSettings(const FxSettings& settings, Change change)
{
    auto latency = 0;
    {
        const std::scoped_lock lock(mutex_);
        settings_ = settings;
        if (change == Change::recall)
            ++recalls_;
        send();
        latency = latencyFrames();
    }
    setLatencySamples(latency);
}

void FxChain::setImpulseFolder(const juce::File& folder)
{
    const std::scoped_lock lock(mutex_);
    impulseFolder_ = folder;
    files_.clear();
    impulseKey_.clear();
    send();
}

void FxChain::send()
{
    updateImpulse();
    orders_.write({ settings_, impulse_.get(), recalls_, ++serial_ });
    collectDropped();
}

void FxChain::updateImpulse()
{
    const auto model = settings_.choice<CabModel>(FxParam::cabModel);
    const auto ownFile = model == CabModel::ownFile;
    const auto key = ownFile ? "file:" + settings_.cabinetFile : juce::String(static_cast<int>(model));
    if (key == impulseKey_)
        return;
    impulseKey_ = key;

    const fx::ImpulseSamples* own = nullptr;
    if (ownFile && settings_.cabinetFile.isNotEmpty())
    {
        auto found = files_.find(settings_.cabinetFile);
        if (found == files_.end())
            if (auto read = fx::readImpulse(impulseFolder_.getChildFile(settings_.cabinetFile)))
                found = files_.emplace(settings_.cabinetFile, std::move(*read)).first;
        if (found != files_.end())
            own = &found->second;
    }
    impulseMissing_ = ownFile && settings_.cabinetFile.isNotEmpty() && own == nullptr;

    if (impulse_ != nullptr)
        dropped_.push_back({ impulse_, serial_ + 1 });
    const auto builtIn = ownFile ? CabModel::open12 : model;
    impulse_ = std::make_shared<fx::Impulse>(fx::fitImpulse(own != nullptr ? *own : fx::makeCabinetImpulse(builtIn, clock_.sampleRate),
                                                            clock_.sampleRate));
}

void FxChain::collectDropped()
{
    const auto taken = taken_.load(std::memory_order_acquire);
    std::erase_if(dropped_, [&](const Dropped& dropped)
    {
        return static_cast<std::int32_t>(taken - dropped.serial) >= 0
               && std::none_of(inUse_.begin(), inUse_.end(), [&](const auto& used) { return used.load() == dropped.impulse.get(); });
    });
}

int FxChain::latencyFrames() const
{
    auto delay = 0.0;
    for (const auto module : { FxModule::drive, FxModule::amp })
        if (settings_.isOn(module))
            delay += paths_[0].delayOf(module);
    return juce::roundToInt(delay);
}

void FxChain::getStateInformation(juce::MemoryBlock& destination)
{
    const auto text = toJson(FxPreset { "State", {}, {}, settings_ });
    destination.replaceAll(text.toRawUTF8(), text.getNumBytesAsUTF8());
}

void FxChain::setStateInformation(const void* data, int size)
{
    if (const auto preset = presetFromJson(juce::String::fromUTF8(static_cast<const char*>(data), size)))
        setSettings(preset->settings, Change::recall);
}

// ---------------------------------------------------------------- Audio side

bool FxChain::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
           && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void FxChain::prepareToPlay(double sampleRate, int)
{
    auto latency = 0;
    {
        const std::scoped_lock lock(mutex_);
        clock_ = fx::Clock::at(sampleRate);
        for (auto& path : paths_)
            path.prepare(clock_);
        playing_ = incoming_ = -1;
        stepAt_ = 0;
        for (auto& used : inUse_)
            used.store(nullptr);
        impulseKey_.clear(); // every rate needs its own
        send();
        latency = latencyFrames();
    }
    setLatencySamples(latency);
}

void FxChain::reset()
{
    playing_ = incoming_ = -1;
    stepAt_ = 0;
    for (auto& path : paths_)
        path.silence();
}

void FxChain::step()
{
    wanted_ = orders_.read();
    switchPaths();
    const auto bpm = bpm_.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < paths_.size(); ++i)
    {
        paths_[i].control(bpm);
        inUse_[i].store(paths_[i].state() == fx::FxPath::State::idle ? nullptr : paths_[i].impulse(), std::memory_order_relaxed);
    }
    inUse_.back().store(wanted_.impulse, std::memory_order_relaxed);
    taken_.store(wanted_.serial, std::memory_order_release);
}

void FxChain::switchPaths()
{
    using State = fx::FxPath::State;
    const auto fits = [this](int index)
    {
        const auto& path = paths_[static_cast<std::size_t>(index)];
        return pathRecall_[static_cast<std::size_t>(index)] == wanted_.recall && path.impulse() == wanted_.impulse
               && canGlide(path.values(), wanted_.values);
    };
    const auto start = [this](int index)
    {
        paths_[static_cast<std::size_t>(index)].start(wanted_.values, wanted_.impulse);
        pathRecall_[static_cast<std::size_t>(index)] = wanted_.recall;
        incoming_ = index;
    };

    if (incoming_ >= 0)
    {
        auto& path = paths_[static_cast<std::size_t>(incoming_)];
        if (fits(incoming_))
            path.aim(wanted_.values);
        else if (path.state() == State::warming)
            start(incoming_); // nobody has heard it yet

        if (path.isWarm())
        {
            path.enter();
            if (playing_ >= 0)
                paths_[static_cast<std::size_t>(playing_)].leave();
            playing_ = -1;
        }
        else if (path.state() == State::playing)
        {
            playing_ = std::exchange(incoming_, -1);
        }
        return;
    }

    if (playing_ >= 0 && fits(playing_))
    {
        paths_[static_cast<std::size_t>(playing_)].aim(wanted_.values);
        return;
    }

    // Take a free path, or make one free by cutting the oldest tail short.
    auto oldest = -1;
    for (int i = 0; i < kPaths; ++i)
    {
        const auto& path = paths_[static_cast<std::size_t>(i)];
        if (path.state() == State::idle)
            return start(i);
        if (path.state() == State::stopping)
            return;
        if (path.state() == State::ringing
            && (oldest < 0 || path.ringingFrames() > paths_[static_cast<std::size_t>(oldest)].ringingFrames()))
            oldest = i;
    }
    if (oldest >= 0)
        paths_[static_cast<std::size_t>(oldest)].stop();
}

void FxChain::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    jassert(buffer.getNumChannels() >= 2);
    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    std::array<fx::Pair, fx::Clock::kMaxFrames> input, output;
    auto inputPeak = 0.0f;
    std::array<float, 2> outputPeak {};
    auto clipped = 0;
    for (int done = 0; done < buffer.getNumSamples();)
    {
        if (stepAt_ == 0)
            step();
        const auto count = juce::jmin(buffer.getNumSamples() - done, clock_.frames - stepAt_);
        for (int i = 0; i < count; ++i)
        {
            const auto clean = [](float x) { return std::isfinite(x) ? juce::jlimit(-kInputLimit, kInputLimit, x) : 0.0f; };
            const auto l = clean(left[done + i]);
            const auto r = clean(right[done + i]);
            const auto peak = juce::jmax(std::abs(l), std::abs(r));
            inputPeak = juce::jmax(inputPeak, peak);
            clipped += peak >= kFullScale ? 1 : 0;
            input[static_cast<std::size_t>(i)] = { l, r };
            output[static_cast<std::size_t>(i)] = {};
        }

        for (auto& path : paths_)
            path.process(input.data(), output.data(), count);

        for (int i = 0; i < count; ++i)
        {
            const auto sum = clamp(output[static_cast<std::size_t>(i)], kOutputLimit);
            const auto l = left[done + i] = static_cast<float>(sum.left());
            const auto r = right[done + i] = static_cast<float>(sum.right());
            outputPeak = { juce::jmax(outputPeak[0], std::abs(l)), juce::jmax(outputPeak[1], std::abs(r)) };
        }
        done += count;
        stepAt_ = (stepAt_ + count) % clock_.frames;
    }

    raise(inputPeak_, inputPeak);
    raise(outputPeak_[0], outputPeak[0]);
    raise(outputPeak_[1], outputPeak[1]);
    if (clipped > 0)
        clipped_.fetch_add(clipped, std::memory_order_relaxed);
    if (const auto heard = incoming_ >= 0 && playing_ < 0 ? incoming_ : playing_; heard >= 0)
    {
        const auto& path = paths_[static_cast<std::size_t>(heard)];
        gateOpen_.store(!path.values().isOn(FxModule::input) || path.input().isGateOpen(), std::memory_order_relaxed);
        reductionDb_.store(path.values().isOn(FxModule::compressor) ? static_cast<float>(path.compressor().reductionDb()) : 0.0f, std::memory_order_relaxed);
    }
}

} // namespace toanjam
