#include "app/RecordingSession.h"

#include "app/Preferences.h"

namespace toanjam
{

namespace
{
const juce::StringArray kFormats { "wav", "flac", "ogg" };

struct SourceOption
{
    const char* setting;
    const char* text;
    std::uint32_t source;
    bool on;
};

const std::array<SourceOption, 4> kSources { {
    { "recordScore", "Score instruments", RecordingSettings::score, true },
    { "recordBacking", "Backing track", RecordingSettings::backing, true },
    { "recordMetronome", "Metronome and count-in", RecordingSettings::metronome, false },
    { "recordProcessed", "My guitar, with effects", RecordingSettings::processedInput, true } } };
} // namespace

RecordingSession::RecordingSession(TransportEngine& transport, AppSettings& settings)
    : transport_(transport)
    , settings_(settings)
{
}

juce::File RecordingSession::folder() const
{
    const auto chosen = settings_.values().getValue("recordFolder");
    return juce::File::isAbsolutePath(chosen)
        ? juce::File(chosen)
        : juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("ToanJam Recordings");
}

juce::String RecordingSession::toggle(const juce::String& songTitle)
{
    return isActive() ? finish() : start(songTitle);
}

juce::String RecordingSession::start(const juce::String& songTitle)
{
    RecordingSettings take;
    take.sources = 0;
    for (const auto& source : kSources)
        if (option(source.setting, source.on))
            take.sources |= source.source;
    // The untouched guitar goes on its own: mixed with the processed one it would sound twice.
    if (option("recordDry", false))
    {
        take.sources &= ~static_cast<std::uint32_t>(RecordingSettings::processedInput);
        const auto right = transport_.getInputChannel() % 2 == 1;
        take.sources |= transport_.isInputStereo() ? RecordingSettings::inputLeft | RecordingSettings::inputRight
                      : right                      ? RecordingSettings::inputRight
                                                   : RecordingSettings::inputLeft;
    }

    constexpr auto kGuitar = RecordingSettings::processedInput | RecordingSettings::inputLeft | RecordingSettings::inputRight;
    if ((take.sources & kGuitar) != 0 && !transport_.isInputEnabled())
    {
        if (const auto error = transport_.setInputEnabled(true); error.isNotEmpty())
            return error;
        openedInput_ = true;
    }

    const auto directory = folder();
    if (const auto made = directory.createDirectory(); made.failed())
        return made.getErrorMessage();
    const auto name = juce::File::createLegalFileName(songTitle + " " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H.%M.%S"));
    const auto format = juce::jlimit(0, kFormats.size() - 1, settings_.values().getIntValue("recordFormat", 0));
    take.file = directory.getNonexistentChildFile(name.trim(), "." + kFormats[format]);

    const auto error = transport_.startRecording(take);
    if (error.isEmpty() && option("recordStartsPlayback", true))
        transport_.play();
    return error;
}

juce::String RecordingSession::finish()
{
    transport_.stopRecording();
    if (option("recordStopsPlayback", true))
        transport_.pause();
    if (std::exchange(openedInput_, false) && !transport_.isMonitoringEnabled())
        transport_.setInputEnabled(false);

    const auto take = transport_.getRecordingStatus();
    if (option("recordCopiesPath", false))
        juce::SystemClipboard::copyTextToClipboard(take.file.getFullPathName());
    if (option("recordOpensFolder", true))
        take.file.revealToUser();
    if (option("recordPlaysBack", false))
        take.file.startAsProcess();
    return take.damaged ? "The disk could not keep up, so parts of the recording are missing." : juce::String();
}

std::unique_ptr<juce::Component> RecordingSession::makePage()
{
    auto page = std::make_unique<SettingsPage>();
    const auto addSwitch = [&](const char* setting, const juce::String& text, bool fallback)
    {
        page->addSwitch(text, option(setting, fallback), [this, setting](bool on) { settings_.values().setValue(setting, on); });
    };

    page->addHeading("What to record");
    for (const auto& source : kSources)
        addSwitch(source.setting, source.text, source.on);
    addSwitch("recordDry", "My guitar, without effects instead", false);

    page->addHeading("File");
    page->addChoice("Format", { "WAV", "FLAC", "OGG" }, settings_.values().getIntValue("recordFormat", 0),
                    [this](int index) { settings_.values().setValue("recordFormat", index); });
    page->addButton("Folder", "Choose...", [this]
    {
        chooser_ = std::make_unique<juce::FileChooser>("Folder for recordings", folder());
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this](const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() != juce::File())
                                      settings_.values().setValue("recordFolder", fc.getResult().getFullPathName());
                              });
    });

    page->addHeading("When recording");
    addSwitch("recordStartsPlayback", "Start playing when recording starts", true);
    addSwitch("recordStopsPlayback", "Stop playing when it ends", true);
    addSwitch("recordOpensFolder", "Then show the file in its folder", true);
    addSwitch("recordPlaysBack", "Then play the recording", false);
    addSwitch("recordCopiesPath", "Then copy its path", false);
    return page;
}

} // namespace toanjam
