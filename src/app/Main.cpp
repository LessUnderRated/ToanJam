#include <JuceHeader.h>

#include "app/AppSettings.h"
#include "app/FileAssociation.h"
#include "app/MainComponent.h"
#include "plugins/PluginScan.h"

namespace
{

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow(toanjam::AppSettings& settings)
        : DocumentWindow("ToanJam", juce::Colours::black, allButtons)
        , settings_(settings)
        , content_(settings)
    {
        setUsingNativeTitleBar(true);
        setMenuBar(&content_, 30);
        setContentNonOwned(&content_, true);
        setResizable(true, true);
        setResizeLimits(860, 560, 16384, 16384);
        if (!restoreWindowStateFromString(settings.values().getValue("window")))
            centreWithSize(1280, 800);

        content_.onTitleChanged = [this](const juce::String& title) { setName(title + " - ToanJam"); };
        content_.onThemeChanged = [this](bool dark) { toanjam::applyTitleBarTheme(*this, dark); };
        setVisible(true);
        toanjam::applyTitleBarTheme(*this, settings.values().getBoolValue("darkTheme", true));
    }

    ~MainWindow() override
    {
        settings_.values().setValue("window", getWindowStateAsString());
        setMenuBar(nullptr);
        clearContentComponent();
    }

    toanjam::MainComponent& content() { return content_; }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    toanjam::AppSettings& settings_;
    toanjam::MainComponent content_;
};

class ToanJamApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // Except to examine plugins, which the running app starts itself for.
    bool moreThanOneInstanceAllowed() override { return toanjam::isPluginScanCommand(getCommandLineParameters()); }

    void initialise(const juce::String& commandLine) override
    {
        if (toanjam::isPluginScanCommand(commandLine))
            toanjam::runPluginScan(commandLine);
        settings_ = std::make_unique<toanjam::AppSettings>();
        window_ = std::make_unique<MainWindow>(*settings_);
        if (!openFrom(commandLine))
            window_->content().openLastSong();
    }

    void shutdown() override
    {
        window_ = nullptr;
        settings_ = nullptr;
    }

    void systemRequestedQuit() override
    {
        if (window_ != nullptr)
            window_->content().whenSafeToClose([this] { quit(); });
        else
            quit();
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        if (window_ != nullptr)
        {
            window_->toFront(true);
            openFrom(commandLine);
        }
    }

private:
    bool openFrom(const juce::String& commandLine)
    {
        const juce::ArgumentList arguments("ToanJam", commandLine);
        for (const auto& argument : arguments.arguments)
        {
            if (argument.isOption())
                continue;
            if (const auto file = argument.resolveAsFile(); file.existsAsFile())
            {
                window_->content().openFile(file);
                return true;
            }
        }
        return false;
    }

    std::unique_ptr<toanjam::AppSettings> settings_;
    std::unique_ptr<MainWindow> window_;
};

} // namespace

START_JUCE_APPLICATION(ToanJamApplication)
