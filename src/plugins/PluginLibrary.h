#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "plugins/PluginScan.h"

namespace toanjam
{

// The plugins on this computer. Used on the message thread; scans run in the background and
// deliver what they find as they go.
class PluginLibrary final : private juce::Thread,
                            private juce::AsyncUpdater
{
public:
    struct Plugin
    {
        juce::PluginDescription description;
        bool enabled = true;  // offered when adding plugins
        bool missing = false; // its file was gone at the last scan
    };

    // A file that is not touched again until it changes or is given another chance.
    struct Blocked
    {
        juce::String file;
        juce::String reason;
        juce::Time modified;
    };

    struct Progress
    {
        int done = 0;
        int total = 0;
        juce::String file;
    };

    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void libraryChanged() {}
        virtual void scanFinished() {}
    };

    explicit PluginLibrary(PluginScanCommand scanCommand = PluginScanCommand::thisApp(),
                           std::unique_ptr<juce::AudioPluginFormatManager> formats = nullptr); // null hosts VST3
    ~PluginLibrary() override;

    void addListener(Listener* listener) { listeners_.add(listener); }
    void removeListener(Listener* listener) { listeners_.remove(listener); }

    const std::vector<Plugin>& plugins() const { return plugins_; }
    const std::vector<Blocked>& blocked() const { return blocked_; }
    void setEnabled(const juce::PluginDescription& plugin, bool enabled);
    void removeMissing();
    void unblock(const juce::String& file); // the next scan tries it again

    // The usual places, which are always searched, and the ones the user added.
    juce::StringArray standardFolders() const;
    const juce::StringArray& userFolders() const { return userFolders_; }
    void setUserFolders(const juce::StringArray& folders);

    // Looks at new and changed files, or at every file again.
    void startScan(bool everything = false);
    void cancelScan(); // keeps what was found so far
    void skipFile();   // gives up on the plugin being examined and blocks it
    bool isScanning() const { return scanning_; }
    Progress progress() const;

    // Opens a plugin from the list. The description may be older than the last move of its file.
    std::unique_ptr<juce::AudioPluginInstance> load(const juce::PluginDescription& plugin, double sampleRate, int blockSize,
                                                    juce::String& problem) const;

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml(const juce::XmlElement& xml);

private:
    struct Finding
    {
        juce::String file;
        PluginScanResult result;
        juce::Time modified;
    };

    void run() override;
    void handleAsyncUpdate() override;
    void take(const Finding& finding);
    void changed() { listeners_.call(&Listener::libraryChanged); }

    const PluginScanCommand scanCommand_;
    std::unique_ptr<juce::AudioPluginFormatManager> formats_;
    std::vector<Plugin> plugins_;
    std::vector<Blocked> blocked_;
    juce::StringArray userFolders_;
    juce::ListenerList<Listener> listeners_;
    bool scanning_ = false;

    // What the running scan started from.
    std::vector<Plugin> scanPlugins_;
    std::vector<Blocked> scanBlocked_;
    juce::FileSearchPath scanFolders_;
    bool scanEverything_ = false;

    std::atomic<bool> skip_ { false };
    mutable std::mutex mutex_; // guards what the scan hands over
    std::vector<Finding> findings_;
    std::optional<juce::StringArray> gone_; // files that no longer exist, once the scan is through
    Progress progress_;
    bool ended_ = false;
};

} // namespace toanjam
