#pragma once

#include <atomic>
#include <cmath>
#include <memory>
#include <thread>
#include <vector>

#include <JuceHeader.h>

#include "plugins/PluginHost.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace juce::detail
{
bool dispatchNextMessageOnSystemQueue(bool returnIfNoPendingMessages); // what JUCE's own message loop calls
}

// Small plugins made in code, and the format that finds them. A plugin "file" is a text file
// ending in .toy that holds the name of the kind.
namespace toanjam::plugintest
{

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;

// Stops the process the way a bad pointer in a plugin does.
inline void crash()
{
    volatile int* nowhere = nullptr;
    *nowhere = 1;
}

class ToyEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ToyEditor(juce::AudioProcessor& processor) : juce::AudioProcessorEditor(processor)
    {
        ++open;
        setSize(240, 120);
    }
    ~ToyEditor() override
    {
        processor.editorBeingDeleted(this);
        --open;
    }
    static inline int open = 0;
};

// gain     multiplies by its level, 0.5 at first
// offset   adds 0.1, so that the order of plugins matters
// latency  passes audio on 300 samples late
// mono     one channel in and out, halves
// synth    plays a constant while a key is held
// transpose  MIDI only, an octave up
// nan      puts out rubbish
class ToyPlugin final : public juce::AudioPluginInstance
{
public:
    static constexpr int kLatency = 300;
    static inline int alive = 0;

    explicit ToyPlugin(const juce::PluginDescription& description)
        : juce::AudioPluginInstance(busesFor(description.name)), description_(description), kind_(description.name)
    {
        ++alive;
        level = kind_ == "gain" || kind_ == "mono" ? 0.5f : 1.0f;
    }
    ~ToyPlugin() override { --alive; }

    float level = 1.0f;
    int lastNote = -1;
    int blocksRun = 0;

    void changeLatency(int samples) { late_.assign(static_cast<std::size_t>(samples), {}); position_ = 0; setLatencySamples(samples); }

    void fillInPluginDescription(juce::PluginDescription& description) const override { description = description_; }
    const juce::String getName() const override { return kind_; }
    bool acceptsMidi() const override { return kind_ == "synth" || kind_ == "transpose"; }
    bool producesMidi() const override { return kind_ == "transpose"; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool hasEditor() const override { return kind_ == "gain"; }
    juce::AudioProcessorEditor* createEditor() override { return hasEditor() ? new ToyEditor(*this) : nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& state) override { state.append(&level, sizeof(level)); }
    void setStateInformation(const void* data, int size) override
    {
        if (size == sizeof(level))
            std::memcpy(&level, data, sizeof(level));
    }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto wanted = kind_ == "mono" ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        const auto fits = [&](const juce::Array<juce::AudioChannelSet>& buses) { return buses.isEmpty() || buses[0] == wanted; };
        return fits(layout.inputBuses) && fits(layout.outputBuses);
    }

    void prepareToPlay(double, int) override
    {
        if (kind_ == "latency")
            changeLatency(kLatency);
    }
    void releaseResources() override {}
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        ++blocksRun;
        for (const auto event : midi)
        {
            const auto message = event.getMessage();
            if (message.isNoteOn())
                lastNote = message.getNoteNumber();
            else if (message.isNoteOff() || message.isAllNotesOff())
                lastNote = -1;
        }
        const auto frames = audio.getNumSamples();
        if (kind_ == "gain" || kind_ == "mono")
            audio.applyGain(0, frames, level);
        if (kind_ == "mono")
            channelsSeen = audio.getNumChannels();
        if (kind_ == "transpose" && lastNote >= 0 && midi.getNumEvents() > 0)
        {
            midi.clear();
            midi.addEvent(juce::MidiMessage::noteOn(1, lastNote + 12, 1.0f), 0);
        }
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        {
            auto* samples = audio.getWritePointer(channel);
            if (kind_ == "offset")
                juce::FloatVectorOperations::add(samples, 0.1f, frames);
            if (kind_ == "nan")
                samples[frames / 2] = std::numeric_limits<float>::quiet_NaN();
            if (kind_ == "synth")
                juce::FloatVectorOperations::fill(samples, lastNote >= 0 ? 0.25f : 0.0f, frames);
        }
        if (!late_.empty())
        {
            for (int i = 0; i < frames; ++i)
            {
                auto& held = late_[position_];
                for (int channel = 0; channel < 2; ++channel)
                    std::swap(held[static_cast<std::size_t>(channel)], audio.getWritePointer(channel)[i]);
                position_ = (position_ + 1) % late_.size();
            }
        }
    }

    int channelsSeen = 0;

private:
    static BusesProperties busesFor(const juce::String& kind)
    {
        BusesProperties buses;
        const auto channels = kind == "mono" ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        if (kind != "synth" && kind != "transpose")
            buses.addBus(true, "In", channels);
        if (kind != "transpose")
            buses.addBus(false, "Out", channels);
        return buses;
    }

    const juce::PluginDescription description_;
    const juce::String kind_;
    std::vector<std::array<float, 2>> late_;
    std::size_t position_ = 0;
};

inline juce::PluginDescription describe(const juce::String& kind, const juce::String& file = {})
{
    juce::PluginDescription description;
    description.name = kind;
    description.pluginFormatName = "Toy";
    description.manufacturerName = "ToanJam";
    description.category = kind == "synth" ? "Instrument" : "Fx";
    description.version = "1.0";
    description.isInstrument = kind == "synth";
    description.uniqueId = kind.hashCode();
    description.fileOrIdentifier = file;
    if (file.isNotEmpty())
        description.lastFileModTime = juce::File(file).getLastModificationTime();
    return description;
}

inline std::unique_ptr<juce::AudioPluginInstance> make(const juce::String& kind)
{
    return std::make_unique<ToyPlugin>(describe(kind));
}

class ToyFormat final : public juce::AudioPluginFormat
{
public:
    juce::String getName() const override { return "Toy"; }
    void findAllTypesForFile(juce::OwnedArray<juce::PluginDescription>& results, const juce::String& file) override
    {
        for (const auto& kind : juce::StringArray::fromLines(juce::File(file).loadFileAsString()))
        {
            if (kind == "crash")
                crash();
            if (kind == "hang")
                juce::Thread::sleep(60000);
            if (kind.isNotEmpty() && kind != "empty")
                results.add(new juce::PluginDescription(describe(kind, file)));
        }
    }
    bool fileMightContainThisPluginType(const juce::String& file) override { return file.endsWith(".toy"); }
    juce::String getNameOfPluginFromIdentifier(const juce::String& file) override { return file; }
    bool pluginNeedsRescanning(const juce::PluginDescription& description) override
    {
        return juce::File(description.fileOrIdentifier).getLastModificationTime() != description.lastFileModTime;
    }
    bool doesPluginStillExist(const juce::PluginDescription& description) override
    {
        return juce::File(description.fileOrIdentifier).existsAsFile();
    }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }
    juce::StringArray searchPathsForPlugins(const juce::FileSearchPath& folders, bool recursive, bool) override
    {
        juce::StringArray files;
        for (const auto& file : folders.findChildFiles(juce::File::findFiles, recursive, "*.toy"))
            files.add(file.getFullPathName());
        files.sort(true);
        return files;
    }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation(const juce::PluginDescription&) const override { return false; }

private:
    void createPluginInstance(const juce::PluginDescription& description, double, int, PluginCreationCallback callback) override
    {
        if (description.name == "refuses")
            callback(nullptr, "Needs a licence");
        else
            callback(std::make_unique<ToyPlugin>(description), {});
    }
};

inline std::unique_ptr<juce::AudioPluginFormatManager> toyFormats()
{
    auto formats = std::make_unique<juce::AudioPluginFormatManager>();
    formats->addFormat(std::make_unique<ToyFormat>());
    return formats;
}

inline void pumpMessages(int milliseconds)
{
    const auto started = juce::Time::getMillisecondCounter();
    do
    {
        while (juce::detail::dispatchNextMessageOnSystemQueue(true)) {}
        juce::Thread::sleep(1);
    } while (juce::Time::getMillisecondCounter() - started < static_cast<juce::uint32>(milliseconds));
}

template <typename Condition>
bool pumpUntil(Condition condition, int limitMs = 20000)
{
    const auto started = juce::Time::getMillisecondCounter();
    while (!condition())
    {
        if (juce::Time::getMillisecondCounter() - started > static_cast<juce::uint32>(limitMs))
            return false;
        pumpMessages(5);
    }
    return true;
}

// Counts how often one thread uses the C heap, by standing in for malloc and its relatives in
// this program's import table. Elsewhere than on Windows it counts nothing.
class HeapWatch
{
public:
    static int count() { return uses_; }
    static void watchThisThread(bool on)
    {
        install();
        watching_ = on;
    }

private:
    static inline thread_local bool watching_ = false;
    static inline std::atomic<int> uses_ { 0 };

    static void note()
    {
        if (watching_)
            ++uses_;
    }

#if JUCE_WINDOWS
    static inline void* (*malloc_)(std::size_t) = nullptr;
    static inline void* (*calloc_)(std::size_t, std::size_t) = nullptr;
    static inline void* (*realloc_)(void*, std::size_t) = nullptr;
    static inline void (*free_)(void*) = nullptr;
    static void* onMalloc(std::size_t size) { note(); return malloc_(size); }
    static void* onCalloc(std::size_t count, std::size_t size) { note(); return calloc_(count, size); }
    static void* onRealloc(void* memory, std::size_t size) { note(); return realloc_(memory, size); }
    static void onFree(void* memory) { if (memory != nullptr) note(); free_(memory); }

    template <typename Function>
    static void replace(ULONG_PTR& slot, Function& original, Function replacement)
    {
        original = reinterpret_cast<Function>(slot);
        DWORD before = 0;
        VirtualProtect(&slot, sizeof(slot), PAGE_READWRITE, &before);
        slot = reinterpret_cast<ULONG_PTR>(replacement);
        VirtualProtect(&slot, sizeof(slot), before, &before);
    }

    static void install()
    {
        if (malloc_ != nullptr)
            return;
        auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
        const auto* headers = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto& directory = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        for (auto* library = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); library->Name != 0; ++library)
        {
            auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->OriginalFirstThunk);
            auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->FirstThunk);
            for (; names->u1.AddressOfData != 0; ++names, ++slots)
            {
                if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                    continue;
                const juce::String name(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name);
                if (name == "malloc")
                    replace(slots->u1.Function, malloc_, &onMalloc);
                else if (name == "calloc")
                    replace(slots->u1.Function, calloc_, &onCalloc);
                else if (name == "realloc")
                    replace(slots->u1.Function, realloc_, &onRealloc);
                else if (name == "free")
                    replace(slots->u1.Function, free_, &onFree);
            }
        }
    }
#else
    static void install() {}
#endif
};

// Runs a chain on a thread of its own in real time, as the audio device does.
class AudioThread
{
public:
    // The input is a sine on both sides, and the output is kept.
    explicit AudioThread(PluginChain& chain, double frequency = 220.0, float amplitude = 0.5f)
        : chain_(chain), frequency_(frequency), amplitude_(amplitude), thread_([this] { run(); })
    {
    }
    ~AudioThread() { stop(); }

    void stop()
    {
        stopping_ = true;
        if (thread_.joinable())
            thread_.join();
    }

    const std::vector<float>& left() const { return left_; }
    int heapUses() const { return heapUses_; }

private:
    void run()
    {
        left_.reserve(static_cast<std::size_t>(kRate * 60.0));
        juce::AudioBuffer<float> audio(2, kBlock);
        juce::MidiBuffer midi;
        midi.ensureSize(512);
        const auto before = HeapWatch::count();
        const auto started = juce::Time::getMillisecondCounterHiRes();
        for (juce::int64 frame = 0; !stopping_ && left_.size() + kBlock <= left_.capacity(); frame += kBlock)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const auto phase = juce::MathConstants<double>::twoPi * frequency_ * static_cast<double>(frame + i) / kRate;
                const auto sample = amplitude_ * static_cast<float>(std::sin(phase));
                audio.setSample(0, i, sample);
                audio.setSample(1, i, sample);
            }
            HeapWatch::watchThisThread(true);
            chain_.processBlock(audio, midi);
            HeapWatch::watchThisThread(false);
            left_.insert(left_.end(), audio.getReadPointer(0), audio.getReadPointer(0) + kBlock);
            while (juce::Time::getMillisecondCounterHiRes() - started < 1000.0 * static_cast<double>(frame + kBlock) / kRate)
                juce::Thread::sleep(1);
        }
        heapUses_ = HeapWatch::count() - before;
    }

    PluginChain& chain_;
    const double frequency_;
    const float amplitude_;
    std::vector<float> left_;
    std::atomic<bool> stopping_ { false };
    std::atomic<int> heapUses_ { 0 };
    std::thread thread_;
};

// The biggest step between neighbouring samples; a click shows up here.
inline float biggestStep(const std::vector<float>& samples)
{
    auto step = 0.0f;
    for (std::size_t i = 1; i < samples.size(); ++i)
        step = std::max(step, std::abs(samples[i] - samples[i - 1]));
    return step;
}

} // namespace toanjam::plugintest
