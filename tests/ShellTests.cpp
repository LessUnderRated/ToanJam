#include <JuceHeader.h>

#include "app/MainComponent.h"
#include "app/Preferences.h"
#include "library/SongPicker.h"
#include "formats/ScoreFormats.h"
#include "song/FixtureSong.h"

namespace juce::detail
{
bool dispatchNextMessageOnSystemQueue(bool returnIfNoPendingMessages); // what JUCE's own message loop calls
}

namespace toanjam
{

// Set TOANJAM_SNAPSHOT_DIR to also save pictures of the window.
class ShellTests final : public juce::UnitTest
{
public:
    ShellTests() : juce::UnitTest("Main window", "shell") {}

    void runTest() override
    {
        const juce::TemporaryFile temp;
        const auto folder = temp.getFile();
        folder.createDirectory();
        {
            AppSettings settings(folder.getChildFile("test.settings"));
            MainComponent window(settings);

            beginTest("every command has a name and no two share a key");
            juce::Array<juce::CommandID> ids;
            window.getAllCommands(ids);
            const auto windowCommands = ids.size();
            window.getNextCommandTarget()->getAllCommands(ids); // the score editor's
            expectGreaterThan(ids.size(), windowCommands);
            std::map<juce::String, juce::String> keys;
            for (int i = 0; i < ids.size(); ++i)
            {
                const auto id = ids[i];
                juce::ApplicationCommandInfo info(id);
                (i < windowCommands ? &window : window.getNextCommandTarget())->getCommandInfo(id, info);
                expect(info.shortName.isNotEmpty(), "unnamed command " + juce::String::toHexString(id));
                for (const auto& key : info.defaultKeypresses)
                {
                    const auto [other, isNew] = keys.emplace(key.getTextDescription(), info.shortName);
                    expect(isNew, key.getTextDescription() + ": " + other->second + " and " + info.shortName);
                }
            }

            beginTest("menus build and lay out at the smallest and a large size");
            for (const auto& menu : window.getMenuBarNames())
                expect(window.getMenuForIndex(0, menu).getNumItems() > 0, menu);
            for (const auto size : { juce::Point<int>(860, 560), juce::Point<int>(1280, 800), juce::Point<int>(2200, 1200) })
            {
                window.setSize(size.x, size.y);
                snapshot(window, "shell-" + juce::String(size.x));
            }
            window.setSize(1280, 800);
            for (const auto& [command, picture] : { std::pair { fileLibrary, "library" }, std::pair { viewReader, "reader" },
                                                    std::pair { viewEditor, "editor" }, std::pair { viewSheet, "sheet" }, std::pair { viewMeasure, "measure" }, std::pair { view3D, "highway" } })
            {
                window.invoke(juce::ApplicationCommandTarget::InvocationInfo(command), false);
                snapshot(window, picture);
            }

            beginTest("every tool window can be built, more than once");
            for (const auto& [command, picture] : { std::pair { optionsPreferences, "tool-preferences" }, std::pair { transportTrainer, "tool-trainer" },
                                                    std::pair { toolsTuner, "tool-tuner" }, std::pair { toolsScales, "tool-scales" },
                                                    std::pair { toolsChords, "tool-chords" } })
            {
                window.toolWindow(command);
                auto* content = window.toolWindow(command).getContentComponent();
                expect(content != nullptr && content->getWidth() > 200 && content->getHeight() > 150, picture);
                snapshot(*content, picture);
            }
        }

        beginTest("a project brings back its mixer and loop");
        {
            TransportEngine first(TransportEngine::Output::manual), second(TransportEngine::Output::manual);
            const auto song = std::make_shared<const Song>(makeFixtureSong());
            first.setSong(song);
            second.setSong(song);
            first.setChannel(ChannelId::track(1), { 0.4f, -0.5f, true, false });
            first.setChannel(ChannelId::backing, { 1.2f, 0.0f, false, true });
            first.setLoopRegion(1.0, 3.0, true);
            const auto stored = juce::JSON::parse(juce::JSON::toString(practiceStateToVar(first, 2)));
            applyPracticeState(second, stored, 2);
            const auto track = second.getChannel(ChannelId::track(1));
            expectWithinAbsoluteError(track.gain, 0.4f, 1.0e-5f);
            expectWithinAbsoluteError(track.pan, -0.5f, 1.0e-5f);
            expect(track.muted);
            expect(second.getChannel(ChannelId::backing).solo);
            expect(second.getLoopRegion().isActive());
            expectWithinAbsoluteError(second.getLoopRegion().endSec, 3.0, 1.0e-9);
            applyPracticeState(second, juce::var("nonsense"), 2); // from a damaged project
        }
        folder.deleteRecursively();

        beginTest("dropped files: songs and audio are welcome, anything else is not");
        {
            AppSettings settings(folder.getSiblingFile("toanjam-drop-test.settings"));
            MainComponent window(settings);
            expect(window.isInterestedInFileDrag({ "C:/x/Song_p.PSARC" }));
            expect(window.isInterestedInFileDrag({ "C:/x/notes.txt", "C:/x/take.mp3" }));
            expect(!window.isInterestedInFileDrag({ "C:/x/notes.txt" }));
        }
        for (const auto* extension : { "settings", "plugins" })
            folder.getSiblingFile("toanjam-drop-test").withFileExtension(extension).deleteFile();

        testPluginSession();
        testLastSong();

        beginTest("picking a song from a pack searches title and artist together");
        SongPicker picker({ { "First Song", "Band One" }, { "Second Song", "Band One" }, { "First Light", "Other" } }, [](std::size_t) {});
        expectEquals(picker.getNumRows(), 3);
        picker.search("one first");
        expectEquals(picker.getNumRows(), 1);
        picker.search("nothing like it");
        expectEquals(picker.getNumRows(), 0);
        picker.search({});
        snapshot(picker, "song-picker");

        beginTest("preference pages report changes and only one shows at a time");
        Theme theme;
        Preferences preferences;
        preferences.setLookAndFeel(&theme);
        auto switched = false;
        auto chosen = -1;
        auto first = std::make_unique<SettingsPage>();
        first->addHeading("Appearance");
        first->addChoice("Theme", { "Dark", "Light" }, 0, [&](int index) { chosen = index; });
        first->addHeading("Computer");
        first->addSwitch("Keep the screen on while playing", false, [&](bool on) { switched = on; });
        first->addButton("Open .psarc files with ToanJam", "Set as default", [] {});
        first->addText("One line\nand another");
        auto& page = *first;
        preferences.addPage("General", std::move(first));
        auto second = std::make_unique<SettingsPage>();
        auto& other = *second;
        preferences.addPage("About", std::move(second));
        expect(page.isVisible() && !other.isVisible());
        for (auto* child : page.getChildren())
        {
            if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child))
                toggle->setToggleState(true, juce::sendNotificationSync);
            if (auto* box = dynamic_cast<juce::ComboBox*>(child))
                box->setSelectedItemIndex(1, juce::sendNotificationSync);
        }
        expect(switched);
        expectEquals(chosen, 1);
        snapshot(preferences, "preferences");
        preferences.showPage(1);
        expect(!page.isVisible() && other.isVisible());
        preferences.setLookAndFeel(nullptr);
    }

private:
    void testLastSong()
    {
        beginTest("the last song and its track are back after a restart");
        const juce::TemporaryFile temp;
        const auto folder = temp.getFile();
        folder.createDirectory();
        auto score = makeEmptyScore(2);
        score.title = "Second visit";
        score.tracks.push_back(score.tracks.front());
        const auto song = folder.getChildFile("song.gp5");
        expect(exportScore(score, song).wasOk());

        struct Session
        {
            explicit Session(const juce::File& folder)
                : settings(folder.getChildFile("test.settings")), transport(TransportEngine::Output::manual), files(document, transport, settings, owner) {}
            bool waitFor(const juce::String& title)
            {
                const auto end = juce::Time::getMillisecondCounter() + 10000;
                while (juce::String(document.song()->title) != title && juce::Time::getMillisecondCounter() < end)
                {
                    while (juce::detail::dispatchNextMessageOnSystemQueue(true)) {}
                    juce::Thread::sleep(5);
                }
                return juce::String(document.song()->title) == title;
            }
            AppSettings settings;
            SongDocument document;
            TransportEngine transport;
            juce::Component owner;
            SongFiles files;
        };
        {
            Session first(folder);
            first.files.openLast(); // nothing to open yet
            first.files.open(song);
            expect(first.waitFor("Second visit"));
            first.settings.values().setValue("lastTrack", 1); // the window does this as it closes
        }
        {
            Session second(folder);
            second.files.openLast();
            expect(second.waitFor("Second visit"));
            expectEquals(static_cast<int>(second.document.activeTrackIndex()), 1);
        }
        song.deleteFile();
        {
            Session third(folder);
            third.files.openLast();
            expect(!third.files.isBusy(), "a song that is gone is left alone");
        }
        folder.deleteRecursively();
    }

    void testPluginSession()
    {
        const juce::TemporaryFile temp;
        const auto folder = temp.getFile();
        folder.createDirectory();
        const auto file = folder.getChildFile("test.plugins");
        const auto mark = folder.getChildFile("test.starting");

        beginTest("the plugin chain is back after a restart");
        {
            PluginSession session(file);
            session.host().chain()->setInputGain(0.5f);
        }
        expect(file.existsAsFile() && !mark.existsAsFile());
        {
            PluginSession session(file);
            expectWithinAbsoluteError(session.host().chain()->getInputGain(), 0.5f, 1.0e-5f);
            expect(session.skippedChain() == juce::File());
            expect(mark.existsAsFile(), "a crash from here on would go unnoticed");
        }
        expect(!mark.existsAsFile());

        beginTest("a chain that took the app down is kept but not started again");
        mark.create();
        {
            PluginSession session(file);
            expectWithinAbsoluteError(session.host().chain()->getInputGain(), 1.0f, 1.0e-5f);
            expect(session.skippedChain().existsAsFile());
            expect(session.host().loadChain(session.skippedChain()).isEmpty());
            expectWithinAbsoluteError(session.host().chain()->getInputGain(), 0.5f, 1.0e-5f);
        }
        {
            PluginSession session(file);
            expect(session.skippedChain() == juce::File());
        }
        folder.deleteRecursively();
    }

    static void snapshot(juce::Component& component, const juce::String& fileName)
    {
        const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SNAPSHOT_DIR", {});
        if (folder.isEmpty())
            return;
        const auto file = juce::File(folder).getChildFile(fileName + ".png");
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds()), stream);
    }
};

static ShellTests shellTests;

} // namespace toanjam
