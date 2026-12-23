#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// Per-user settings. Pass a file to keep tests away from the real ones.
class AppSettings
{
public:
    explicit AppSettings(juce::File file = {});
    ~AppSettings();

    juce::PropertiesFile& values() { return values_; }

    juce::Array<juce::File> recentFiles() const;
    void addRecentFile(const juce::File& file);
    void clearRecentFiles();

    juce::StringArray libraryFolders() const;
    void setLibraryFolders(const juce::StringArray& folders);

    juce::File dataFolder() const { return values_.getFile().getParentDirectory(); }

private:
    juce::PropertiesFile values_;
    juce::RecentlyOpenedFilesList recent_;
};

} // namespace toanjam
