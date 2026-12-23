#include <JuceHeader.h>

#include "app/Theme.h"
#include "modules/FretboardPanel.h"
#include "modules/MatrixPanel.h"
#include "modules/MixerPanel.h"
#include "modules/OverviewBar.h"
#include "modules/PianoPanel.h"
#include "modules/TimelinePanel.h"
#include "theory/Chords.h"
#include "theory/Scales.h"
#include "tools/ChordBrowser.h"
#include "tools/ScaleBrowser.h"
#include "tools/SpeedTrainerPanel.h"
#include "tools/TunerComponent.h"

namespace toanjam
{

namespace
{
Beat beatOf(Duration duration, std::vector<StringFret> positions = {})
{
    Beat beat;
    beat.duration = duration;
    for (const auto position : positions)
    {
        ScoreNote note;
        note.stringIndex = position.stringIndex;
        note.fret = position.fret;
        beat.notes.push_back(note);
    }
    return beat;
}

ScoreTrack trackOf(const char* name, juce::uint32 colour, std::vector<int> tuning)
{
    ScoreTrack track;
    track.name = name;
    track.colourArgb = colour;
    track.tuningMidi = std::move(tuning);
    return track;
}

// Two verses and choruses over C, G, Am and F for a full band.
Score makeBandScore()
{
    Score score;
    score.title = "Render fixture";
    score.initialTempoBpm = 118.0;
    score.measures.resize(48);
    const std::vector<std::pair<int, const char*>> labels { { 0, "Intro" }, { 4, "Verse 1" }, { 16, "Chorus" },
                                                            { 24, "Verse 2" }, { 36, "Chorus" }, { 44, "Outro" } };
    for (const auto& [measure, label] : labels)
        score.measures[static_cast<std::size_t>(measure)].label = label;

    auto lead = trackOf("Lead Guitar", 0xfff2b84b, { 40, 45, 50, 55, 59, 64 });
    auto rhythm = trackOf("Rhythm Guitar", 0xff5cc8a1, { 40, 45, 50, 55, 59, 64 });
    auto seven = trackOf("Seven String", 0xffd76b9b, { 35, 40, 45, 50, 55, 59, 64 });
    auto eight = trackOf("Eight String", 0xffa98bf0, { 30, 35, 40, 45, 50, 55, 59, 64 });
    auto bass = trackOf("Bass", 0xffe5736b, { 28, 33, 38, 43 });
    auto drums = trackOf("Drums", 0xff7fb2e5, { 40, 45, 50, 55, 59, 64 });
    drums.percussion = true;
    rhythm.capo = 2;

    const std::vector<std::vector<StringFret>> chords {
        { { 1, 3 }, { 2, 2 }, { 3, 0 }, { 4, 1 }, { 5, 0 } },
        { { 0, 3 }, { 1, 2 }, { 2, 0 }, { 3, 0 }, { 4, 0 }, { 5, 3 } },
        { { 1, 0 }, { 2, 2 }, { 3, 2 }, { 4, 1 }, { 5, 0 } },
        { { 0, 1 }, { 1, 3 }, { 2, 3 }, { 3, 2 }, { 4, 1 }, { 5, 1 } } };
    const std::vector<std::vector<StringFret>> riff {
        { { 3, 5 } }, { { 3, 7 } }, { { 4, 5 } }, { { 4, 8 } }, { { 5, 5 } }, { { 4, 8 } }, { { 4, 5 } }, { { 3, 7 } } };
    const std::vector<int> roots { 3, 3, 0, 1 };
    const std::vector<int> rootStrings { 1, 0, 1, 0 };

    for (std::size_t m = 0; m < score.measures.size(); ++m)
    {
        const auto chord = m % 4;
        const auto chorus = (m >= 16 && m < 24) || (m >= 36 && m < 44);
        TrackMeasure leadMeasure;
        TrackMeasure rhythmMeasure;
        TrackMeasure bassMeasure;
        TrackMeasure drumMeasure;
        if (chorus || m < 4)
            for (std::size_t i = 0; i < 8; ++i)
                leadMeasure.voices[0].beats.push_back(beatOf({ 8 }, riff[(i + m) % 8]));
        else
            leadMeasure.voices[0].beats = { beatOf({ 1 }) };
        rhythmMeasure.voices[0].beats = { beatOf({ 4, 1 }, chords[chord]), beatOf({ 8 }, chords[chord]), beatOf({ 2 }, chords[chord]) };
        for (int i = 0; i < 8; ++i)
        {
            bassMeasure.voices[0].beats.push_back(beatOf({ 8 }, { { rootStrings[chord], roots[chord] } }));
            std::vector<StringFret> hits { { 5, chorus ? 51 : 42 } };
            if (i % 4 == 0)
                hits.push_back({ 0, 36 });
            if (i % 4 == 2)
                hits.push_back({ 1, 38 });
            if (i == 0 && m % 8 == 0)
                hits.push_back({ 4, 49 });
            drumMeasure.voices[0].beats.push_back(beatOf({ 8 }, hits));
        }
        lead.measures.push_back(leadMeasure);
        rhythm.measures.push_back(rhythmMeasure);
        seven.measures.push_back(leadMeasure);
        eight.measures.push_back(leadMeasure);
        bass.measures.push_back(bassMeasure);
        drums.measures.push_back(drumMeasure);
    }
    score.tracks = { lead, rhythm, seven, eight, bass, drums };
    return score;
}
} // namespace

// Draws every panel and tool off screen. Set TOANJAM_SNAPSHOT_DIR to keep the pictures.
class ModuleRenderTests final : public juce::UnitTest
{
public:
    ModuleRenderTests() : juce::UnitTest("Module pictures", "modules") {}

    void runTest() override
    {
        document_ = std::make_unique<SongDocument>();
        transport_ = std::make_unique<TransportEngine>();
        document_->openScore(makeBandScore());
        transport_->setSong(document_->song());

        juce::SharedResourcePointer<PanelSettings> settings;
        beginTest("fretboard");
        {
            FretboardPanel panel(*document_, *transport_);
            setCursor(1, 0);
            shoot(panel, "fretboard-chord", { { 1240, 180 }, { 860, 120 }, { 1600, 390 } });
            auto values = settings->values();
            values.scaleType = theory::scaleIndex("Minor pentatonic");
            settings->set(values);
            setCursor(0, 0);
            shoot(panel, "fretboard-scale", { { 1240, 180 }, { 860, 120 }, { 1240, 320 } });
            values.labels = NoteLabels::intervals;
            values.leftHanded = true;
            settings->set(values);
            setCursor(3, 0);
            shoot(panel, "fretboard-eight-left", { { 1240, 180 }, { 860, 120 } });
            values = {};
            settings->set(values);
            setCursor(4, 1);
            shoot(panel, "fretboard-bass", { { 1240, 180 } });
            setCursor(5, 0);
            shoot(panel, "fretboard-drums", { { 1240, 120 } });
        }

        beginTest("piano");
        {
            PianoPanel panel(*document_, *transport_);
            setCursor(1, 2);
            shoot(panel, "piano-chord", { { 1240, 180 }, { 860, 120 }, { 1240, 320 }, { 1900, 180 } });
            auto values = settings->values();
            values.scaleType = theory::scaleIndex("Harmonic minor");
            settings->set(values);
            shoot(panel, "piano-scale", { { 1240, 180 } });
            settings->set({});
            setCursor(5, 0);
            shoot(panel, "piano-drums", { { 1240, 180 }, { 860, 120 }, { 1240, 320 } });
        }

        beginTest("matrix");
        {
            MatrixPanel panel(*document_, *transport_);
            setCursor(1, 2);
            shoot(panel, "matrix-chord", { { 1240, 180 }, { 860, 120 }, { 1240, 390 }, { 1280, 560 } });
            auto values = settings->values();
            values.scaleType = theory::scaleIndex("Natural minor");
            values.entryDuration = { 16 };
            settings->set(values);
            setCursor(0, 17);
            shoot(panel, "matrix-scale", { { 1240, 320 } });
            shoot(panel, "matrix-playing", { { 1240, 320 } }, document_->timeline()[18].startSec + 0.9, true);
            settings->set({});
            setCursor(5, 0);
            shoot(panel, "matrix-drums", { { 1240, 180 }, { 860, 120 } });
            panel.setContinuous(true);
            setCursor(0, 17);
            shoot(panel, "matrix-continuous", { { 1280, 560 }, { 860, 300 } });
            shoot(panel, "matrix-gliding", { { 1280, 560 } }, document_->timeline()[18].startSec + 0.9, true);
            shoot(panel, "matrix-tools", { { 860, 300 } });
            panel.setZoom(0.45f);
            shoot(panel, "matrix-far", { { 1280, 560 } }, document_->timeline()[18].startSec + 0.9, true);
        }

        beginTest("mixer");
        {
            transport_->setChannel(ChannelId::track(1), { 0.7f, -0.6f, false, true });
            transport_->setChannel(ChannelId::track(2), { 0.3f, 0.35f, true, false });
            transport_->setChannel(ChannelId::track(4), { 1.4f, 0.0f, false, false });
            setCursor(1, 0);
            MixerPanel panel(*document_, *transport_);
            shoot(panel, "mixer", { { 1240, 180 }, { 860, 120 }, { 1240, 320 } });
        }

        beginTest("timeline and overview");
        {
            const juce::TemporaryFile recording(".wav");
            writeRecording(recording.getFile());
            document_->edit("Backing", [&](Score& score) { score.backingAudioPath = recording.getFile().getFullPathName().toStdString(); });
            transport_->setLoopRegion(document_->timeline()[6].startSec, document_->timeline()[10].startSec, true);
            setCursor(0, 0);
            TimelinePanel panel(*document_, *transport_);
            panel.setSize(1240, 180);
            panel.update(0.0, false);
            juce::Thread::sleep(700); // the outline is read on a background thread
            shoot(panel, "timeline-all", { { 1240, 180 }, { 860, 120 }, { 1240, 320 } }, 21.0, true);
            panel.axis().setDuration(100.0);
            panel.axis().zoomTo(0.014);
            panel.axis().scrollTo(10.0);
            shoot(panel, "timeline-zoomed", { { 1240, 180 }, { 860, 120 }, { 1240, 390 } }, 16.3, true);
            document_->edit("Pins", [](Score& score) { score.syncPoints = { { 0, 0.0 }, { 6, 12.2 }, { 9, 18.3 } }; });
            panel.setAligning(true);
            shoot(panel, "timeline-align", { { 1240, 180 }, { 860, 120 } }, 16.3, true);

            setCursor(0, 0);
            OverviewBar bar(*document_, *transport_);
            shoot(bar, "overview", { { 1240, 34 }, { 860, 34 }, { 1240, 50 } }, 40.0, true);
        }

        beginTest("tuner");
        {
            setCursor(0, 0);
            TunerComponent tuner(*document_);
            shoot(tuner, "tuner-idle", { { 460, 360 } });
            tuner.show({ 109.1, 0.98, 0.1f }, 0.1);
            tuner.show({ 109.1, 0.98, 0.1f }, 0.1);
            shoot(tuner, "tuner-flat", { { 460, 360 }, { 720, 520 }, { 360, 300 } });
            tuner.show({ 110.05, 0.98, 0.1f }, 0.4);
            for (int i = 0; i < 6; ++i)
                tuner.show({ 110.05, 0.98, 0.1f }, 0.4);
            shoot(tuner, "tuner-in-tune", { { 460, 360 } });
            tuner.setPerString(false);
            for (int i = 0; i < 4; ++i)
                tuner.show({ 188.0, 0.98, 0.1f }, 0.1);
            shoot(tuner, "tuner-chromatic", { { 460, 360 } });
            setCursor(3, 0);
            tuner.setPerString(true);
            for (int i = 0; i < 8; ++i)
                tuner.show({ 46.0, 0.98, 0.1f }, 0.1);
            shoot(tuner, "tuner-eight", { { 460, 360 } });
        }

        beginTest("scale browser");
        {
            setCursor(0, 0);
            ScaleBrowser browser(*document_);
            browser.setScale(4, theory::scaleIndex("Phrygian dominant"));
            shoot(browser, "scales-neck", { { 980, 330 }, { 860, 300 } });
            browser.setPosition(2);
            shoot(browser, "scales-position", { { 980, 330 } });
            save(browser.renderPage(1600), "scales-page");
            setCursor(3, 0);
            browser.setScale(9, theory::scaleIndex("Minor pentatonic"));
            save(browser.renderPage(1600), "scales-page-eight");
        }

        beginTest("chord browser");
        {
            setCursor(0, 0);
            ChordBrowser browser(*document_);
            browser.setChord(5, theory::chordIndex("maj7"));
            shoot(browser, "chords", { { 900, 600 }, { 720, 480 } });
            browser.setShape({ -1, 0, 2, 0, 1, 0 });
            expectEquals(browser.chordName(), juce::String("Am7"));
            shoot(browser, "chords-named", { { 900, 600 } });
            setCursor(3, 0);
            shoot(browser, "chords-eight", { { 900, 600 } });
        }

        beginTest("speed trainer");
        {
            setCursor(0, 0);
            SpeedTrainerPanel trainer(*document_, *transport_);
            shoot(trainer, "trainer-idle", { { 620, 300 }, { 560, 260 } });
            trainer.apply(true);
            transport_->setPlaybackRate(0.75);
            const auto loop = transport_->getLoopRegion();
            shoot(trainer, "trainer-running", { { 620, 300 } }, loop.startSec + 0.6 * (loop.endSec - loop.startSec), true);
            trainer.apply(false);
        }
    }

    // This object outlives JUCE's audio and MIDI services, so the engine must not.
    void shutdown() override
    {
        transport_ = nullptr;
        document_ = nullptr;
    }

private:
    // A click on every beat over a soft chord, long enough to cover the song.
    static void writeRecording(const juce::File& file)
    {
        constexpr auto rate = 22050.0;
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 96.0));
        juce::Random random(3);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto time = i / rate;
            const auto intoBeat = std::fmod(time, 60.0 / 118.0);
            const auto bar = static_cast<int>(time / (240.0 / 118.0));
            const auto loud = (bar >= 16 && bar < 24) || (bar >= 36 && bar < 44) ? 0.9 : 0.5;
            const auto pad = 0.35 * loud * std::sin(time * 1380.0) * std::exp(-intoBeat * 2.0);
            const auto click = 0.6 * loud * (random.nextFloat() * 2.0 - 1.0) * std::exp(-intoBeat * 26.0);
            buffer.setSample(0, i, static_cast<float>(pad + click));
        }
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
        juce::WavAudioFormat wav;
        if (auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(rate).withNumChannels(1).withBitsPerSample(16)))
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
    }

    void setCursor(std::size_t track, int measure, int beat = 0)
    {
        SongDocument::Cursor cursor;
        cursor.track = track;
        cursor.measure = measure;
        cursor.beat = beat;
        document_->setCursor(cursor);
    }

    // Dark at every size, light at the first.
    void shoot(juce::Component& component, const juce::String& fileName, std::initializer_list<juce::Point<int>> sizes,
               double positionSec = 0.0, bool playing = false)
    {
        const auto shootOne = [&](juce::Point<int> size, const juce::String& suffix)
        {
            component.setSize(size.x, size.y);
            if (auto* panel = dynamic_cast<ModulePanel*>(&component))
                panel->update(positionSec, playing);
            save(component.createComponentSnapshot(component.getLocalBounds()), fileName + suffix);
        };
        component.setLookAndFeel(&dark_);
        for (const auto size : sizes)
            shootOne(size, "-" + juce::String(size.x) + "x" + juce::String(size.y));
        component.setLookAndFeel(&light_);
        shootOne(*sizes.begin(), "-light");
        component.setLookAndFeel(nullptr);
    }

    void save(const juce::Image& image, const juce::String& fileName)
    {
        std::set<juce::uint32> colours;
        for (int y = 0; y < image.getHeight(); y += 3)
            for (int x = 0; x < image.getWidth(); x += 7)
                colours.insert(image.getPixelAt(x, y).getARGB());
        expectGreaterThan(static_cast<int>(colours.size()), 5, fileName + " looks blank");

        const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SNAPSHOT_DIR", {});
        if (folder.isEmpty())
            return;
        const auto file = juce::File(folder).getChildFile(fileName + ".png");
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(image, stream);
    }

    Theme dark_ { true };
    Theme light_ { false };
    std::unique_ptr<SongDocument> document_;
    std::unique_ptr<TransportEngine> transport_;
};

static ModuleRenderTests moduleRenderTests;

} // namespace toanjam
