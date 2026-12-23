#pragma once

#include <JuceHeader.h>

#include "app/AppSettings.h"
#include "audio/TransportEngine.h"
#include "song/SongDocument.h"

namespace toanjam
{

// Everything between the open song and the disk: opening, saving, exporting, printing and
// mixing down, with the dialogs that go with them. Slow work runs on background threads.
class SongFiles final
{
public:
    SongFiles(SongDocument& document, TransportEngine& transport, AppSettings& settings, juce::Component& owner);
    ~SongFiles();

    static juce::String readablePatterns(); // "*.psarc;*.gp5;..." for choosers and the library
    static bool canOpen(const juce::File& file);
    static bool isAudio(const juce::File& file);

    void newSong();
    void open(const juce::File& file);
    void openLast(); // the song and track of the last time, if it is still there
    void chooseAndOpen();
    void save();
    void saveAs();
    void chooseAndExport();
    void print(); // the active track, as a PDF in the system's viewer
    void printImage(const juce::Image& page, const juce::String& name);
    void chooseAndMixDown();
    void setBackingTrack(const juce::File& file);

    // Runs the action now, or once the user has saved or given up unsaved changes.
    void whenSafeToClose(std::function<void()> action);

    bool isBusy() const { return busy_; }
    std::function<void()> onBusyChanged;
    // What else belongs in a project: added when it is saved, handed back when it is opened.
    std::function<void(juce::DynamicObject&)> onSaving;
    std::function<void(const juce::var&)> onRestoring;
    std::function<void()> onOpened; // a song was opened and is ready to play

private:
    class MixdownJob;

    void setBusy(bool busy);
    void openTabFileOrArchive(const juce::File& file);
    void openArchive(const juce::File& file);
    void loadArchive(const juce::File& file, const std::string& songKey);
    void openTabFile(const juce::File& file);
    void finishOpening(const juce::File& file, const std::string& songKey = {});
    bool writeProject(const juce::File& file);
    void saveAsThen(std::function<void()> saved);
    juce::File suggestedFile(const juce::String& extension) const;
    void choose(const juce::String& title, const juce::File& start, const juce::String& patterns, bool saving,
                std::function<void(const juce::File&)> chosen);
    void showMessage(juce::MessageBoxIconType icon, const juce::String& title, const juce::String& text);

    SongDocument& document_;
    TransportEngine& transport_;
    AppSettings& settings_;
    juce::Component& owner_;
    juce::ThreadPool loader_ { juce::ThreadPoolOptions {}.withThreadName("Song loader").withNumberOfThreads(1) };
    std::unique_ptr<juce::FileChooser> chooser_;
    std::unique_ptr<MixdownJob> mixdown_;
    int trackToShow_ = -1; // once the song that is loading is open
    int request_ = 0; // only the newest request may replace the song
    bool busy_ = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE(SongFiles)
};

// The mixer, loop and speed as stored in a project.
juce::var practiceStateToVar(const TransportEngine& transport, std::size_t trackCount);
void applyPracticeState(TransportEngine& transport, const juce::var& state, std::size_t trackCount);

} // namespace toanjam
