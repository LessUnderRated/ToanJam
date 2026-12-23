#pragma once

#include <map>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

struct LibraryEntry
{
    juce::File file;
    juce::String title;
    juce::String artist;
    juce::Time modified;
};

// Finds song files under the library folders on a background thread. Titles are cached
// in cacheFile, so only new or changed files are opened on later scans.
class SongLibrary final : public juce::ChangeBroadcaster,
                          private juce::Thread,
                          private juce::AsyncUpdater
{
public:
    // Reads the title and artist from a file; runs on the scan thread.
    using MetaReader = std::function<void(const juce::File&, LibraryEntry&)>;

    SongLibrary(juce::File cacheFile, juce::String filePatterns, MetaReader reader);
    ~SongLibrary() override;

    void scan(const juce::StringArray& folders);
    bool isScanning() const { return isThreadRunning(); }
    std::vector<LibraryEntry> entries() const;

private:
    void run() override;
    void handleAsyncUpdate() override { sendChangeMessage(); }
    std::map<juce::String, LibraryEntry> loadCache() const;
    void saveCache(const std::vector<LibraryEntry>& entries) const;

    const juce::File cacheFile_;
    const juce::String patterns_;
    const MetaReader reader_;
    juce::StringArray folders_; // only written while the thread is stopped
    mutable juce::CriticalSection lock_;
    std::vector<LibraryEntry> entries_;
};

} // namespace toanjam
