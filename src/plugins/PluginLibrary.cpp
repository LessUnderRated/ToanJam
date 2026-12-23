#include "plugins/PluginLibrary.h"

#include <algorithm>

namespace toanjam
{

namespace
{
juce::FileSearchPath defaultFolders(const juce::AudioPluginFormatManager& formats)
{
    juce::FileSearchPath folders;
    for (auto* format : formats.getFormats())
        folders.addPath(format->getDefaultLocationsToSearch());
    folders.removeRedundantPaths();
    return folders;
}

// The same plugin, wherever its file is.
bool isSamePlugin(const juce::PluginDescription& a, const juce::PluginDescription& b)
{
    return a.pluginFormatName == b.pluginFormatName && a.uniqueId == b.uniqueId && a.name == b.name;
}
} // namespace

PluginLibrary::PluginLibrary(PluginScanCommand scanCommand, std::unique_ptr<juce::AudioPluginFormatManager> formats)
    : juce::Thread("Plugin scan")
    , scanCommand_(std::move(scanCommand))
    , formats_(std::move(formats))
{
    if (formats_ == nullptr)
    {
        formats_ = std::make_unique<juce::AudioPluginFormatManager>();
        juce::addDefaultFormatsToManager(*formats_);
    }
}

PluginLibrary::~PluginLibrary()
{
    stopThread(10000);
    cancelPendingUpdate();
}

void PluginLibrary::setEnabled(const juce::PluginDescription& plugin, bool enabled)
{
    for (auto& known : plugins_)
        if (known.description.isDuplicateOf(plugin))
            known.enabled = enabled;
    changed();
}

void PluginLibrary::removeMissing()
{
    std::erase_if(plugins_, [](const auto& known) { return known.missing; });
    changed();
}

void PluginLibrary::unblock(const juce::String& file)
{
    std::erase_if(blocked_, [&](const auto& entry) { return entry.file == file; });
    changed();
}

juce::StringArray PluginLibrary::standardFolders() const
{
    const auto folders = defaultFolders(*formats_);
    juce::StringArray paths;
    for (int i = 0; i < folders.getNumPaths(); ++i)
        paths.add(folders[i].getFullPathName());
    return paths;
}

void PluginLibrary::setUserFolders(const juce::StringArray& folders)
{
    userFolders_ = folders;
    userFolders_.removeDuplicates(true);
    changed();
}

// ---------------------------------------------------------------- Scanning

void PluginLibrary::startScan(bool everything)
{
    if (scanning_)
        return;
    stopThread(10000);
    if (everything)
        blocked_.clear();
    scanPlugins_ = plugins_;
    scanBlocked_ = blocked_;
    scanFolders_ = defaultFolders(*formats_);
    for (const auto& folder : userFolders_)
        scanFolders_.addIfNotAlreadyThere(juce::File(folder));
    scanFolders_.removeRedundantPaths();
    scanEverything_ = everything;
    findings_.clear();
    gone_.reset();
    progress_ = {};
    ended_ = false;
    skip_ = false;
    scanning_ = true;
    startThread();
    changed();
}

void PluginLibrary::cancelScan()
{
    signalThreadShouldExit();
}

void PluginLibrary::skipFile()
{
    skip_ = true;
}

PluginLibrary::Progress PluginLibrary::progress() const
{
    const std::scoped_lock lock(mutex_);
    return progress_;
}

void PluginLibrary::run()
{
    struct Job
    {
        juce::AudioPluginFormat* format;
        juce::String file;
    };
    std::vector<Job> jobs;
    for (auto* format : formats_->getFormats())
    {
        for (const auto& file : format->searchPathsForPlugins(scanFolders_, true, false))
        {
            const auto modified = juce::File(file).getLastModificationTime();
            const auto blocked = std::any_of(scanBlocked_.begin(), scanBlocked_.end(), [&](const auto& entry)
            { return entry.file == file && entry.modified == modified; });
            auto known = false;
            auto upToDate = true;
            for (const auto& plugin : scanPlugins_)
            {
                if (plugin.description.fileOrIdentifier != file)
                    continue;
                known = true;
                upToDate = upToDate && !plugin.missing && !format->pluginNeedsRescanning(plugin.description);
            }
            if (!blocked && (scanEverything_ || !known || !upToDate))
                jobs.push_back({ format, file });
        }
        if (threadShouldExit())
            break;
    }

    for (std::size_t i = 0; i < jobs.size() && !threadShouldExit(); ++i)
    {
        const auto& job = jobs[i];
        {
            const std::scoped_lock lock(mutex_);
            progress_ = { static_cast<int>(i), static_cast<int>(jobs.size()), job.file };
        }
        skip_ = false;
        auto result = scanPluginFile(scanCommand_, job.format->getName(), job.file, [this] { return threadShouldExit() || skip_; });
        if (result.cancelled && threadShouldExit())
            break;
        if (result.cancelled)
            result.problem = "Skipped while it was examined";
        {
            const std::scoped_lock lock(mutex_);
            findings_.push_back({ job.file, std::move(result), juce::File(job.file).getLastModificationTime() });
        }
        triggerAsyncUpdate();
    }

    juce::StringArray gone;
    for (const auto& plugin : scanPlugins_)
        if (!formats_->doesPluginStillExist(plugin.description))
            gone.addIfNotAlreadyThere(plugin.description.fileOrIdentifier);
    {
        const std::scoped_lock lock(mutex_);
        gone_ = gone;
        progress_.done = progress_.total;
        ended_ = true;
    }
    triggerAsyncUpdate();
}

void PluginLibrary::take(const Finding& finding)
{
    std::erase_if(blocked_, [&](const auto& entry) { return entry.file == finding.file; });
    if (finding.result.plugins.empty())
    {
        std::erase_if(plugins_, [&](const auto& known) { return known.description.fileOrIdentifier == finding.file; });
        blocked_.push_back({ finding.file, finding.result.problem, finding.modified });
        return;
    }

    // A plugin that was switched off stays off, also when it has moved.
    std::vector<Plugin> fresh;
    for (const auto& description : finding.result.plugins)
    {
        const auto known = std::find_if(plugins_.begin(), plugins_.end(), [&](const auto& plugin)
        { return isSamePlugin(plugin.description, description); });
        fresh.push_back({ description, known == plugins_.end() || known->enabled });
    }
    std::erase_if(plugins_, [&](const auto& known) { return known.description.fileOrIdentifier == finding.file; });
    plugins_.insert(plugins_.end(), fresh.begin(), fresh.end());
}

void PluginLibrary::handleAsyncUpdate()
{
    std::vector<Finding> findings;
    std::optional<juce::StringArray> gone;
    auto ended = false;
    {
        const std::scoped_lock lock(mutex_);
        findings.swap(findings_);
        gone.swap(gone_);
        ended = std::exchange(ended_, false);
    }
    for (const auto& finding : findings)
        take(finding);
    if (gone.has_value())
    {
        for (auto& plugin : plugins_)
            plugin.missing = gone->contains(plugin.description.fileOrIdentifier);
        // One that turned up in another folder is not missing.
        const auto all = plugins_;
        std::erase_if(plugins_, [&](const auto& lost)
        {
            return lost.missing && std::any_of(all.begin(), all.end(), [&](const auto& plugin)
            { return !plugin.missing && isSamePlugin(plugin.description, lost.description); });
        });
    }
    if (ended)
        scanning_ = false;
    changed();
    if (ended)
        listeners_.call(&Listener::scanFinished);
}

// ---------------------------------------------------------------- Loading and saving

std::unique_ptr<juce::AudioPluginInstance> PluginLibrary::load(const juce::PluginDescription& plugin, double sampleRate,
                                                               int blockSize, juce::String& problem) const
{
    // Chain files come from anywhere, so the path in them is not trusted: only plugins found by
    // a scan are opened.
    const Plugin* found = nullptr;
    for (const auto& known : plugins_)
        if (isSamePlugin(known.description, plugin) && formats_->doesPluginStillExist(known.description)
            && (found == nullptr || known.description.fileOrIdentifier == plugin.fileOrIdentifier))
            found = &known;
    if (found == nullptr)
    {
        problem = "Not found on this computer";
        return nullptr;
    }
    auto instance = formats_->createPluginInstance(found->description, sampleRate, blockSize, problem);
    if (instance == nullptr && problem.isEmpty())
        problem = "Could not be opened";
    return instance;
}

std::unique_ptr<juce::XmlElement> PluginLibrary::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement>("PLUGINLIBRARY");
    for (const auto& folder : userFolders_)
        xml->createNewChildElement("FOLDER")->setAttribute("path", folder);
    for (const auto& plugin : plugins_)
    {
        auto entry = plugin.description.createXml();
        entry->setAttribute("enabled", plugin.enabled);
        entry->setAttribute("missing", plugin.missing);
        xml->addChildElement(entry.release());
    }
    for (const auto& entry : blocked_)
    {
        auto* child = xml->createNewChildElement("BLOCKED");
        child->setAttribute("file", entry.file);
        child->setAttribute("reason", entry.reason);
        child->setAttribute("modified", juce::String::toHexString(entry.modified.toMilliseconds()));
    }
    return xml;
}

void PluginLibrary::fromXml(const juce::XmlElement& xml)
{
    if (!xml.hasTagName("PLUGINLIBRARY"))
        return;
    plugins_.clear();
    blocked_.clear();
    userFolders_.clear();
    for (const auto* child : xml.getChildIterator())
    {
        if (child->hasTagName("FOLDER"))
            userFolders_.add(child->getStringAttribute("path"));
        else if (child->hasTagName("BLOCKED"))
            blocked_.push_back({ child->getStringAttribute("file"), child->getStringAttribute("reason"),
                                 juce::Time(child->getStringAttribute("modified").getHexValue64()) });
        else if (juce::PluginDescription description; description.loadFromXml(*child))
            plugins_.push_back({ description, child->getBoolAttribute("enabled", true), child->getBoolAttribute("missing") });
    }
    changed();
}

} // namespace toanjam
