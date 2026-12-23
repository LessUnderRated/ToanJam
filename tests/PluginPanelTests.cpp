#include <JuceHeader.h>

#include "PluginFixture.h"
#include "app/Theme.h"
#include "plugins/PluginHostPanel.h"
#include "plugins/PluginManager.h"
#include "plugins/PluginPicker.h"

namespace toanjam
{

using namespace plugintest;

// The panel, the manager and the plugin windows, off screen. Set TOANJAM_SNAPSHOT_DIR to keep
// the pictures.
class PluginPanelTests final : public juce::UnitTest
{
public:
    PluginPanelTests() : juce::UnitTest("Plugin panel", "plugins") {}

    void runTest() override
    {
        testWiringByMouse();
        testKeys();
        testWindows();
        testPicker();
        testPictures();
    }

private:
    static std::unique_ptr<PluginLibrary> toyLibrary(const juce::String& xml = {})
    {
        auto library = std::make_unique<PluginLibrary>(PluginScanCommand {}, toyFormats());
        if (const auto parsed = juce::parseXML(xml))
            library->fromXml(*parsed);
        return library;
    }

    static std::unique_ptr<juce::AudioPluginInstance> named(const juce::String& kind, const juce::String& name, const juce::String& maker)
    {
        // The toy does what its kind says and shows the name of a likely plugin.
        struct Renamed final : juce::AudioPluginInstance
        {
            Renamed(std::unique_ptr<ToyPlugin> toy, const juce::String& n, const juce::String& m)
                : juce::AudioPluginInstance(layoutOf(*toy)), toy_(std::move(toy)), name_(n), maker_(m) {}
            static BusesProperties layoutOf(ToyPlugin& toy)
            {
                BusesProperties buses;
                if (toy.getMainBusNumInputChannels() > 0)
                    buses.addBus(true, "In", juce::AudioChannelSet::stereo());
                buses.addBus(false, "Out", juce::AudioChannelSet::stereo());
                return buses;
            }
            void fillInPluginDescription(juce::PluginDescription& d) const override
            {
                toy_->fillInPluginDescription(d);
                d.name = name_;
                d.manufacturerName = maker_;
            }
            const juce::String getName() const override { return name_; }
            bool acceptsMidi() const override { return toy_->acceptsMidi(); }
            bool producesMidi() const override { return toy_->producesMidi(); }
            double getTailLengthSeconds() const override { return 0.0; }
            bool hasEditor() const override { return false; }
            juce::AudioProcessorEditor* createEditor() override { return nullptr; }
            int getNumPrograms() override { return 1; }
            int getCurrentProgram() override { return 0; }
            void setCurrentProgram(int) override {}
            const juce::String getProgramName(int) override { return {}; }
            void changeProgramName(int, const juce::String&) override {}
            void getStateInformation(juce::MemoryBlock&) override {}
            void setStateInformation(const void*, int) override {}
            void prepareToPlay(double rate, int frames) override { toy_->prepareToPlay(rate, frames); setLatencySamples(toy_->getLatencySamples()); }
            void releaseResources() override {}
            using juce::AudioProcessor::processBlock;
            void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override { toy_->processBlock(audio, midi); }
            const std::unique_ptr<ToyPlugin> toy_;
            const juce::String name_, maker_;
        };
        return std::make_unique<Renamed>(std::make_unique<ToyPlugin>(describe(kind)), name, maker);
    }

    static juce::MouseEvent mouseAt(juce::Component& canvas, juce::Component& on, juce::Point<float> position, juce::Point<float> down,
                                    juce::ModifierKeys keys = juce::ModifierKeys::leftButtonModifier)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), on.getLocalPoint(&canvas, position), keys, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 &on, &on, now, on.getLocalPoint(&canvas, down), now, 1, position != down };
    }

    // Presses on whatever is there, moves in steps, lets go.
    static void drag(ChainCanvas& canvas, juce::Point<float> from, juce::Point<float> to)
    {
        auto* on = canvas.getComponentAt(from);
        canvas.mouseDown(mouseAt(canvas, *on, from, from));
        for (const auto part : { 0.3f, 0.7f, 1.0f })
            canvas.mouseDrag(mouseAt(canvas, *on, from + (to - from) * part, from));
        canvas.mouseUp(mouseAt(canvas, *on, to, from));
    }

    static PinBoard& board(ChainCanvas& canvas, int id)
    {
        for (auto* child : canvas.getChildren())
            if (auto* pins = dynamic_cast<PinBoard*>(child); pins != nullptr && pins->nodeId() == id)
                return *pins;
        jassertfalse;
        return *dynamic_cast<PinBoard*>(canvas.getChildComponent(0));
    }

    static juce::Point<float> pin(ChainCanvas& canvas, int id, int channel, bool output)
    {
        auto& owner = board(canvas, id);
        return canvas.getLocalPoint(&owner, owner.spotFor(channel, output)->centre);
    }

    static juce::Point<float> middle(ChainCanvas& canvas, int id)
    {
        auto& owner = board(canvas, id);
        return canvas.getLocalPoint(&owner, owner.getLocalBounds().toFloat().getCentre().translated(0.0f, -12.0f));
    }

    static bool has(const PluginChain& chain, const ChainWire& wire)
    {
        return std::find(chain.wires().begin(), chain.wires().end(), wire) != chain.wires().end();
    }

    void testWiringByMouse()
    {
        beginTest("wires and boxes by mouse, at every height of the dock");
        for (const auto height : { 84, 354 })
        {
            PluginChain chain;
            ChainCanvas canvas(chain);
            canvas.setSize(1000, height);
            canvas.setVisible(true);
            const auto a = chain.add(make("gain"));
            const auto b = chain.add(make("offset"));
            const auto synth = chain.add(make("synth"));
            constexpr auto in = PluginChain::kInput, out = PluginChain::kOutput;

            // Pin to pin, forwards and backwards.
            drag(canvas, pin(canvas, a, 0, true), pin(canvas, out, 0, false));
            expect(has(chain, { { a, 0 }, { out, 0 } }));
            drag(canvas, pin(canvas, b, 1, false), pin(canvas, in, 1, true));
            expect(has(chain, { { in, 1 }, { b, 1 } }));

            // What does not fit leaves everything as it was.
            const auto before = chain.wires();
            drag(canvas, pin(canvas, b, 0, true), pin(canvas, a, 0, false)); // a loop
            drag(canvas, pin(canvas, in, kMidiChannel, true), pin(canvas, a, 0, false));
            drag(canvas, pin(canvas, a, 0, true), { 500.0f, 3.0f }); // nowhere
            expect(chain.wires() == before);

            // Onto the box connects both sides.
            for (int side = 0; side < 2; ++side)
                chain.disconnect({ { a, side }, { b, side } });
            drag(canvas, pin(canvas, a, 1, true), middle(canvas, b));
            expect(has(chain, { { a, 0 }, { b, 0 } }) && has(chain, { { a, 1 }, { b, 1 } }));
            chain.disconnect({ { in, kMidiChannel }, { synth, kMidiChannel } });
            drag(canvas, pin(canvas, in, kMidiChannel, true), middle(canvas, synth));
            expect(has(chain, { { in, kMidiChannel }, { synth, kMidiChannel } }));

            // A box follows the mouse one to one, whatever the zoom.
            const auto start = middle(canvas, b);
            const juce::Point<float> to { 640.0f, static_cast<float>(height) * 0.5f };
            drag(canvas, start, to);
            expect(middle(canvas, b).getDistanceFrom(to) < 1.5f);
            chain.remove(a); // while selected things come and go
            chain.clear();
            expectEquals(canvas.getNumChildComponents(), 2);
        }
    }

    void testKeys()
    {
        beginTest("select and delete");
        PluginChain chain;
        ChainCanvas canvas(chain);
        canvas.setSize(1000, 170);
        canvas.setVisible(true);
        auto opened = 0;
        canvas.onOpenEditor = [&](int id, bool) { opened = id; };
        const auto a = chain.add(make("gain"));
        const auto b = chain.add(make("offset"));
        expect(!canvas.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)), "nothing selected, so the key is not ours");

        const auto between = (pin(canvas, a, 0, true) + pin(canvas, b, 0, false)) * 0.5f;
        canvas.mouseDown(mouseAt(canvas, canvas, between, between));
        canvas.mouseUp(mouseAt(canvas, canvas, between, between));
        expect(canvas.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        expect(!has(chain, { { a, 0 }, { b, 0 } }) && has(chain, { { a, 1 }, { b, 1 } }));

        const auto box = middle(canvas, b);
        drag(canvas, box, box);
        expect(canvas.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        expectEquals(opened, b);
        expect(canvas.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        expectEquals(chain.nodes().size(), std::size_t(1));
    }

    void testWindows()
    {
        beginTest("plugin windows go before their plugins");
        juce::Component owner; // not on screen, so neither are the windows
        PluginChain chain;
        const auto before = ToyEditor::open;
        const auto a = chain.add(make("gain"));
        const auto b = chain.add(make("offset")); // has no editor of its own
        {
            PluginWindows windows(chain, owner, nullptr);
            windows.open(a);
            windows.open(a);
            expectEquals(ToyEditor::open, before + 1);
            windows.open(b);
            expect(windows.isOpen(a) && windows.isOpen(b));
            windows.open(a, true);
            expectEquals(ToyEditor::open, before, "plain sliders took its place");
            windows.open(a);
            chain.remove(a);
            expect(!windows.isOpen(a) && ToyEditor::open == before);
            windows.open(a); // gone
            expect(!windows.isOpen(a));
            chain.clear();
            expect(!windows.isOpen(b));
            windows.open(chain.add(make("gain")));
            expectEquals(ToyEditor::open, before + 1);
        }
        expectEquals(ToyEditor::open, before, "and with the panel");
    }

    static juce::String likelyLibrary()
    {
        juce::XmlElement xml("PLUGINLIBRARY");
        xml.createNewChildElement("FOLDER")->setAttribute("path", "D:\\Studio\\Plugins\\VST3");
        struct Entry
        {
            const char* name;
            const char* maker;
            bool instrument, enabled, missing;
        };
        for (const auto& entry : { Entry { "Velvet Drive", "Northlight Audio", false, true, false }, Entry { "Plate 140", "Northlight Audio", false, true, false },
                                   Entry { "British Lead 45", "Ampwright", false, true, false }, Entry { "Room Mic Cabinet", "Ampwright", false, true, false },
                                   Entry { "Tape Echo", "Little Labs", false, false, false }, Entry { "Studio Grand Piano", "Keyfield Instruments", true, true, false },
                                   Entry { "Analog Poly", "Keyfield Instruments", true, true, false }, Entry { "Noise Gate", "Ampwright", false, true, true },
                                   Entry { "Parametric Equaliser with a Very Long Name", "Some Company That Also Has a Long Name", false, true, false } })
        {
            auto description = describe(entry.instrument ? "synth" : "gain", "C:\\Program Files\\Common Files\\VST3\\" + juce::String(entry.name) + ".vst3");
            description.name = entry.name;
            description.manufacturerName = entry.maker;
            auto child = description.createXml();
            child->setAttribute("enabled", entry.enabled);
            child->setAttribute("missing", entry.missing);
            xml.addChildElement(child.release());
        }
        auto* blocked = xml.createNewChildElement("BLOCKED");
        blocked->setAttribute("file", "C:\\Program Files\\Common Files\\VST3\\Old Chorus.vst3");
        blocked->setAttribute("reason", "Crashed");
        return xml.toString();
    }

    void testPicker()
    {
        beginTest("the menu for adding plugins");
        const auto library = toyLibrary(likelyLibrary());
        juce::String chosen;
        PluginPicker picker(*library, [&](const juce::PluginDescription& plugin) { chosen = plugin.name; });
        expect(!picker.visibleNames().contains("Tape Echo"), "switched off");
        expect(!picker.visibleNames().contains("Noise Gate"), "missing");
        expectEquals(picker.visibleNames().size(), 7);
        expectEquals(picker.visibleNames()[picker.visibleNames().size() - 1], juce::String("Studio Grand Piano"));
        shoot(picker, "picker", { { 330, 340 } });
        picker.search("amp lead");
        expectEquals(picker.visibleNames().joinIntoString("|"), juce::String("British Lead 45"));
        shoot(picker, "picker-search", { { 330, 340 } });

        const auto empty = toyLibrary();
        PluginPicker none(*empty, [](const auto&) {});
        shoot(none, "picker-empty", { { 330, 340 } });
    }

    void testPictures()
    {
        beginTest("pictures");
        PluginHost host(toyLibrary(likelyLibrary()));
        auto& chain = *host.chain();
        PluginHostPanel panel(host);
        panel.setManagePluginsAction([] {});
        shoot(panel, "panel-empty", { { 1240, 210 }, { 860, 120 } });

        chain.setPlayConfigDetails(2, 2, kRate, kBlock);
        chain.prepareToPlay(kRate, kBlock);
        const auto drive = chain.add(named("gain", "Velvet Drive", "Northlight Audio"));
        const auto amp = chain.add(named("gain", "British Lead 45", "Ampwright"));
        const auto cabinet = chain.add(named("latency", "Room Mic Cabinet", "Ampwright"));
        chain.setBypassed(drive, true);
        feed(chain, 0.7f);
        shoot(panel, "panel-serial", { { 1240, 210 }, { 860, 120 }, { 1240, 390 }, { 1900, 210 } });

        const auto plate = chain.add(named("gain", "Plate 140", "Northlight Audio"));
        for (int side = 0; side < 2; ++side)
        {
            chain.disconnect({ { cabinet, side }, { plate, side } });
            chain.connect({ { amp, side }, { plate, side } });
            chain.connect({ { cabinet, side }, { PluginChain::kOutput, side } });
        }
        chain.add(named("synth", "Analog Poly", "Keyfield Instruments"));
        const auto eq = chain.add(named("gain", "Parametric Equaliser with a Very Long Name", "Some Company"));
        chain.arrange();
        panel.canvas().fit();
        panel.canvas().selectNode(amp);
        chain.pushMidi(juce::MidiMessage::noteOn(1, 60, 0.5f));
        chain.setMuted(true);
        chain.setInputGain(0.4f);
        feed(chain, 0.95f);
        host.setMidiInput("gone", "Compact 49");
        shoot(panel, "panel-branches", { { 1240, 210 }, { 860, 120 }, { 1240, 120 }, { 1240, 390 } });
        panel.canvas().selectWire({ { amp, 0 }, { plate, 0 } });
        chain.setMuted(false);
        shoot(panel, "panel-wire", { { 1240, 300 } });

        // In the middle of drawing a wire.
        auto& canvas = panel.canvas();
        canvas.selectNode(0);
        const auto from = pin(canvas, drive, 1, true);
        auto* on = canvas.getComponentAt(from);
        canvas.mouseDown(mouseAt(canvas, *on, from, from));
        canvas.mouseDrag(mouseAt(canvas, *on, middle(canvas, eq), from));
        shootOnce(panel, "panel-drawing");
        canvas.mouseUp(mouseAt(canvas, *on, { 5.0f, 5.0f }, from));

        // A chain from another computer.
        chain.restore(chain.save(), [](const juce::PluginDescription& d, double, int, juce::String& problem) -> std::unique_ptr<juce::AudioPluginInstance>
        {
            if (d.name.startsWith("P") || d.name.startsWith("A"))
            {
                problem = "Not found on this computer";
                return nullptr;
            }
            return named("gain", d.name, d.manufacturerName);
        });
        shoot(panel, "panel-missing", { { 1240, 300 }, { 860, 120 } });

        PluginManager manager(host.library());
        shoot(manager, "manager", { { 534, 476 }, { 760, 560 }, { 420, 360 } });
        manager.search("crash");
        shoot(manager, "manager-search", { { 534, 476 } });
        PluginLibrary real;
        PluginManager nothing(real);
        shoot(nothing, "manager-empty", { { 534, 476 } });
        shootScan();
    }

    // The manager and the menu for adding, in the middle of a scan.
    void shootScan()
    {
        const auto folder = juce::File::createTempFile("toys");
        for (const auto& [file, contents] : { std::pair { "a.toy", "gain" }, std::pair { "b.toy", "hang" }, std::pair { "c.toy", "offset" } })
        {
            folder.getChildFile(file).create();
            folder.getChildFile(file).replaceWithText(contents);
        }
        auto command = PluginScanCommand::thisApp();
        command.command.add("plugin-scan-worker");
        PluginLibrary library(command, toyFormats());
        library.setUserFolders({ folder.getFullPathName() });
        PluginManager manager(library);
        library.startScan();
        expect(pumpUntil([&] { return library.progress().done == 1 && !library.plugins().empty(); }));
        pumpMessages(150);
        shoot(manager, "manager-scanning", { { 534, 476 } });
        library.cancelScan();
        expect(pumpUntil([&] { return !library.isScanning(); }));
        folder.deleteRecursively();

        // The menu in its box, over the dock.
        const auto likely = toyLibrary(likelyLibrary());
        PluginHost host(toyLibrary());
        juce::Component window;
        PluginHostPanel panel(host);
        PluginPicker picker(*likely, [](const auto&) {});
        window.setLookAndFeel(&dark_);
        window.setSize(1000, 560);
        window.addAndMakeVisible(panel);
        panel.setBounds(0, 350, 1000, 210);
        juce::CallOutBox box(picker, { 88, 356, 92, 24 }, &window);
        box.setArrowSize(8.0f);
        shootOnce(window, "picker-in-window");
        window.setLookAndFeel(nullptr);
    }

    static void feed(PluginChain& chain, float level)
    {
        juce::AudioBuffer<float> audio(2, kBlock);
        juce::MidiBuffer midi;
        for (int block = 0; block < 60; ++block)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                audio.setSample(0, i, level * std::sin(0.05f * static_cast<float>(i)));
                audio.setSample(1, i, 0.7f * level * std::sin(0.05f * static_cast<float>(i)));
            }
            chain.processBlock(audio, midi);
            pumpMessages(1);
        }
    }

    // Dark at every size, light at the first.
    void shoot(juce::Component& component, const juce::String& fileName, std::initializer_list<juce::Point<int>> sizes)
    {
        const auto shootSize = [&](juce::Point<int> size, const juce::String& suffix)
        {
            component.setSize(size.x, size.y);
            shootOnce(component, fileName + suffix);
        };
        component.setLookAndFeel(&dark_);
        for (const auto size : sizes)
            shootSize(size, "-" + juce::String(size.x) + "x" + juce::String(size.y));
        component.setLookAndFeel(&light_);
        shootSize(*sizes.begin(), "-light");
        component.setLookAndFeel(&dark_);
    }

    void shootOnce(juce::Component& component, const juce::String& fileName)
    {
        if (auto* panel = dynamic_cast<PluginHostPanel*>(&component))
            panel->advance(0.01);
        const auto picture = component.createComponentSnapshot(component.getLocalBounds());
        expect(picture.isValid() && picture.getWidth() == component.getWidth());
        const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SNAPSHOT_DIR", {});
        if (folder.isEmpty())
            return;
        const auto file = juce::File(folder).getChildFile("plugins-" + fileName + ".png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(picture, stream);
    }

    Theme dark_ { true };
    Theme light_ { false };
};

static PluginPanelTests pluginPanelTests;

} // namespace toanjam
