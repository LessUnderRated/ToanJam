#include <JuceHeader.h>

#include "app/MainComponent.h"
#include "app/Preferences.h"
#include "library/SongPicker.h"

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
            std::map<juce::String, juce::String> keys;
            for (const auto id : ids)
            {
                juce::ApplicationCommandInfo info(id);
                window.getCommandInfo(id, info);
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
            window.invoke(juce::ApplicationCommandTarget::InvocationInfo(fileLibrary), false);
            snapshot(window, "library");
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
        folder.getSiblingFile("toanjam-drop-test.settings").deleteFile();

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
