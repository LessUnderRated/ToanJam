#include "app/AppSettings.h"

namespace toanjam
{

namespace
{
juce::PropertiesFile::Options makeOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "ToanJam";
    options.filenameSuffix = "settings";
    options.osxLibrarySubFolder = "Application Support";
    options.folderName = "ToanJam";
    options.millisecondsBeforeSaving = 1000;
    return options;
}
} // namespace

AppSettings::AppSettings(juce::File file)
    : values_(file == juce::File() ? makeOptions().getDefaultFile() : file, makeOptions())
{
    recent_.setMaxNumberOfItems(12);
    recent_.restoreFromString(values_.getValue("recentFiles"));
}

AppSettings::~AppSettings()
{
    values_.saveIfNeeded();
}

juce::Array<juce::File> AppSettings::recentFiles() const
{
    juce::Array<juce::File> files;
    for (int i = 0; i < recent_.getNumFiles(); ++i)
        files.add(recent_.getFile(i));
    return files;
}

void AppSettings::addRecentFile(const juce::File& file)
{
    recent_.addFile(file);
    values_.setValue("recentFiles", recent_.toString());
}

void AppSettings::clearRecentFiles()
{
    recent_.clear();
    values_.removeValue("recentFiles");
}

juce::StringArray AppSettings::libraryFolders() const
{
    auto folders = juce::StringArray::fromLines(values_.getValue("libraryFolders"));
    folders.removeEmptyStrings();
    return folders;
}

void AppSettings::setLibraryFolders(const juce::StringArray& folders)
{
    values_.setValue("libraryFolders", folders.joinIntoString("\n"));
}

} // namespace toanjam
