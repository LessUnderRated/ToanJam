#include <JuceHeader.h>

#include "app/SongFiles.h"
#include "formats/ScoreFormats.h"
#include "ingest/CdlcLoader.h"
#include "scoreview/ScorePages.h"

namespace toanjam
{

// Takes real songs through the whole app: open, play, edit, save, reopen, export, print.
// Skipped unless TOANJAM_SONG_DIR names a folder. TOANJAM_SHARD=1/4 checks every fourth song,
// so several copies can share the work.
class RealSongTests final : public juce::UnitTest
{
public:
    RealSongTests() : juce::UnitTest("Real songs", "songs") {}

    void runTest() override
    {
        beginTest("songs survive the whole app");
        const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SONG_DIR", {});
        if (folder.isEmpty())
            return;

        const auto shard = juce::StringArray::fromTokens(juce::SystemStats::getEnvironmentVariable("TOANJAM_SHARD", "0/1"), "/", "");
        auto files = juce::File(folder).findChildFiles(juce::File::findFiles, false, SongFiles::readablePatterns());
        files.sort();
        expect(!files.isEmpty(), "no songs in " + folder);
        for (int i = shard[0].getIntValue(); i < files.size(); i += juce::jmax(1, shard[1].getIntValue()))
            check(files[i]);
    }

private:
    static constexpr double kRate = 48000.0;

    void check(const juce::File& file)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        name_ = file.getFileNameWithoutExtension();
        SongDocument document;
        if (file.hasFileExtension("psarc"))
        {
            auto loaded = ingest::loadImportedSong(file);
            if (!expectThat(loaded.ok(), "does not open: " + loaded.error))
                return;
            expectThat(loaded.audioError.empty(), "has no audio: " + loaded.audioError);
            document.openSong(std::move(loaded.song), file);
        }
        else
        {
            auto loaded = importScore(file);
            if (!expectThat(loaded.score.has_value(), "does not open: " + loaded.error.toStdString()))
                return;
            document.openScore(std::move(*loaded.score), file);
        }
        const auto opened = juce::Time::getMillisecondCounterHiRes();

        const auto original = document.song();
        const auto backing = play(*original, false);
        const auto synth = play(*original, true);
        const auto played = juce::Time::getMillisecondCounterHiRes();

        // Any edit switches playback from the imported notes to the ones compiled from the tab.
        document.edit("Rename", [](Score& score) { score.comments = "edited"; });
        compare(*original, *document.song());
        roundTrip(*document.score());
        for (std::size_t track = 0; track < document.score()->tracks.size(); ++track)
            expectThat(ScorePages(*document.score(), track, {}).count() > 0, "has an empty print");

        logMessage(name_ + ": " + juce::String(original->tracks.size()) + " tracks, opened in " + ms(opened - started)
                   + ", played " + ms(played - opened) + ", rest " + ms(juce::Time::getMillisecondCounterHiRes() - played)
                   + ", backing peak " + juce::String(backing, 2) + ", synth peak " + juce::String(synth, 2));
    }

    static juce::String ms(double value) { return juce::String(juce::roundToInt(value)) + " ms"; }

    bool expectThat(bool ok, const std::string& problem)
    {
        expect(ok, name_ + " " + juce::String::fromUTF8(problem.c_str()));
        return ok;
    }

    // Renders a stretch from the middle, at normal and at slow speed. Returns the highest level.
    float play(const Song& song, bool synth)
    {
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(std::make_shared<const Song>(song));
        if (synth)
        {
            for (std::size_t i = 0; i < song.tracks.size(); ++i)
                engine.setChannel(ChannelId::track(i), {});
        }
        else
        {
            if (!song.backingAudioPath)
                return 0.0f;
            engine.loadBackingFile(*song.backingAudioPath);
            expectThat(engine.hasBackingAudio(), "cannot play its recording");
            for (int i = 0; i < 2000 && !engine.isBackingReady(); ++i)
                juce::Thread::sleep(10);
            expectThat(engine.isBackingReady(), "takes over 20 seconds to decode");
        }

        auto peak = 0.0f;
        auto finite = true;
        juce::AudioBuffer<float> block(2, 512);
        for (const auto rate : { 1.0, 0.6 })
        {
            const auto start = middleOf(song);
            engine.setPlaybackRate(rate);
            engine.seek(start);
            engine.play();
            constexpr auto blocks = static_cast<int>(6.0 * kRate / 512.0);
            for (int i = 0; i < blocks; ++i)
            {
                engine.render(block);
                for (int channel = 0; channel < 2; ++channel)
                    for (int n = 0; n < block.getNumSamples(); ++n)
                        finite = finite && std::isfinite(block.getSample(channel, n));
                peak = juce::jmax(peak, block.getMagnitude(0, block.getNumSamples()));
            }
            engine.pause();
        }
        expectThat(finite, "plays broken samples");
        expectThat(peak > 0.02f, synth ? "is silent in the synth" : "has a silent recording");
        expectThat(peak <= 1.001f, "plays louder than full scale");
        return peak;
    }

    // Where the busiest track is halfway through its notes, so there is something to hear.
    static double middleOf(const Song& song)
    {
        const auto busiest = std::max_element(song.tracks.begin(), song.tracks.end(),
                                              [](const Track& a, const Track& b) { return a.notes.size() < b.notes.size(); });
        return busiest == song.tracks.end() || busiest->notes.empty() ? 0.0 : busiest->notes[busiest->notes.size() / 2].timeSec;
    }

    void compare(const Song& before, const Song& after)
    {
        expectThat(before.tracks.size() == after.tracks.size(), "loses tracks when edited");
        for (std::size_t t = 0; t < juce::jmin(before.tracks.size(), after.tracks.size()); ++t)
        {
            const auto& a = before.tracks[t].notes;
            const auto& b = after.tracks[t].notes;
            // Grace notes and trills may be written out differently, so allow a little drift.
            const auto difference = std::abs(static_cast<double>(a.size()) - static_cast<double>(b.size()));
            expectThat(difference <= 0.02 * static_cast<double>(a.size()) + 2.0,
                       "changes from " + std::to_string(a.size()) + " to " + std::to_string(b.size()) + " notes when edited");

            // Match by string and fret near the same moment.
            auto lost = 0, slidesLost = 0;
            for (const auto& note : a)
            {
                const auto from = std::lower_bound(b.begin(), b.end(), note.timeSec - 0.06,
                                                   [](const Note& n, double time) { return n.timeSec < time; });
                const auto found = std::find_if(from, b.end(), [&](const Note& n)
                {
                    return n.timeSec > note.timeSec + 0.06 || (n.stringIndex == note.stringIndex && n.fret == note.fret);
                });
                if (found == b.end() || found->timeSec > note.timeSec + 0.06)
                    ++lost;
                else if (note.slideTo >= 0 && note.slideTo != note.fret && found->slideTo != note.slideTo)
                {
                    ++slidesLost;
                    logMessage(name_ + " slide at " + juce::String(note.timeSec, 2) + " s, string " + juce::String(note.stringIndex)
                               + ", fret " + juce::String(note.fret) + " to " + juce::String(note.slideTo) + " became " + juce::String(found->slideTo));
                }
            }
            expectThat(lost == 0, "loses or moves " + std::to_string(lost) + " notes when edited");
            // Known gap: a grace note cannot hold a slide that leads away from its main note.
            expectThat(slidesLost <= 4, "changes the end of " + std::to_string(slidesLost) + " slides when edited");
        }
    }

    void roundTrip(const Score& score)
    {
        const juce::TemporaryFile project(".toanjam"), midi(".mid"), xml(".musicxml"), guitarPro(".gp5");
        const auto saved = exportScore(score, project.getFile());
        expectThat(saved.wasOk(), "does not save: " + saved.getErrorMessage().toStdString());
        const auto reopened = importScore(project.getFile());
        expectThat(reopened.score.has_value() && *reopened.score == score, "changes when saved and reopened");

        for (const auto* file : { &midi, &xml, &guitarPro })
        {
            const auto extension = file->getFile().getFileExtension().toStdString();
            const auto exported = exportScore(score, file->getFile());
            if (!expectThat(exported.wasOk(), "does not export to " + extension + ": " + exported.getErrorMessage().toStdString()))
                continue;
            const auto back = importScore(file->getFile());
            if (!expectThat(back.score.has_value(), "makes a " + extension + " that does not open: " + back.error.toStdString()))
                continue;
            expectThat(back.score->tracks.size() == score.tracks.size(), "loses tracks in " + extension);
        }
    }

    juce::String name_;
};

static RealSongTests realSongTests;

} // namespace toanjam
