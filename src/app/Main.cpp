#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "app/MainComponent.h"
#include "audio/BackingAudio.h"
#include "ingest/CdlcLoader.h"
#include "song/SongTypes.h"

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

namespace
{
bool isCliOnlyLaunch(const juce::String& commandLine)
{
    return commandLine.contains("--rename-dlc")
        || commandLine.contains("--test-cdlc")
        || commandLine.contains("--scan-cdlc")
        || commandLine.contains("--play-cdlc");
}

juce::File findPsarcOnCommandLine(const juce::String& commandLine)
{
    const juce::ArgumentList args("ToanJam", commandLine);
    for (const auto& arg : args.arguments)
    {
        if (arg.text.startsWith("--"))
            continue;
        const auto file = arg.resolveAsFile();
        if (file.hasFileExtension(".psarc"))
            return file;
    }
    return {};
}

#if JUCE_WINDOWS
void registerPsarcFileAssociation()
{
    const auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const auto quotedCommand = "\"" + exe.getFullPathName() + "\" \"%1\"";
    const auto iconFile = exe.getSiblingFile("ToanJam.ico");
    const auto iconValue = iconFile.existsAsFile() ? iconFile.getFullPathName()
                                                   : exe.getFullPathName() + ",0";

    // "Always open with" lives here and currently points at Alacritty, which
    // wins over Software\Classes even after we register ToanJam.psarc.
    juce::WindowsRegistry::deleteKey(
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.psarc\\UserChoice");

    juce::WindowsRegistry::registerFileAssociation(".psarc",
                                                   "ToanJam.psarc",
                                                   "ToanJam Song",
                                                   exe,
                                                   0,
                                                   true);

    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\.psarc\\", "ToanJam.psarc");
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\ToanJam.psarc\\DefaultIcon\\", iconValue);
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\ToanJam.psarc\\shell\\open\\command\\",
        quotedCommand);
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\.psarc\\OpenWithProgids\\ToanJam.psarc",
        juce::String());
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\Applications\\ToanJam.exe\\shell\\open\\command\\",
        quotedCommand);
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.psarc\\OpenWithProgids\\ToanJam.psarc",
        juce::String());
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

void enableAppDarkMode()
{
    static bool attempted = false;
    if (attempted)
        return;
    attempted = true;

    if (const auto uxtheme = ::LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
    {
        using SetPreferredAppModeFn = int(WINAPI*)(int);
        if (auto* fn = reinterpret_cast<SetPreferredAppModeFn>(
                ::GetProcAddress(uxtheme, MAKEINTRESOURCEA(135))))
            fn(2); // ForceDark
    }
}

void applyDarkTitleBar(juce::Component& window)
{
    enableAppDarkMode();

    auto* handle = window.getWindowHandle();
    if (handle == nullptr)
        return;

    const auto hwnd = static_cast<HWND>(handle);
    const BOOL dark = TRUE;
    ::DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    ::DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));

    const COLORREF caption = RGB(0, 0, 0);
    const COLORREF text = RGB(237, 237, 237);
    ::DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
    ::DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));
}
#endif
} // namespace

class ToanJamApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override
    {
        return isCliOnlyLaunch(getCommandLineParameters());
    }

    void initialise(const juce::String& commandLine) override
    {
        if (commandLine.contains("--rename-dlc"))
        {
            const auto dryRun = commandLine.contains("--dry-run");
            auto path = commandLine.fromFirstOccurrenceOf("--rename-dlc", false, false).trim();
            if (path.startsWith("--dry-run"))
                path = path.fromFirstOccurrenceOf("--dry-run", false, false).trim();
            path = path.unquoted();
            try
            {
                const auto summary = toanjam::ingest::renameDlcDirectory(juce::File(path), dryRun);
                std::cout << summary << std::endl;
            }
            catch (const std::exception& ex)
            {
                std::cerr << "Rename failed: " << ex.what() << std::endl;
            }
            quit();
            return;
        }

        if (commandLine.contains("--test-cdlc"))
        {
            const auto path = commandLine.fromFirstOccurrenceOf("--test-cdlc", false, false)
                                  .trim()
                                  .unquoted();
            const auto result = toanjam::ingest::loadImportedSong(juce::File(path));

            if (!result.ok())
            {
                std::cerr << "CDLC load failed: " << result.error << std::endl;
                quit();
                return;
            }

            std::cout << "Loaded: " << result.song.artist << " - " << result.song.title << std::endl;
            std::cout << "Tracks: " << result.song.tracks.size() << std::endl;
            for (std::size_t i = 0; i < result.song.tracks.size(); ++i)
            {
                const auto& track = result.song.tracks[i];
                std::cout << "  [" << i << "] " << track.name << " notes=" << track.notes.size() << std::endl;
            }

            if (!result.song.tracks.empty())
            {
                const auto& notes = result.song.tracks.front().notes;
                std::cout << "Notes: " << notes.size() << std::endl;
                int bends = 0, hops = 0, slides = 0, harmonics = 0, mutes = 0, chords = 0;
                for (const auto& note : notes)
                {
                    using toanjam::Technique;
                    if (toanjam::hasTechnique(note.techniques, Technique::bend))
                        ++bends;
                    if (toanjam::hasTechnique(note.techniques, Technique::hammerOn)
                        || toanjam::hasTechnique(note.techniques, Technique::pullOff))
                        ++hops;
                    if (toanjam::hasTechnique(note.techniques, Technique::slide))
                        ++slides;
                    if (toanjam::hasTechnique(note.techniques, Technique::harmonic))
                        ++harmonics;
                    if (toanjam::hasTechnique(note.techniques, Technique::palmMute)
                        || toanjam::hasTechnique(note.techniques, Technique::mute))
                        ++mutes;
                    if (toanjam::hasTechnique(note.techniques, Technique::chord))
                        ++chords;
                }
                std::cout << "Techniques: bend=" << bends << " hopo=" << hops << " slide=" << slides
                          << " harmonic=" << harmonics << " mute=" << mutes << " chord=" << chords
                          << std::endl;
            }

            std::cout << "Duration: " << result.song.durationSec() << " sec" << std::endl;
            std::cout << "BPM: " << result.song.bpmAt(0.0) << std::endl;

            if (!result.debugReport.empty())
            {
                std::cout << "--- ingest ---\n" << result.debugReport;
            }

            if (result.song.backingAudioPath.has_value())
            {
                std::cout << "Audio: " << *result.song.backingAudioPath << std::endl;
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                const juce::File audioFile(*result.song.backingAudioPath);
                std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(audioFile));
                if (reader == nullptr)
                {
                    std::cout << "Audio decode: FAILED" << std::endl;
                }
                else
                {
                    const auto seconds = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
                    std::cout << "Audio decode: " << reader->sampleRate << " Hz, "
                              << reader->numChannels << " ch, " << seconds << " sec" << std::endl;

                    const auto startSample = static_cast<juce::int64>(reader->sampleRate * 30.0);
                    juce::AudioBuffer<float> probe(static_cast<int>(reader->numChannels), 4096);
                    reader->read(&probe, 0, probe.getNumSamples(), startSample, true, true);
                    float peak = 0.0f;
                    for (int ch = 0; ch < probe.getNumChannels(); ++ch)
                        peak = juce::jmax(peak, probe.getMagnitude(ch, 0, probe.getNumSamples()));
                    std::cout << "Audio peak at 30s: " << peak << std::endl;
                }

                toanjam::BackingAudio audio;
                if (!audio.load(audioFile))
                {
                    std::cout << "PCM clock: FAILED to load backing audio" << std::endl;
                }
                else
                {
                    std::cout << "PCM length: " << audio.getLengthSec() << " sec" << std::endl;
                    const auto targets = { 0.0, 5.0, 15.0, 30.0, 60.0,
                                           juce::jmax(0.0, audio.getLengthSec() * 0.5),
                                           juce::jmax(0.0, audio.getLengthSec() - 1.0) };
                    bool seekOk = true;
                    for (double target : targets)
                    {
                        if (target > audio.getLengthSec())
                            continue;
                        audio.seek(target);
                        const auto got = audio.getPositionSec();
                        const auto err = std::abs(got - target);
                        std::cout << "Seek " << target << "s -> " << got << "s err=" << err << "s" << std::endl;
                        if (err > 0.02)
                            seekOk = false;
                    }
                    std::cout << "Seek clock: " << (seekOk ? "OK" : "FAIL") << std::endl;

                    audio.setPlaybackRate(0.5);
                    audio.seek(30.0);
                    const auto halfRateErr = std::abs(audio.getPositionSec() - 30.0);
                    std::cout << "Seek at 0.5x -> " << audio.getPositionSec()
                              << "s err=" << halfRateErr << "s" << std::endl;
                    if (halfRateErr > 0.02)
                        std::cout << "Seek clock at 0.5x: FAIL" << std::endl;
                    audio.setPlaybackRate(1.0);
                    audio.seek(0.0);

                    if (!result.song.tracks.empty() && !result.song.tracks.front().notes.empty())
                    {
                        const auto firstNote = result.song.tracks.front().notes.front().timeSec;
                        const auto lastNote = result.song.tracks.front().notes.back().timeSec;
                        std::cout << "Lead vs audio: firstNote=" << firstNote
                                  << " lastNote=" << lastNote
                                  << " audioLen=" << audio.getLengthSec() << std::endl;
                        if (lastNote > audio.getLengthSec() + 0.5)
                            std::cout << "WARNING: last note is past audio end" << std::endl;
                        if (firstNote < -0.05)
                            std::cout << "WARNING: first note is before audio start" << std::endl;
                    }
                }
            }
            else
            {
                std::cout << "Audio: (none) " << result.audioError << std::endl;
            }

            quit();
            return;
        }

#if JUCE_WINDOWS
        registerPsarcFileAssociation();
#endif

        const auto startupPsarc = findPsarcOnCommandLine(commandLine);
        mainWindow_ = std::make_unique<MainWindow>(getApplicationName(), startupPsarc);

        if (commandLine.contains("--scan-cdlc"))
        {
            auto path = commandLine.fromFirstOccurrenceOf("--scan-cdlc", false, false).trim().unquoted();
            std::cout << "Play-scan: " << path << std::endl;
            mainWindow_->loadAndScan(juce::File(path));
        }
        else if (commandLine.contains("--play-cdlc"))
        {
            auto path = commandLine.fromFirstOccurrenceOf("--play-cdlc", false, false).trim().unquoted();
            std::cout << "Play-live: " << path << std::endl;
            mainWindow_->loadAndPlay(juce::File(path));
        }
    }

    void shutdown() override
    {
        mainWindow_ = nullptr;
    }

    void systemRequestedQuit() override
    {
        quit();
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        const auto file = findPsarcOnCommandLine(commandLine);
        if (file.existsAsFile() && mainWindow_ != nullptr)
            mainWindow_->loadSong(file);
    }

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow(juce::String name, juce::File initialSong = {})
            : DocumentWindow(name, juce::Colours::black, DocumentWindow::allButtons)
            , mainComponent_(std::move(initialSong))
        {
            setUsingNativeTitleBar(true);
            setMenuBar(&mainComponent_);
            setContentNonOwned(&mainComponent_, true);
            setResizable(true, true);
            centreWithSize(1280, 800);
            setVisible(true);
#if JUCE_WINDOWS
            applyDarkTitleBar(*this);
#endif
        }

        void parentHierarchyChanged() override
        {
            DocumentWindow::parentHierarchyChanged();
#if JUCE_WINDOWS
            applyDarkTitleBar(*this);
#endif
        }

        void loadAndScan(const juce::File& file)
        {
            mainComponent_.loadSongFile(file);
            mainComponent_.startHighwayScan();
        }

        void loadAndPlay(const juce::File& file)
        {
            mainComponent_.loadSongFile(file);
            mainComponent_.startHighwayLivePlay();
        }

        void loadSong(const juce::File& file)
        {
            toFront(true);
            mainComponent_.loadSongFile(file);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        toanjam::MainComponent mainComponent_;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow_;
};

START_JUCE_APPLICATION(ToanJamApplication)
