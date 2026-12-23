#include "library/SongLibrary.h"

#include <set>

namespace toanjam
{

SongLibrary::SongLibrary(juce::File cacheFile, juce::String filePatterns, MetaReader reader)
    : juce::Thread("Library scan")
    , cacheFile_(std::move(cacheFile))
    , patterns_(std::move(filePatterns))
    , reader_(std::move(reader))
{
}

SongLibrary::~SongLibrary()
{
    // A scan only checks for exit between files, so give a slow one time to finish.
    stopThread(30000);
    cancelPendingUpdate();
}

void SongLibrary::scan(const juce::StringArray& folders)
{
    stopThread(30000);
    folders_ = folders;
    startThread(juce::Thread::Priority::low);
    sendChangeMessage();
}

std::vector<LibraryEntry> SongLibrary::entries() const
{
    const juce::ScopedLock lock(lock_);
    return entries_;
}

void SongLibrary::run()
{
    auto cache = loadCache();
    std::set<juce::String> seen;
    std::vector<LibraryEntry> found;

    const auto publish = [&]
    {
        {
            const juce::ScopedLock lock(lock_);
            entries_ = found;
        }
        triggerAsyncUpdate();
    };

    auto lastPublish = juce::Time::getMillisecondCounter();
    for (const auto& folder : folders_)
    {
        for (const auto& item : juce::RangedDirectoryIterator(juce::File(folder), true, patterns_, juce::File::findFiles))
        {
            if (threadShouldExit())
                return;

            const auto file = item.getFile();
            if (!seen.insert(file.getFullPathName()).second)
                continue;

            const auto cached = cache.find(file.getFullPathName());
            if (cached != cache.end() && cached->second.modified == item.getModificationTime())
            {
                found.push_back(cached->second);
            }
            else
            {
                LibraryEntry entry { file, {}, {}, item.getModificationTime() };
                reader_(file, entry);
                if (entry.title.isEmpty())
                    entry.title = file.getFileNameWithoutExtension().replaceCharacter('_', ' ');
                found.push_back(std::move(entry));
            }

            if (juce::Time::getMillisecondCounter() - lastPublish > 400)
            {
                publish();
                lastPublish = juce::Time::getMillisecondCounter();
            }
        }
    }

    saveCache(found);
    publish();
}

std::map<juce::String, LibraryEntry> SongLibrary::loadCache() const
{
    std::map<juce::String, LibraryEntry> cache;
    if (const auto xml = juce::parseXML(cacheFile_))
    {
        for (const auto* child : xml->getChildIterator())
        {
            const auto path = child->getStringAttribute("path");
            if (juce::File::isAbsolutePath(path))
                cache[path] = { juce::File(path), child->getStringAttribute("title"), child->getStringAttribute("artist"),
                                juce::Time(child->getStringAttribute("modified").getLargeIntValue()) };
        }
    }
    return cache;
}

void SongLibrary::saveCache(const std::vector<LibraryEntry>& entries) const
{
    juce::XmlElement xml("LIBRARY");
    for (const auto& entry : entries)
    {
        auto* child = xml.createNewChildElement("SONG");
        child->setAttribute("path", entry.file.getFullPathName());
        child->setAttribute("title", entry.title);
        child->setAttribute("artist", entry.artist);
        child->setAttribute("modified", juce::String(entry.modified.toMilliseconds()));
    }
    cacheFile_.getParentDirectory().createDirectory();
    xml.writeTo(cacheFile_);
}

} // namespace toanjam
