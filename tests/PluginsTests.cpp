#include <JuceHeader.h>

#include "PluginFixture.h"
#include "audio/TransportEngine.h"

namespace toanjam
{

using namespace plugintest;

namespace
{
using Wire = PluginChain::Wire;
constexpr auto kIn = PluginChain::kInput;
constexpr auto kOut = PluginChain::kOutput;
constexpr auto kMidi = PluginChain::kMidi;

// The library knows every toy without a scan having taken place.
PluginChain::Loader toyLoader(juce::StringArray unknown = {})
{
    return [unknown](const juce::PluginDescription& description, double, int, juce::String& problem)
               -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (!unknown.contains(description.name))
            return std::make_unique<ToyPlugin>(description);
        problem = "Not found on this computer";
        return nullptr;
    };
}

ToyPlugin& toy(const PluginChain& chain, int id)
{
    return dynamic_cast<ToyPlugin&>(*chain.plugin(id));
}

// Lets a change take effect while no audio thread runs.
void settle(PluginChain& chain)
{
    juce::AudioBuffer<float> audio(2, kBlock);
    juce::MidiBuffer midi;
    for (int i = 0; i < 40; ++i)
    {
        audio.clear();
        chain.processBlock(audio, midi);
        pumpMessages(1);
    }
}

// Feeds steady levels and returns the last sample that comes out on each side.
std::pair<float, float> levelsAfter(PluginChain& chain, float left, float right, int blocks = 12)
{
    settle(chain);
    juce::AudioBuffer<float> audio(2, kBlock);
    juce::MidiBuffer midi;
    for (int block = 0; block < blocks; ++block)
    {
        juce::FloatVectorOperations::fill(audio.getWritePointer(0), left, kBlock);
        juce::FloatVectorOperations::fill(audio.getWritePointer(1), right, kBlock);
        chain.processBlock(audio, midi);
    }
    return { audio.getSample(0, kBlock - 1), audio.getSample(1, kBlock - 1) };
}

bool has(const PluginChain& chain, const Wire& wire)
{
    const auto wires = chain.wires();
    return std::find(wires.begin(), wires.end(), wire) != wires.end();
}

void prepare(PluginChain& chain)
{
    chain.setPlayConfigDetails(2, 2, kRate, kBlock);
    chain.prepareToPlay(kRate, kBlock);
}
} // namespace

class PluginChainTests final : public juce::UnitTest
{
public:
    PluginChainTests() : juce::UnitTest("Plugin chain", "plugins") {}

    void runTest() override
    {
        testSignalFlow();
        testMidi();
        testWiring();
        testLatency();
        testBypass();
        testLevels();
        testChangesWhilePlaying();
        testBypassWhilePlaying();
        testSaving();
        testMissing();
        testLifetime();
        testDeviceThread();
        testInEngine();
    }

private:
    void expectLevels(PluginChain& chain, float left, float right, float wantedLeft, float wantedRight)
    {
        const auto [gotLeft, gotRight] = levelsAfter(chain, left, right);
        expectWithinAbsoluteError(gotLeft, wantedLeft, 1.0e-4f);
        expectWithinAbsoluteError(gotRight, wantedRight, 1.0e-4f);
    }

    void testSignalFlow()
    {
        beginTest("signal flow");
        PluginChain chain;
        prepare(chain);
        expectLevels(chain, 0.4f, -0.2f, 0.4f, -0.2f);

        const auto gain = chain.add(make("gain"));
        expectLevels(chain, 0.4f, -0.2f, 0.2f, -0.1f);
        const auto offset = chain.add(make("offset"));
        expectLevels(chain, 0.4f, -0.2f, 0.3f, 0.0f); // gain first, then offset

        const auto between = chain.add(make("gain"), Wire { { gain, 0 }, { offset, 0 } });
        expectLevels(chain, 0.4f, -0.2f, 0.2f, 0.05f);
        const auto nodes = chain.nodes();
        expect(nodes[0].position.x < nodes[2].position.x && nodes[2].position.x < nodes[1].position.x, "in signal order on screen");

        chain.remove(between);
        chain.remove(gain);
        expectLevels(chain, 0.4f, -0.2f, 0.5f, -0.1f); // the wires closed up again
        chain.remove(offset);
        expectLevels(chain, 0.4f, -0.2f, 0.4f, -0.2f);

        // A mono plugin hears both sides and is heard on both.
        const auto mono = chain.add(make("mono"));
        expectLevels(chain, 0.4f, 0.2f, 0.15f, 0.15f);
        expectEquals(toy(chain, mono).channelsSeen, 1);

        // Rubbish from a plugin goes no further.
        chain.add(make("nan"));
        expectLevels(chain, 0.4f, 0.2f, 0.0f, 0.0f);
        chain.clear();
        expectLevels(chain, 0.4f, 0.2f, 0.4f, 0.2f);
    }

    void testMidi()
    {
        beginTest("instruments and MIDI");
        PluginChain chain;
        prepare(chain);
        const auto synth = chain.add(make("synth"));
        expect(has(chain, { { kIn, kMidi }, { synth, kMidi } }));
        expectLevels(chain, 0.1f, 0.1f, 0.1f, 0.1f);

        const auto send = [&](juce::MidiMessage message)
        {
            message.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
            chain.pushMidi(message);
        };
        send(juce::MidiMessage::noteOn(1, 60, 0.8f));
        expect(chain.consumeMidiActivity() && !chain.consumeMidiActivity());
        expectLevels(chain, 0.1f, 0.1f, 0.35f, 0.35f); // next to the guitar, not instead of it

        // An effect added later treats both.
        chain.add(make("gain"));
        expectLevels(chain, 0.1f, 0.1f, 0.175f, 0.175f);
        send(juce::MidiMessage::noteOff(1, 60));
        expectLevels(chain, 0.1f, 0.1f, 0.05f, 0.05f);

        // Pulling the wire ends the notes it held.
        send(juce::MidiMessage::noteOn(1, 60, 0.8f));
        settle(chain);
        expectEquals(toy(chain, synth).lastNote, 60);
        expect(chain.disconnect({ { kIn, kMidi }, { synth, kMidi } }));
        settle(chain);
        expectEquals(toy(chain, synth).lastNote, -1);

        // A MIDI effect feeds the instrument that follows it.
        chain.clear();
        const auto transpose = chain.add(make("transpose"));
        const auto second = chain.add(make("synth"));
        expect(has(chain, { { transpose, kMidi }, { second, kMidi } }));
        expect(!has(chain, { { kIn, kMidi }, { second, kMidi } }));
        send(juce::MidiMessage::noteOn(1, 60, 0.8f));
        settle(chain);
        expectEquals(toy(chain, second).lastNote, 72);
    }

    void testWiring()
    {
        beginTest("wiring rules");
        PluginChain chain;
        prepare(chain);
        const auto a = chain.add(make("gain"));
        const auto b = chain.add(make("offset"));
        expect(!chain.canConnect({ { b, 0 }, { a, 0 } }), "no loops");
        expect(!chain.canConnect({ { a, 0 }, { a, 0 } }), "not to itself");
        expect(!chain.canConnect({ { a, 0 }, { b, 0 } }), "already there");
        expect(!chain.canConnect({ { kIn, kMidi }, { a, 0 } }), "MIDI is not audio");
        expect(!chain.canConnect({ { kIn, kMidi }, { a, kMidi } }), "this plugin takes no MIDI");
        expect(!chain.canConnect({ { kOut, 0 }, { a, 0 } }), "nothing comes out of the output");

        // Two branches side by side add up, and removing one leaves the other alone.
        chain.clear();
        const auto left = chain.add(make("gain"));
        const auto right = chain.add(make("gain"));
        for (int side = 0; side < 2; ++side)
            chain.disconnect({ { left, side }, { right, side } });
        expect(chain.connect(kIn, right, false) && chain.connect(left, kOut, false));
        expect(!chain.connect(kIn, right, false), "nothing left to connect");
        expectLevels(chain, 0.2f, 0.1f, 0.2f, 0.1f);
        chain.remove(right);
        expectLevels(chain, 0.2f, 0.1f, 0.1f, 0.05f);
        expect(!has(chain, { { kIn, 0 }, { kOut, 0 } }));

        chain.disconnect({ { left, 1 }, { kOut, 1 } });
        expectLevels(chain, 0.2f, 0.1f, 0.1f, 0.0f);

        // Tidying puts branches under each other and later plugins further right.
        const auto after = chain.add(make("offset"));
        chain.move(after, { -50.0f, 900.0f });
        chain.arrange();
        const auto nodes = chain.nodes();
        expect(nodes[1].position.x >= nodes[0].position.x + PluginChain::kColumnWidth);
        expectEquals(nodes[1].position.y, 0.0f);

        // Long chains stay quick to build, wire and tidy.
        chain.clear();
        const auto started = juce::Time::getMillisecondCounter();
        for (int i = 0; i < 40; ++i)
            chain.add(make("offset"));
        chain.arrange();
        expect(juce::Time::getMillisecondCounter() - started < 2000);
        expectLevels(chain, 0.2f, 0.1f, 4.2f, 4.1f);
    }

    void testLatency()
    {
        beginTest("latency");
        PluginChain chain;
        prepare(chain);
        expectEquals(chain.getLatencySamples(), 0);
        const auto late = chain.add(make("latency"));
        settle(chain);
        expectEquals(chain.getLatencySamples(), ToyPlugin::kLatency);

        // The dry branch waits for the late one, so an impulse arrives once and whole.
        chain.connect(kIn, kOut, false);
        settle(chain);
        expectWithinAbsoluteError(impulseAt(chain, ToyPlugin::kLatency), 2.0f, 1.0e-5f);

        // A bypassed plugin keeps its delay.
        chain.setBypassed(late, true);
        settle(chain);
        expectWithinAbsoluteError(impulseAt(chain, ToyPlugin::kLatency), 2.0f, 1.0e-5f);

        // A plugin may change its mind.
        chain.setBypassed(late, false);
        toy(chain, late).changeLatency(77);
        settle(chain);
        expectEquals(chain.getLatencySamples(), 77);
        expectWithinAbsoluteError(impulseAt(chain, 77), 2.0f, 1.0e-5f);
        chain.remove(late);
        settle(chain);
        expectEquals(chain.getLatencySamples(), 0);
    }

    static float impulseAt(PluginChain& chain, int frame)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> audio(2, kBlock);
        juce::MidiBuffer midi;
        for (int block = 0; block < 4; ++block)
        {
            audio.clear();
            if (block == 0)
                audio.setSample(0, 0, 1.0f);
            chain.processBlock(audio, midi);
            out.insert(out.end(), audio.getReadPointer(0), audio.getReadPointer(0) + kBlock);
        }
        return out[static_cast<std::size_t>(frame)];
    }

    void testBypass()
    {
        beginTest("bypass");
        PluginChain chain;
        prepare(chain);
        const auto gain = chain.add(make("gain"));
        chain.setBypassed(gain, true);
        expect(chain.nodes()[0].bypassed);
        expectLevels(chain, 0.4f, 0.2f, 0.4f, 0.2f);

        // It runs on for a while so that its tail ends, and then costs nothing.
        juce::AudioBuffer<float> audio(2, kBlock);
        juce::MidiBuffer midi;
        for (int block = 0; block < static_cast<int>(5.0 * kRate) / kBlock; ++block)
            chain.processBlock(audio, midi);
        const auto before = toy(chain, gain).blocksRun;
        chain.processBlock(audio, midi);
        expectEquals(toy(chain, gain).blocksRun, before);
        chain.setBypassed(gain, false);
        expectLevels(chain, 0.4f, 0.2f, 0.2f, 0.1f);

        // A bypassed instrument is silent and lets go of its keys.
        chain.clear();
        const auto synth = chain.add(make("synth"));
        chain.pushMidi(juce::MidiMessage::noteOn(1, 60, 0.8f));
        expectLevels(chain, 0.0f, 0.0f, 0.25f, 0.25f);
        chain.setBypassed(synth, true);
        expectLevels(chain, 0.1f, 0.1f, 0.1f, 0.1f);
        expectEquals(toy(chain, synth).lastNote, -1);
    }

    void testLevels()
    {
        beginTest("gains, mute and peaks");
        PluginChain chain;
        prepare(chain);
        chain.setInputGain(0.5f);
        chain.setOutputGain(1.5f);
        expectLevels(chain, 0.4f, 0.2f, 0.3f, 0.15f);
        for (int side = 0; side < 2; ++side)
        {
            chain.consumeInputPeak(side);
            chain.consumeOutputPeak(side);
        }
        levelsAfter(chain, -0.4f, 0.2f);
        expectWithinAbsoluteError(chain.consumeInputPeak(0), 0.2f, 1.0e-4f);
        expectWithinAbsoluteError(chain.consumeOutputPeak(0), 0.3f, 1.0e-4f);
        expectWithinAbsoluteError(chain.consumeOutputPeak(1), 0.15f, 1.0e-4f);
        expectEquals(chain.consumeOutputPeak(1), 0.0f);
        chain.setMuted(true);
        expectLevels(chain, 0.4f, 0.2f, 0.0f, 0.0f);
    }

    void testChangesWhilePlaying()
    {
        beginTest("rewiring while audio runs is free of clicks and of heap use");
        ToyPlugin::alive = 0;
        {
            HeapWatch::watchThisThread(true);
            const auto uses = HeapWatch::count();
            const juce::HeapBlock<char> block(100);
            HeapWatch::watchThisThread(false);
#if JUCE_WINDOWS
            expectEquals(HeapWatch::count(), uses + 1, "the heap watch works");
#endif

            PluginChain chain;
            prepare(chain);
            AudioThread audio(chain);
            juce::Random random(7);
            pumpMessages(100);
            for (int step = 0; step < 60; ++step)
            {
                const auto nodes = chain.nodes();
                const auto any = [&] { return nodes[static_cast<std::size_t>(random.nextInt(static_cast<int>(nodes.size())))].id; };
                const auto choice = random.nextInt(6);
                if (nodes.size() < 2 || (choice < 2 && nodes.size() < 6))
                    chain.add(make(random.nextBool() ? "gain" : "latency"));
                else if (choice == 2)
                    chain.remove(any());
                else if (choice == 3)
                    chain.setBypassed(any(), random.nextBool());
                else if (const auto wires = chain.wires(); choice == 4 && !wires.empty())
                    chain.disconnect(wires[static_cast<std::size_t>(random.nextInt(static_cast<int>(wires.size())))]);
                else
                    chain.connect(any(), any(), false);
                pumpMessages(random.nextInt(60));
            }
            chain.clear();
            pumpMessages(200);
            audio.stop();

            // The sine itself moves 0.0144 from sample to sample.
            const auto step = biggestStep(audio.left());
            logMessage("  biggest step " + juce::String(step, 4) + " in " + juce::String(audio.left().size() / kRate, 1) + " s");
            expect(step < 0.025f, "click of " + juce::String(step));
            expectEquals(audio.heapUses(), 0);
            const auto tail = std::vector<float>(audio.left().end() - 4800, audio.left().end());
            expectWithinAbsoluteError(*std::max_element(tail.begin(), tail.end()), 0.5f, 0.01f);
            pumpMessages(1100); // removed plugins go once the audio thread has let go of them
            expectEquals(ToyPlugin::alive, 0);
        }
    }

    void testBypassWhilePlaying()
    {
        beginTest("bypass switches without a click");
        PluginChain chain;
        prepare(chain);
        const auto gain = chain.add(make("gain"));
        toy(chain, gain).level = 0.0f;
        AudioThread audio(chain);
        for (int i = 0; i < 20; ++i)
        {
            pumpMessages(40);
            chain.setBypassed(gain, i % 2 == 0);
        }
        audio.stop();
        expect(biggestStep(audio.left()) < 0.02f);
        expectEquals(audio.heapUses(), 0);
    }

    void testSaving()
    {
        beginTest("save and restore");
        PluginChain chain;
        prepare(chain);
        const auto gain = chain.add(make("gain"));
        const auto synth = chain.add(make("synth"));
        const auto offset = chain.add(make("offset"));
        toy(chain, gain).level = 0.25f;
        chain.move(synth, { 33.0f, 150.0f });
        chain.setBypassed(offset, true);
        chain.disconnect({ { offset, 1 }, { kOut, 1 } });
        chain.setInputGain(0.8f);
        chain.setMuted(true);

        // Through text, as it is stored.
        const auto xml = juce::parseXML(chain.save().createXml()->toString());
        const auto tree = juce::ValueTree::fromXml(*xml);
        expect(PluginChain::isChain(tree));

        PluginChain copy;
        copy.add(make("nan")); // goes away
        copy.restore(tree, toyLoader());
        prepare(copy);
        const auto before = chain.nodes();
        const auto after = copy.nodes();
        expectEquals(after.size(), before.size());
        for (std::size_t i = 0; i < after.size(); ++i)
        {
            expectEquals(after[i].name, before[i].name);
            expect(after[i].position == before[i].position && after[i].bypassed == before[i].bypassed);
            expect(after[i].ports == before[i].ports && !after[i].missing);
        }
        expectEquals(copy.wires().size(), chain.wires().size());
        expect(has(copy, { { after[0].id, 0 }, { after[2].id, 0 } }));
        expect(has(copy, { { kIn, kMidi }, { after[1].id, kMidi } }));
        expect(!has(copy, { { after[2].id, 1 }, { kOut, 1 } }));
        expectWithinAbsoluteError(toy(copy, after[0].id).level, 0.25f, 1.0e-6f);
        expectWithinAbsoluteError(copy.getInputGain(), 0.8f, 1.0e-6f);
        expect(copy.isMuted());
        copy.setMuted(false);
        expectLevels(copy, 0.5f, 0.5f, 0.1f, 0.0f);

        auto broken = tree.createCopy(); // a file someone has been at
        broken.setProperty("inputGain", "nan", nullptr);
        broken.getChild(0).setProperty("x", "inf", nullptr);
        broken.appendChild(broken.getChildWithName("Wire").createCopy(), nullptr);
        broken.appendChild(juce::ValueTree("Wire"), nullptr);
        PluginChain sturdy;
        sturdy.restore(broken, toyLoader());
        expectEquals(sturdy.nodes().size(), std::size_t(3));
        expectEquals(sturdy.wires().size(), chain.wires().size());
        expect(std::isfinite(sturdy.nodes()[0].position.x) && std::isfinite(sturdy.getInputGain()));

        copy.restore(juce::ValueTree("SomethingElse"), toyLoader());
        expectEquals(copy.nodes().size(), std::size_t(3));
    }

    void testMissing()
    {
        beginTest("missing plugins");
        PluginChain chain;
        const auto gain = chain.add(make("gain"));
        toy(chain, gain).level = 0.25f;
        chain.add(make("offset"));
        chain.add(make("synth"));
        const auto tree = chain.save();

        PluginChain copy;
        copy.restore(tree, toyLoader({ "gain", "synth" }));
        prepare(copy);
        auto nodes = copy.nodes();
        expect(copy.hasMissing() && nodes[0].missing && !nodes[1].missing && nodes[2].missing);
        expectEquals(nodes[0].problem, juce::String("Not found on this computer"));
        expect(copy.plugin(nodes[0].id) == nullptr);
        expect(nodes[2].ports == (NodePorts { false, true, true, false }));
        expectLevels(copy, 0.4f, 0.2f, 0.5f, 0.3f); // audio passes where the plugin was

        // Saving in between loses nothing, and the plugin comes back with its settings.
        PluginChain third;
        third.restore(copy.save(), toyLoader({ "gain", "synth" }));
        prepare(third);
        expectEquals(third.restoreMissing(toyLoader({ "synth" })), 1);
        nodes = third.nodes();
        expect(!nodes[0].missing && nodes[2].missing);
        expectLevels(third, 0.4f, 0.2f, 0.2f, 0.15f);
        expectEquals(third.restoreMissing(toyLoader()), 1);
        expect(!third.hasMissing());
        expectEquals(third.wires().size(), chain.wires().size());
        third.pushMidi(juce::MidiMessage::noteOn(1, 60, 0.8f));
        expectLevels(third, 0.4f, 0.2f, 0.45f, 0.4f);
    }

    void testLifetime()
    {
        beginTest("listeners hear of a plugin's end before it comes");
        struct Watcher final : PluginChain::Listener
        {
            explicit Watcher(PluginChain& c) : chain(c) { chain.addListener(this); }
            ~Watcher() override { chain.removeListener(this); }
            void pluginAboutToGo(int id) override { gone.push_back(chain.plugin(id) != nullptr ? id : -1); }
            PluginChain& chain;
            std::vector<int> gone;
        };
        PluginChain chain;
        prepare(chain);
        Watcher watcher(chain);
        const auto a = chain.add(make("gain"));
        const auto b = chain.add(make("gain"));
        chain.remove(a);
        chain.clear();
        expect(watcher.gone == std::vector<int> { a, b });
    }

    void testDeviceThread()
    {
        beginTest("a device thread may change the format while the message thread is busy");
        PluginChain chain;
        const auto gain = chain.add(make("gain"));
        prepare(chain);
        expectLevels(chain, 0.4f, 0.2f, 0.2f, 0.1f);
        std::thread([&]
        {
            chain.releaseResources();
            chain.setPlayConfigDetails(2, 2, 96000.0, 128);
            chain.prepareToPlay(96000.0, 128);
        }).join(); // would never end if it waited for this thread
        expectEquals(toy(chain, gain).getSampleRate(), kRate, "left alone by the other thread");
        juce::AudioBuffer<float> audio(2, kBlock);
        juce::MidiBuffer midi;
        chain.processBlock(audio, midi);
        expectEquals(audio.getMagnitude(0, kBlock), 0.0f);
        pumpMessages(20);
        expectEquals(toy(chain, gain).getSampleRate(), 96000.0);
        expectLevels(chain, 0.4f, 0.2f, 0.2f, 0.1f); // in blocks longer than announced, too
    }

    // The real engine calls the chain: its chunks, its try-lock, its restarts.
    void testInEngine()
    {
        beginTest("in the audio engine");
        TransportEngine engine(TransportEngine::Output::manual);
        PluginHost host;
        const auto& chain = host.chain();
        engine.setOutputGain(1.0f);
        engine.setInsert(ChannelId::pluginHost, chain);
        engine.setMonitoringEnabled(true);
        engine.setInputChannel(0, true);

        juce::AudioBuffer<float> input(2, 480), output(2, 480);
        auto phase = 0.0;
        std::vector<float> heard;
        const auto render = [&](int blocks)
        {
            for (int block = 0; block < blocks; ++block)
            {
                for (int i = 0; i < 480; ++i)
                {
                    const auto sample = 0.2f * static_cast<float>(std::sin(phase += 0.03));
                    input.setSample(0, i, sample);
                    input.setSample(1, i, sample);
                }
                engine.render(output, &input);
                heard.insert(heard.end(), output.getReadPointer(0), output.getReadPointer(0) + 480);
                if (block % 4 == 0)
                    pumpMessages(1);
            }
        };
        const auto loudest = [&]
        {
            heard.clear();
            render(20);
            return *std::max_element(heard.begin(), heard.end());
        };
        render(60);
        expectWithinAbsoluteError(loudest(), 0.2f, 0.01f);
        const auto gain = chain->add(make("gain"));
        heard.clear();
        render(60);
        expect(biggestStep(heard) < 0.012f, "no click at " + juce::String(biggestStep(heard)));
        expectWithinAbsoluteError(loudest(), 0.1f, 0.005f);
        expect(engine.consumePeak(ChannelId::pluginHost) > 0.05f && chain->consumeInputPeak(0) > 0.15f);

        engine.changeManualRate(96000.0);
        render(20);
        expectEquals(toy(*chain, gain).getSampleRate(), 96000.0);
        expectWithinAbsoluteError(loudest(), 0.1f, 0.005f);

        // Chunk lengths alternate in the engine, which must not cost memory either.
        HeapWatch::watchThisThread(true);
        const auto uses = HeapWatch::count();
        for (int block = 0; block < 50; ++block)
            engine.render(output, &input);
        HeapWatch::watchThisThread(false);
        expectEquals(HeapWatch::count() - uses, 0);

        engine.setInsert(ChannelId::pluginHost, nullptr);
        render(4);
        expectWithinAbsoluteError(loudest(), 0.2f, 0.01f, "without the chain");
    }
};

static PluginChainTests pluginChainTests;

// The other end of the scans below: the library starts this program again with this category.
class PluginScanWorker final : public juce::UnitTest
{
public:
    PluginScanWorker() : juce::UnitTest("Plugin scan worker", "plugin-scan-worker") {}

    void runTest() override
    {
        const auto commandLine = juce::JUCEApplicationBase::getCommandLineParameters();
        if (isPluginScanCommand(commandLine))
            runPluginScan(commandLine, [](juce::AudioPluginFormatManager& formats)
            {
                juce::addDefaultFormatsToManager(formats);
                formats.addFormat(std::make_unique<ToyFormat>());
            });
    }
};

static PluginScanWorker pluginScanWorker;

class PluginLibraryTests final : public juce::UnitTest
{
public:
    PluginLibraryTests() : juce::UnitTest("Plugin library", "plugins") {}

    void initialise() override
    {
        folder_ = juce::File::createTempFile("toys");
        folder_.createDirectory();
    }
    void shutdown() override { folder_.deleteRecursively(); }

    void runTest() override
    {
        testScan();
        testMoves();
        testCancel();
        testHost();
        testStandardFolders();
        testRealPlugins();
    }

private:
    juce::File toyFile(const juce::String& path, const juce::String& contents) const
    {
        const auto file = folder_.getChildFile(path + ".toy");
        file.create();
        file.replaceWithText(contents);
        return file;
    }

    static std::unique_ptr<PluginLibrary> makeLibrary(int timeoutMs = 20000)
    {
        auto command = PluginScanCommand::thisApp();
        command.command.add("plugin-scan-worker");
        command.timeoutMs = timeoutMs;
        return std::make_unique<PluginLibrary>(command, toyFormats());
    }

    void scan(PluginLibrary& library, bool everything = false)
    {
        library.startScan(everything);
        expect(library.isScanning());
        expect(pumpUntil([&] { return !library.isScanning(); }), "the scan ends");
    }

    static juce::String reasonFor(const PluginLibrary& library, const juce::File& file)
    {
        for (const auto& entry : library.blocked())
            if (entry.file == file.getFullPathName())
                return entry.reason;
        return {};
    }

    static juce::StringArray names(const PluginLibrary& library)
    {
        juce::StringArray result;
        for (const auto& plugin : library.plugins())
            result.add(plugin.description.name);
        result.sort(true);
        return result;
    }

    void testScan()
    {
        beginTest("scanning survives plugins that crash, hang or refuse");
        toyFile("a good one", "gain");
        toyFile("a shell", "offset\nsynth");
        const auto crashing = toyFile("b crash", "crash");
        const auto hanging = toyFile("c hang", "hang");
        const auto empty = toyFile("d empty", "empty");
        const auto refusing = toyFile("e refuses", "refuses");
        toyFile("sub/f last", "latency");

        const auto library = makeLibrary(4000);
        library->setUserFolders({ folder_.getFullPathName() });
        scan(*library);
        expectEquals(names(*library).joinIntoString(" "), juce::String("gain latency offset synth"));
        expectEquals(library->blocked().size(), std::size_t(4));
        expectEquals(reasonFor(*library, crashing), juce::String("Crashed"));
        expectEquals(reasonFor(*library, hanging), juce::String("Did not answer"));
        expectEquals(reasonFor(*library, empty), juce::String("No usable plugin"));
        expectEquals(reasonFor(*library, refusing), juce::String("Needs a licence"));
        expectEquals(library->progress().done, library->progress().total);

        beginTest("a second scan looks only at what is new");
        scan(*library);
        expectEquals(library->progress().total, 0);
        crashing.replaceWithText("mono");
        crashing.setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::minutes(1.0));
        scan(*library);
        expectEquals(library->progress().total, 1);
        expect(names(*library).contains("mono") && reasonFor(*library, crashing).isEmpty());
        empty.replaceWithText("nan");
        library->unblock(empty.getFullPathName());
        scan(*library);
        expect(names(*library).contains("nan"));

        beginTest("switches and settings last");
        library->setEnabled(library->plugins()[0].description, false);
        const auto text = library->toXml()->toString();
        const auto copy = makeLibrary();
        copy->fromXml(*juce::parseXML(text));
        expectEquals(copy->toXml()->toString(), text);
        expectEquals(copy->userFolders()[0], folder_.getFullPathName());
        expect(!copy->plugins()[0].enabled && copy->plugins()[1].enabled);
        hanging.deleteFile();
        scan(*copy, true);
        expect(!std::all_of(copy->plugins().begin(), copy->plugins().end(), [](const auto& plugin) { return plugin.enabled; }));
        expectEquals(copy->blocked().size(), std::size_t(1)); // the one that wants a licence
    }

    void testMoves()
    {
        beginTest("missing and moved plugins");
        folder_.deleteRecursively();
        const auto file = toyFile("gain", "gain");
        const auto library = makeLibrary();
        library->setUserFolders({ folder_.getFullPathName() });
        scan(*library);
        const auto description = library->plugins()[0].description;
        library->setEnabled(description, false);

        juce::String problem;
        expect(library->load(description, kRate, kBlock, problem) != nullptr);
        const auto elsewhere = folder_.getChildFile("other place/gain.toy");
        elsewhere.create();
        file.moveFileTo(elsewhere);
        expect(library->load(description, kRate, kBlock, problem) == nullptr);
        expectEquals(problem, juce::String("Not found on this computer"));
        scan(*library);
        expectEquals(library->plugins().size(), std::size_t(1));
        expect(!library->plugins()[0].missing && !library->plugins()[0].enabled);
        expect(library->load(description, kRate, kBlock, problem) != nullptr, "found by identity at its new place");

        elsewhere.deleteFile();
        scan(*library);
        expect(library->plugins()[0].missing);
        library->removeMissing();
        expect(library->plugins().empty());

        // A path from a chain file is never opened on its own word.
        expect(library->load(describe("offset", toyFile("offset", "offset").getFullPathName()), kRate, kBlock, problem) == nullptr);
    }

    void testCancel()
    {
        beginTest("cancel and skip");
        folder_.deleteRecursively();
        toyFile("a", "gain");
        const auto hanging = toyFile("b", "hang");
        toyFile("c", "offset");
        const auto library = makeLibrary(60000);
        library->setUserFolders({ folder_.getFullPathName() });
        const auto atHanging = [&] { return library->progress().file == hanging.getFullPathName(); };

        library->startScan();
        expect(pumpUntil(atHanging));
        library->skipFile();
        expect(pumpUntil([&] { return !library->isScanning(); }));
        expectEquals(names(*library).joinIntoString(" "), juce::String("gain offset"));
        expectEquals(reasonFor(*library, hanging), juce::String("Skipped"));

        library->startScan(true);
        expect(pumpUntil(atHanging));
        library->cancelScan();
        expect(pumpUntil([&] { return !library->isScanning(); }));
        expect(library->blocked().empty(), "cancelling blames nobody");
        expectEquals(library->plugins().size(), std::size_t(2));

        // Going away in the middle of a scan takes no longer than the worker needs to die.
        auto doomed = makeLibrary(60000);
        doomed->setUserFolders({ folder_.getFullPathName() });
        doomed->startScan();
        pumpUntil([&] { return doomed->progress().file == hanging.getFullPathName(); });
        const auto started = juce::Time::getMillisecondCounter();
        doomed.reset();
        expect(juce::Time::getMillisecondCounter() - started < 2000);
    }

    void testHost()
    {
        beginTest("host state, and a missing plugin that is found by a scan");
        folder_.deleteRecursively();
        const auto file = toyFile("gain", "gain");
        PluginHost host(makeLibrary());
        host.library().setUserFolders({ folder_.getFullPathName() });
        scan(host.library());
        juce::String problem;
        const auto id = host.addPlugin(host.library().plugins()[0].description, std::nullopt, problem);
        expect(id > 0);
        toy(*host.chain(), id).level = 0.75f;
        host.setMidiInput("no such device", "Old keyboard");
        expect(!host.isMidiInputOpen());
        const auto state = juce::parseXML(host.saveState()->toString());

        // The same settings with the file gone.
        const auto contents = file.loadFileAsString();
        file.deleteFile();
        PluginHost second(makeLibrary());
        second.restoreState(*state);
        expectEquals(second.midiInputName(), juce::String("Old keyboard"));
        expect(second.chain()->hasMissing());
        file.replaceWithText(contents);
        file.setLastModificationTime(juce::Time::getCurrentTime() - juce::RelativeTime::minutes(5.0));
        scan(second.library());
        expect(!second.chain()->hasMissing());
        expectWithinAbsoluteError(toy(*second.chain(), second.chain()->nodes()[0].id).level, 0.75f, 1.0e-6f);

        // Chain files.
        const auto chainFile = folder_.getChildFile("My chain.xml");
        expect(second.saveChain(chainFile).isEmpty());
        second.chain()->clear();
        expect(second.loadChain(chainFile).isEmpty());
        expectEquals(second.chain()->nodes().size(), std::size_t(1));
        expect(second.loadChain(file).isNotEmpty(), "not a chain");
        expectEquals(second.chain()->nodes().size(), std::size_t(1));
    }

    // Whatever is installed here, looked for but not opened.
    void testStandardFolders()
    {
        beginTest("the app hosts VST3");
        const PluginLibrary library;
        const auto folders = library.standardFolders();
        logMessage("  " + folders.joinIntoString(", "));
        expect(!folders.isEmpty());
    }

    // Set TOANJAM_VST3_DIR to a folder of VST3 plugins to put them through the host. No editor
    // is opened.
    void testRealPlugins()
    {
        const juce::File folder(juce::SystemStats::getEnvironmentVariable("TOANJAM_VST3_DIR", {}));
        if (!folder.isDirectory())
            return;
        beginTest("real VST3 plugins");
        auto command = PluginScanCommand::thisApp();
        command.command.add("plugin-scan-worker");
        PluginHost host(std::make_unique<PluginLibrary>(command));
        host.library().setUserFolders({ folder.getFullPathName() });
        scan(host.library());
        for (const auto& entry : host.library().blocked())
            logMessage("  blocked: " + entry.file + ": " + entry.reason);
        expect(!host.library().plugins().empty());
        prepare(*host.chain());
        for (const auto& known : host.library().plugins())
        {
            juce::String problem;
            const auto id = host.addPlugin(known.description, std::nullopt, problem);
            expect(id != 0, known.description.name + ": " + problem);
            const auto node = host.chain()->nodes().back();
            logMessage("  " + node.name + " by " + node.maker + ", audio in " + juce::String(static_cast<int>(node.ports.audioIn)) + ", MIDI in "
                       + juce::String(static_cast<int>(node.ports.midiIn)));
        }
        const auto [left, right] = levelsAfter(*host.chain(), 0.2f, 0.2f);
        logMessage("  0.2 becomes " + juce::String(left, 3) + " and " + juce::String(right, 3));
        // JUCE's VST3 wrapper makes room for events the first time they come.
        for (const auto* round : { "first", "second" })
        {
            AudioThread audio(*host.chain());
            for (const auto& node : host.chain()->nodes())
            {
                host.chain()->setBypassed(node.id, false);
                pumpMessages(60);
                host.chain()->pushMidi(juce::MidiMessage::noteOn(1, 60, 0.7f));
                pumpMessages(60);
                host.chain()->setBypassed(node.id, true);
            }
            pumpMessages(200);
            audio.stop();
            logMessage(juce::String("  heap uses on the audio thread, ") + round + " round: " + juce::String(audio.heapUses()));
        }
        const auto state = juce::parseXML(host.saveState()->toString());
        host.restoreState(*state);
        expect(!host.chain()->hasMissing());
        expectEquals(host.chain()->nodes().size(), host.library().plugins().size());
    }

    juce::File folder_;
};

static PluginLibraryTests pluginLibraryTests;

} // namespace toanjam
