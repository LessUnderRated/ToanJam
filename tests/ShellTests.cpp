#include <JuceHeader.h>

#include "app/MainComponent.h"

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
