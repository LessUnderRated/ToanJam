#include "app/SongFiles.h"

#include "app/Theme.h"
#include "formats/ScoreFormats.h"
#include "ingest/CdlcLoader.h"
#include "library/SongPicker.h"
#include "scoreview/ScorePages.h"

namespace toanjam
{

namespace
{
constexpr const char* kProjectExtension = "toanjam";
constexpr const char* kAudioExtensions = "wav;mp3;ogg;flac;aif;aiff;wma;m4a";
constexpr const char* kMixdownPatterns = "*.wav;*.flac;*.ogg";
constexpr int kMaxWarnings = 8;

juce::String text(const std::string& utf8)
{
    return juce::String::fromUTF8(utf8.c_str());
}

// Printing goes through the system's own viewer, which reads these.
juce::File printFile(const juce::String& name)
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ToanJam print");
    folder.createDirectory();
    return folder.getChildFile(name);
}

juce::var channelToVar(const ChannelState& state)
{
    auto* object = new juce::DynamicObject();
    object->setProperty("gain", state.gain);
    object->setProperty("pan", state.pan);
    object->setProperty("muted", state.muted);
    object->setProperty("solo", state.solo);
    return object;
}

ChannelState channelFromVar(const juce::var& value)
{
    ChannelState state;
    state.gain = juce::jlimit(0.0f, 1.5f, static_cast<float>(value.getProperty("gain", 1.0)));
    state.pan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(value.getProperty("pan", 0.0)));
    state.muted = value.getProperty("muted", false);
    state.solo = value.getProperty("solo", false);
    return state;
}

// Channels a project remembers besides its tracks. Master volume belongs to the room, not the song.
const std::array<std::pair<const char*, ChannelId::Fixed>, 4> kFixedChannels { {
    { "metronome", ChannelId::metronome }, { "backing", ChannelId::backing },
    { "playAlong", ChannelId::playAlong }, { "pluginHost", ChannelId::pluginHost } } };
} // namespace

juce::var practiceStateToVar(const TransportEngine& transport, std::size_t trackCount)
{
    auto* state = new juce::DynamicObject();
    for (const auto& [name, id] : kFixedChannels)
        state->setProperty(name, channelToVar(transport.getChannel(id)));
    juce::Array<juce::var> tracks;
    for (std::size_t i = 0; i < trackCount; ++i)
        tracks.add(channelToVar(transport.getChannel(ChannelId::track(i))));
    state->setProperty("tracks", tracks);

    const auto loop = transport.getLoopRegion();
    state->setProperty("loopStart", loop.startSec);
    state->setProperty("loopEnd", loop.endSec);
    state->setProperty("loopOn", loop.enabled);
    return state;
}

void applyPracticeState(TransportEngine& transport, const juce::var& state, std::size_t trackCount)
{
    if (!state.isObject())
        return;
    for (const auto& [name, id] : kFixedChannels)
        if (const auto& channel = state[name]; channel.isObject())
            transport.setChannel(id, channelFromVar(channel));
    if (const auto* tracks = state["tracks"].getArray())
        for (int i = 0; i < juce::jmin(tracks->size(), static_cast<int>(trackCount)); ++i)
            transport.setChannel(ChannelId::track(static_cast<std::size_t>(i)), channelFromVar((*tracks)[i]));
    transport.setLoopRegion(state.getProperty("loopStart", 0.0), state.getProperty("loopEnd", 0.0),
                            state.getProperty("loopOn", false));
}

// ---------------------------------------------------------------- Mixing down

class SongFiles::MixdownJob final : public juce::ThreadWithProgressWindow
{
public:
    MixdownJob(std::unique_ptr<Mixdown> mixdown, juce::File file, juce::Component& owner,
               std::function<void(const juce::String&)> failed)
        : ThreadWithProgressWindow("Exporting audio", true, true, 10000, "Cancel", &owner)
        , mixdown_(std::move(mixdown))
        , file_(std::move(file))
        , failed_(std::move(failed))
    {
        setStatusMessage(file_.getFileName());
    }

    ~MixdownJob() override { stopThread(10000); }

    void run() override
    {
        error_ = mixdown_->run([this](double done)
        {
            setProgress(done);
            return !threadShouldExit();
        });
    }

    void threadComplete(bool cancelled) override
    {
        if (error_.isNotEmpty())
            failed_(error_);
        else if (!cancelled)
            file_.revealToUser();
    }

private:
    std::unique_ptr<Mixdown> mixdown_;
    juce::File file_;
    std::function<void(const juce::String&)> failed_;
    juce::String error_;
};

// ---------------------------------------------------------------- Opening

SongFiles::SongFiles(SongDocument& document, TransportEngine& transport, AppSettings& settings, juce::Component& owner)
    : document_(document)
    , transport_(transport)
    , settings_(settings)
    , owner_(owner)
{
}

SongFiles::~SongFiles()
{
    ++request_;
    loader_.removeAllJobs(true, 30000);
}

juce::String SongFiles::readablePatterns()
{
    return "*.psarc;" + scoreFilePatterns(false);
}

bool SongFiles::canOpen(const juce::File& file)
{
    return juce::StringArray::fromTokens(readablePatterns(), ";", "").contains("*" + file.getFileExtension(), true);
}

bool SongFiles::isAudio(const juce::File& file)
{
    return file.hasFileExtension(kAudioExtensions);
}

void SongFiles::setBusy(bool busy)
{
    busy_ = busy;
    if (onBusyChanged)
        onBusyChanged();
}

void SongFiles::newSong()
{
    whenSafeToClose([this]
    {
        ++request_;
        document_.openScore(makeEmptyScore());
        finishOpening({});
    });
}

void SongFiles::open(const juce::File& file)
{
    whenSafeToClose([this, file]
    {
        trackToShow_ = -1;
        openTabFileOrArchive(file);
    });
}

void SongFiles::chooseAndOpen()
{
    const auto recent = settings_.recentFiles();
    choose("Open song", recent.isEmpty() ? juce::File() : recent[0], readablePatterns(), false,
           [this](const juce::File& file) { open(file); });
}

void SongFiles::openLast()
{
    auto& values = settings_.values();
    const auto path = values.getValue("lastSong");
    if (path.isEmpty() || !juce::File(path).existsAsFile())
        return;
    trackToShow_ = values.getIntValue("lastTrack", 0);
    const juce::File file(path);
    if (const auto key = values.getValue("lastSongKey"); key.isNotEmpty())
        loadArchive(file, key.toStdString());
    else
        openTabFileOrArchive(file);
}

void SongFiles::openTabFileOrArchive(const juce::File& file)
{
    if (file.hasFileExtension("psarc"))
        openArchive(file);
    else
        openTabFile(file);
}

void SongFiles::finishOpening(const juce::File& file, const std::string& songKey)
{
    if (file != juce::File())
    {
        settings_.addRecentFile(file);
        settings_.values().setValue("lastSong", file.getFullPathName());
        settings_.values().setValue("lastSongKey", text(songKey));
    }
    if (const auto track = std::exchange(trackToShow_, -1); track >= 0 && track < static_cast<int>(document_.song()->tracks.size()))
        document_.setActiveTrackIndex(static_cast<std::size_t>(track));
    setBusy(false);
    if (onOpened)
        onOpened();
}

void SongFiles::openArchive(const juce::File& file)
{
    const auto request = ++request_;
    setBusy(true);
    loader_.addJob([weak = juce::WeakReference(this), file, request]
    {
        auto list = std::make_shared<ingest::CdlcSongList>(ingest::listCdlcSongs(file));
        juce::MessageManager::callAsync([weak, file, request, list]
        {
            if (weak == nullptr || weak->request_ != request)
                return;
            if (list->songs.size() < 2)
                return weak->loadArchive(file, {});

            std::vector<SongPicker::Choice> choices;
            for (const auto& song : list->songs)
                choices.push_back({ text(song.title), text(song.artist) });
            weak->setBusy(false);
            SongPicker::show(file.getFileNameWithoutExtension(), std::move(choices), weak->owner_,
                             [weak, file, list](std::size_t index)
                             {
                                 if (weak != nullptr)
                                     weak->loadArchive(file, list->songs[index].key);
                             });
        });
    });
}

void SongFiles::loadArchive(const juce::File& file, const std::string& songKey)
{
    const auto request = ++request_;
    setBusy(true);
    loader_.addJob([weak = juce::WeakReference(this), file, songKey, request]
    {
        auto result = std::make_shared<ingest::CdlcLoadResult>(ingest::loadImportedSong(file, songKey));
        juce::MessageManager::callAsync([weak, file, songKey, request, result]
        {
            if (weak == nullptr || weak->request_ != request)
                return;
            if (!result->ok())
            {
                weak->setBusy(false);
                return weak->showMessage(juce::MessageBoxIconType::WarningIcon, "Could not open the song", text(result->error));
            }
            weak->document_.openSong(std::move(result->song), file);
            weak->finishOpening(file, songKey);
            if (!result->audioError.empty())
                weak->showMessage(juce::MessageBoxIconType::InfoIcon, "No audio", text(result->audioError));
        });
    });
}

void SongFiles::openTabFile(const juce::File& file)
{
    const auto request = ++request_;
    setBusy(true);
    loader_.addJob([weak = juce::WeakReference(this), file, request]
    {
        auto result = std::make_shared<ImportResult>(importScore(file));
        juce::MessageManager::callAsync([weak, file, request, result]
        {
            if (weak == nullptr || weak->request_ != request)
                return;
            if (!result->score)
            {
                weak->setBusy(false);
                return weak->showMessage(juce::MessageBoxIconType::WarningIcon, "Could not open the song", result->error);
            }
            weak->document_.openScore(std::move(*result->score), file);
            applyPracticeState(weak->transport_, result->extras, weak->document_.score()->tracks.size());
            if (weak->onRestoring)
                weak->onRestoring(result->extras);
            weak->finishOpening(file);

            auto& warnings = result->warnings;
            if (warnings.isEmpty())
                return;
            if (const auto more = warnings.size() - kMaxWarnings; more > 0)
            {
                warnings.removeRange(kMaxWarnings, more);
                warnings.add("and " + juce::String(more) + " more");
            }
            weak->showMessage(juce::MessageBoxIconType::InfoIcon, "Some details were left out", warnings.joinIntoString("\n"));
        });
    });
}

void SongFiles::setBackingTrack(const juce::File& file)
{
    document_.edit("Set backing track", [&](Score& score)
    {
        score.backingAudioPath = file.getFullPathName().toStdString();
    });
}

// ---------------------------------------------------------------- Saving

juce::File SongFiles::suggestedFile(const juce::String& extension) const
{
    if (document_.file() != juce::File())
        return document_.file().withFileExtension(extension);

    const auto song = document_.song();
    auto name = song->artist.empty() ? text(song->title) : text(song->artist) + " - " + text(song->title);
    name = juce::File::createLegalFileName(name).trim();
    const auto recent = settings_.recentFiles();
    const auto folder = recent.isEmpty() ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                         : recent[0].getParentDirectory();
    return folder.getChildFile(name.isEmpty() ? "Untitled" : name).withFileExtension(extension);
}

bool SongFiles::writeProject(const juce::File& file)
{
    auto score = *document_.score();
    const juce::File audio(text(score.backingAudioPath.value_or(std::string())));
    // Audio taken out of an archive lives in the temp folder; a project needs its own copy.
    if (audio.existsAsFile() && audio.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
    {
        const auto copy = file.getSiblingFile(file.getFileNameWithoutExtension() + " audio" + audio.getFileExtension());
        if ((!copy.existsAsFile() || copy.getSize() != audio.getSize()) && !audio.copyFileTo(copy))
        {
            showMessage(juce::MessageBoxIconType::WarningIcon, "Could not save the song",
                        "The recording could not be copied to " + copy.getFullPathName());
            return false;
        }
        score.backingAudioPath = copy.getFullPathName().toStdString();
    }

    const auto extras = practiceStateToVar(transport_, score.tracks.size());
    if (onSaving)
        onSaving(*extras.getDynamicObject());
    const auto result = exportScore(score, file, extras);
    if (result.failed())
    {
        showMessage(juce::MessageBoxIconType::WarningIcon, "Could not save the song", result.getErrorMessage());
        return false;
    }
    document_.markSaved(file);
    settings_.addRecentFile(file);
    settings_.values().setValue("lastSong", file.getFullPathName());
    settings_.values().setValue("lastSongKey", juce::String());
    setBusy(false); // the title shows whether there are changes
    return true;
}

void SongFiles::save()
{
    if (document_.file().hasFileExtension(kProjectExtension))
        writeProject(document_.file());
    else
        saveAs();
}

void SongFiles::saveAs()
{
    saveAsThen({});
}

void SongFiles::saveAsThen(std::function<void()> saved)
{
    choose("Save song", suggestedFile(kProjectExtension), juce::String("*.") + kProjectExtension, true,
           [this, saved = std::move(saved)](const juce::File& file)
           {
               if (writeProject(file.withFileExtension(kProjectExtension)) && saved)
                   saved();
           });
}

void SongFiles::whenSafeToClose(std::function<void()> action)
{
    if (!document_.isModified())
        return action();

    const auto options = juce::MessageBoxOptions::makeOptionsYesNoCancel(
        juce::MessageBoxIconType::QuestionIcon, "Save changes?", "This song has changes that have not been saved.",
        "Save", "Discard", "Cancel", &owner_);
    juce::AlertWindow::showAsync(options, [weak = juce::WeakReference(this), action = std::move(action)](int choice)
    {
        if (weak == nullptr || choice == 0)
            return;
        if (choice == 2)
            return action();
        if (!weak->document_.file().hasFileExtension(kProjectExtension))
            return weak->saveAsThen(action);
        if (weak->writeProject(weak->document_.file()))
            action();
    });
}

// ---------------------------------------------------------------- Exporting

void SongFiles::chooseAndExport()
{
    choose("Export tab", suggestedFile("gp5"), scoreFilePatterns(true), true, [this](const juce::File& file)
    {
        if (const auto result = exportScore(*document_.score(), file); result.failed())
            showMessage(juce::MessageBoxIconType::WarningIcon, "Could not export the song", result.getErrorMessage());
    });
}

void SongFiles::print()
{
    const auto file = printFile(suggestedFile("pdf").getFileName());
    if (!ScorePages(*document_.score(), document_.activeTrackIndex(), {}).writePdf(file) || !file.startAsProcess())
        showMessage(juce::MessageBoxIconType::WarningIcon, "Could not print",
                    "The PDF could not be made or opened: " + file.getFullPathName());
}

void SongFiles::printImage(const juce::Image& page, const juce::String& name)
{
    const auto file = printFile(name + ".png");
    file.deleteFile();
    auto written = false;
    if (juce::FileOutputStream stream(file); stream.openedOk())
        written = juce::PNGImageFormat().writeImageToStream(page, stream);
    if (!written || !file.startAsProcess())
        showMessage(juce::MessageBoxIconType::WarningIcon, "Could not print",
                    "The picture could not be made or opened: " + file.getFullPathName());
}

void SongFiles::chooseAndMixDown()
{
    choose("Export audio", suggestedFile("wav"), kMixdownPatterns, true, [this](const juce::File& file)
    {
        MixdownSettings settings;
        settings.file = file;
        mixdown_ = std::make_unique<MixdownJob>(transport_.createMixdown(settings), file, owner_, [this](const juce::String& error)
        {
            showMessage(juce::MessageBoxIconType::WarningIcon, "Could not export the audio", error);
        });
        mixdown_->launchThread();
    });
}

void SongFiles::choose(const juce::String& title, const juce::File& start, const juce::String& patterns, bool saving,
                       std::function<void(const juce::File&)> chosen)
{
    using Browser = juce::FileBrowserComponent;
    chooser_ = std::make_unique<juce::FileChooser>(title, start, patterns);
    chooser_->launchAsync(saving ? Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting
                                 : Browser::openMode | Browser::canSelectFiles,
                          [chosen = std::move(chosen)](const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              // Copied: if it opens another chooser, this lambda is deleted while it runs.
                              const auto act = chosen;
                              if (file != juce::File())
                                  act(file);
                          });
}

void SongFiles::showMessage(juce::MessageBoxIconType icon, const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showMessageBoxAsync(icon, title, message, "OK", &owner_);
}

} // namespace toanjam
