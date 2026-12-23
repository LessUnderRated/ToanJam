#include <JuceHeader.h>

#include <random>

#include "HighwayAudit.h"
#include "HighwayDemoSong.h"
#include "app/Theme.h"
#include "highway/Camera.h"
#include "highway/HighwayCapture.h"
#include "highway/HighwaySettingsPanel.h"
#include "highway/PlayheadClock.h"
#include "highway/PreparedSong.h"
#include "highway/SceneLayout.h"

namespace toanjam
{

using namespace highway;

// Set TOANJAM_SNAPSHOT_DIR to also save a picture of the settings panel.
class HighwayTests final : public juce::UnitTest
{
public:
    HighwayTests() : juce::UnitTest("3D highway", "highway") {}

    void runTest() override
    {
        testPreparedNotes();
        testHandAndLabels();
        testAwkwardSongs();
        testBends();
        testClock();
        testCamera();
        testStillPictures();
        testNumbers();
        testSettings();
    }

private:
    static Note note(double time, double length, int string, int fret, std::uint32_t techniques = 0)
    {
        Note n;
        n.timeSec = time;
        n.durationSec = length;
        n.stringIndex = string;
        n.fret = fret;
        n.techniques = techniques;
        return n;
    }

    static Track guitar(std::vector<Note> notes)
    {
        Track track;
        track.tuningMidi = { 40, 45, 50, 55, 59, 64 };
        track.notes = std::move(notes);
        return track;
    }

    void testPreparedNotes()
    {
        beginTest("a sustain ends where its string is struck again");
        auto track = prepareTrack(guitar({ note(1.0, 5.0, 0, 3), note(2.0, 1.0, 1, 3), note(3.0, 1.0, 0, 5) }));
        expect(track.notes[0].endSec < 3.0 && track.notes[0].endSec > 2.9);
        expectEquals(track.notes[1].endSec, 3.0);

        beginTest("a linked note rings on without a new pick");
        track = prepareTrack(guitar({ note(1.0, 1.0, 0, 3, 0u | Technique::linkNext), note(2.0, 1.0, 0, 5), note(4.0, 1.0, 0, 5) }));
        expectEquals(track.notes[0].endSec, 2.0);
        expect(track.notes[1].continues);
        expect(!track.notes[2].continues);

        beginTest("chords are grouped, named once and lighter when repeated");
        auto source = guitar({});
        source.chordTemplates = { { "A5", { 5, 7, -1, -1, -1, -1 }, {} } };
        for (const auto time : { 1.0, 1.5, 2.0, 9.0 })
            for (const auto& [string, fret] : { std::pair { 0, 5 }, std::pair { 1, 7 } })
            {
                source.notes.push_back(note(time, 0.2, string, fret));
                source.notes.back().chordId = 0;
            }
        track = prepareTrack(source);
        expectEquals(static_cast<int>(track.onsets.size()), 4);
        expect(track.onsets[0].chord && !track.onsets[0].repeat && track.onsets[0].name == "A5");
        expect(track.onsets[1].repeat && track.onsets[2].repeat && track.onsets[1].name.empty());
        expect(!track.onsets[3].repeat, "shown in full again after a pause");

        beginTest("another voicing is drawn in full but does not repeat the name");
        auto voicings = source;
        voicings.chordTemplates.push_back({ "A5", { 5, 7, 7, -1, -1, -1 }, {} });
        voicings.notes = { note(1.0, 0.2, 0, 5), note(1.0, 0.2, 1, 7), note(1.5, 0.2, 0, 5), note(1.5, 0.2, 1, 7), note(1.5, 0.2, 2, 7) };
        for (std::size_t i = 0; i < voicings.notes.size(); ++i)
            voicings.notes[i].chordId = i < 2 ? 0 : 1;
        track = prepareTrack(voicings);
        expect(!track.onsets[1].repeat && track.onsets[0].name == "A5" && track.onsets[1].name.empty());

        beginTest("a chord is held as long as most of its strings; only odd ones out get a trail");
        track = prepareTrack(guitar({ note(1.0, 2.0, 0, 5), note(1.0, 2.0, 1, 7), note(1.0, 0.5, 2, 7),
                                      note(1.0, 2.0, 3, 5, 0u | Technique::bend) }));
        expectEquals(track.onsets[0].holdEndSec, 3.0);
        expect(!track.notes[0].ownTrail && !track.notes[1].ownTrail && track.notes[2].ownTrail && track.notes[3].ownTrail);

        beginTest("a note between two strums ends the repeat");
        source.notes.insert(source.notes.begin() + 2, note(1.25, 0.1, 5, 5));
        track = prepareTrack(source);
        expect(!track.onsets[2].repeat);

        beginTest("windows find every note that still sounds");
        track = prepareTrack(guitar({ note(0.0, 100.0, 0, 3), note(1.0, 0.1, 1, 3), note(50.0, 0.1, 2, 3) }));
        expectEquals(static_cast<int>(track.firstNoteEndingAfter(60.0)), 0);
        expectEquals(static_cast<int>(track.firstNoteEndingAfter(100.0)), 3);
    }

    void testHandAndLabels()
    {
        beginTest("hand positions are guessed when the song has none");
        auto track = prepareTrack(guitar({ note(1.0, 0.2, 0, 5), note(2.0, 0.2, 0, 8), note(3.0, 0.2, 0, 0),
                                           note(4.0, 0.2, 0, 12), note(5.0, 0.2, 0, 14) }));
        expectEquals(static_cast<int>(track.hand.size()), 2);
        expectEquals(track.handAt(0.0).fret, 5);
        expectEquals(track.handAt(3.5).fret, 5);
        expectEquals(track.handAt(4.0).fret, 12);
        expectEquals(track.onsets[2].laneFret, 5);

        beginTest("beats come from the song, or from its tempo when it has none");
        Song song;
        song.tempoMap = { { 0.0, 120.0 }, { 4.0, 60.0 } };
        song.tracks = { guitar({ note(10.0, 1.0, 0, 1) }) };
        auto beats = prepareSong(song, 0)->beats;
        expectWithinAbsoluteError(beats[1].timeSec, 0.5, 1.0e-9);
        expect(beats[4].downbeat && beats[4].measure == 2);
        expectWithinAbsoluteError(beats[9].timeSec, 5.0, 1.0e-9);
        song.beats = { { 0.3, 4, 0 }, { 0.9, 4, 1 } };
        beats = prepareSong(song, 0)->beats;
        expectEquals(static_cast<int>(beats.size()), 2);
        expectEquals(beats[0].measure, 5);
    }

    void testAwkwardSongs()
    {
        beginTest("odd songs prepare without trouble");
        prepareSong({}, 0);
        const auto demo = makeHighwayDemoSong();
        prepareSong(demo, 99);
        const auto infinite = std::numeric_limits<double>::infinity();
        auto track = prepareTrack(guitar({ note(std::nan(""), 1.0, 0, 3), note(1.0, infinite, 0, 3), note(1.0, -5.0, -1, 3),
                                           note(2.0, -1.0, 7, 99), note(3.0, 1.0, 40, 3), note(4.0, 1.0, 2, -7) }));
        expectEquals(static_cast<int>(track.notes.size()), 2);
        expectEquals(track.stringCount, 8);
        expect(track.fretCount >= track.notes[0].fret);

        Track drums;
        drums.percussion = true;
        for (int key = 0; key < 128; ++key)
            drums.notes.push_back(note(key * 0.1, 0.1, key, key));
        track = prepareTrack(drums);
        expectEquals(static_cast<int>(track.notes.size()), 128);
        for (const auto& hit : track.notes)
            expect(hit.stringIndex < track.stringCount && hit.fret >= 0 && hit.fret <= track.fretCount && hit.slot < 8);

        for (const auto strings : { 4, 5, 6, 7, 8 })
        {
            Track any;
            any.role = strings < 6 ? TrackRole::bass : TrackRole::lead;
            any.tuningMidi.assign(static_cast<std::size_t>(strings), 40);
            track = prepareTrack(any);
            expectEquals(track.stringCount, strings);
            std::set<int> colours(track.slots.begin(), track.slots.end());
            expectEquals(static_cast<int>(colours.size()), strings, "every string has its own colour");
        }
    }

    void testBends()
    {
        beginTest("bends follow their curve and slides end on their target");
        auto bent = note(1.0, 2.0, 2, 7, 0u | Technique::bend);
        bent.bends = { { 1.5, 2.0f }, { 2.0, 2.0f }, { 2.5, 0.0f } };
        auto slid = note(5.0, 1.0, 2, 5, 0u | Technique::slide);
        slid.slideTo = 9;
        const auto track = prepareTrack(guitar({ bent, slid, note(8.0, 1.0, 2, 7, 0u | Technique::bend) }));
        const auto& a = track.notes[0];
        expectEquals(a.maxBend, 2.0f);
        expectEquals(track.bendAt(a, 1.0), 0.0f);
        expectWithinAbsoluteError(track.bendAt(a, 1.25), 1.0f, 0.01f);
        expectEquals(track.bendAt(a, 1.8), 2.0f);
        expectEquals(track.bendAt(a, 2.9), 0.0f);
        expectEquals(track.fretAt(track.notes[1], 5.0), 5.0f);
        expectEquals(track.fretAt(track.notes[1], 6.0), 9.0f);
        expect(track.bendAt(track.notes[2], 8.9) > 0.0f, "a bend of unknown size is still drawn");

        beginTest("the marks of a bend sit where it arrives and where it is let go");
        expectEquals(a.bendMarkCount, 2);
        const auto* marks = track.bendMarks.data() + a.firstBendMark;
        expect(marks[0].timeSec == 1.5 && marks[0].step == 2.0f && !marks[0].release);
        expect(marks[1].timeSec == 2.5 && marks[1].step == 2.0f && marks[1].release);

        beginTest("thin strings are pushed towards the thick ones and thick ones pulled the other way");
        for (const auto strings : { 4, 5, 6, 7, 8 })
            for (const auto flipped : { false, true })
                for (const auto leftHanded : { false, true })
                {
                    Song song;
                    song.tracks.resize(1);
                    song.tracks[0].role = strings < 6 ? TrackRole::bass : TrackRole::lead;
                    song.tracks[0].tuningMidi.assign(static_cast<std::size_t>(strings), 40);
                    HighwaySettings settings;
                    settings.lowStringAtBottom = flipped;
                    settings.leftHanded = leftHanded;
                    const auto prepared = prepareSong(song, 0);
                    const auto thickIsAbove = !flipped;
                    expect((bendPush(*prepared, settings, strings - 1) > 0.0f) == thickIsAbove);
                    expect((bendPush(*prepared, settings, 0) > 0.0f) != thickIsAbove);
                }
    }

    void testClock()
    {
        beginTest("the playhead moves evenly and stays with the audio");
        std::mt19937 random(7);
        std::uniform_real_distribution<double> jitter(-0.002, 0.002);
        for (const auto rate : { 0.5, 1.0, 1.5 })
            for (const auto frameSec : { 1.0 / 60.0, 1.0 / 144.0 })
            {
                PlayheadClock clock;
                constexpr double kBlock = 480.0 / 48000.0;
                auto reading = 0.0;
                auto nextTimer = 0.0;
                auto previous = clock.advance(0.0, 0.0, true, rate);
                auto worstStep = 0.0;
                auto worstError = 0.0;
                for (auto now = frameSec; now < 120.0; now += frameSec)
                {
                    while (nextTimer <= now) // a 60 Hz timer that reads the start of the current audio block
                    {
                        reading = std::floor(nextTimer / kBlock) * kBlock * rate;
                        nextTimer += 1.0 / 60.0 + jitter(random);
                    }
                    const auto shown = clock.advance(now, reading, true, rate);
                    if (now > 1.0)
                    {
                        worstStep = std::max(worstStep, std::abs(shown - previous - frameSec * rate));
                        worstError = std::max(worstError, std::abs(shown - now * rate));
                    }
                    previous = shown;
                }
                expect(worstStep < 0.0016 * rate, "uneven by " + juce::String(worstStep * 1000.0, 2) + " ms");
                expect(worstError < 0.030 * rate, "off by " + juce::String(worstError * 1000.0, 1) + " ms");
            }

        beginTest("seeking is immediate, pausing exact, and a stalled transport is not outrun");
        PlayheadClock clock;
        auto now = 0.0;
        for (int i = 0; i < 60; ++i, now += 0.016)
            clock.advance(now, now, true, 1.0);
        expectEquals(clock.advance(now, 90.0, true, 1.0), 90.0);
        for (int i = 0; i < 60; ++i, now += 0.016)
            clock.advance(now, 90.0, true, 1.0);
        expect(clock.advance(now, 90.0, true, 1.0) <= 90.11);
        expectEquals(clock.advance(now, 12.5, false, 1.0), 12.5);
    }

    void testCamera()
    {
        beginTest("a following camera moves the same at any frame rate and never overshoots");
        const auto runFor = [](double step, double total)
        {
            CameraRig rig;
            rig.jumpTo({ 0.0f, 1.0f });
            CameraView view;
            for (auto t = 0.0; t < total - 1.0e-9; t += step)
                view = rig.follow({ 10.0f, 1.0f }, step);
            return view.centreX;
        };
        expectWithinAbsoluteError(runFor(1.0 / 30.0, 0.5), runFor(1.0 / 240.0, 0.5), 0.01f);
        expect(runFor(1.0 / 60.0, 5.0) <= 10.0f);
        expectWithinAbsoluteError(runFor(1.0 / 60.0, 5.0), 10.0f, 0.01f);

        const auto demo = makeHighwayDemoSong();
        for (const auto look : { HighwayLook::stage, HighwayLook::lane })
            for (const auto height : { HighwayCameraHeight::low, HighwayCameraHeight::high })
                for (std::size_t index = 0; index < demo.tracks.size(); ++index)
                {
                    HighwaySettings settings;
                    settings.look = look;
                    settings.cameraHeight = height;
                    settings.leftHanded = index % 2 == 1;
                    const auto track = prepareTrack(demo.tracks[index]);
                    const SceneLayout layout(track.stringCount, track.fretCount, settings);
                    for (const auto size : { juce::Point<int>(860, 400), juce::Point<int>(1280, 500), juce::Point<int>(2200, 900),
                                             juce::Point<int>(600, 700) })
                    {
                        beginTest("still camera, look " + juce::String(static_cast<int>(look)) + ", height "
                                  + juce::String(static_cast<int>(height)) + ", track " + juce::String(index) + ", " + size.toString());
                        checkStill(track, layout, settings, size);
                    }
                }
    }

    void checkStill(const PreparedTrack& track, const SceneLayout& layout, const HighwaySettings& settings, juce::Point<int> size)
    {
        const auto aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
        const auto first = viewAt(track, layout, settings, 0.0, aspect);
        for (auto t = 0.0; t < 50.0; t += 0.37)
        {
            const auto view = viewAt(track, layout, settings, t, aspect);
            expect(view.centreX == first.centreX && view.distance == first.distance);
        }

        const Camera camera(first, poseFor(settings), aspect, static_cast<float>(size.y));
        const auto inside = [&](Vec3 point)
        {
            const auto p = camera.project(point);
            expect(std::abs(p.x) <= 1.0f && std::abs(p.y) <= 1.0f, "at " + juce::String(p.x) + ", " + juce::String(p.y));
        };
        for (const auto& played : track.notes)
            for (const auto fret : { played.fret, played.slideTo })
                if (fret > 0)
                    for (const auto side : { -0.5f, 0.5f })
                        for (const auto z : { 0.0f, SceneLayout::kLength * 0.9f }) // beyond that they have not appeared yet
                            inside({ layout.fretX(static_cast<float>(fret)) + side * layout.cellWidth(fret),
                                     layout.stringY(played.stringIndex) + 0.2f, z });
        inside({ camera.eye().x, 0.05f, -0.12f }); // the row of fret numbers
    }

    void testStillPictures()
    {
        HighwayCapture capture;
        if (!capture.isReady())
        {
            logMessage("No OpenGL here, pictures not checked");
            return;
        }

        const auto demo = makeHighwayDemoSong();
        beginTest("every track draws in both looks");
        for (const auto look : { HighwayLook::stage, HighwayLook::lane })
            for (std::size_t track = 0; track <= demo.tracks.size(); ++track)
            {
                HighwaySettings settings;
                settings.look = look;
                settings.ghostNotes = true;
                capture.setSong(demo, track);
                for (auto time = -1.0; time < 48.0; time += 1.7)
                    expect(capture.render({ time, { 5.0, 9.0, true }, 3 }, 320, 180, settings).isValid());
            }

        beginTest("a still picture does not move by a single pixel across big jumps of the hand");
        Song jumps;
        jumps.tempoMap = { { 0.0, 120.0 } };
        jumps.tracks = { guitar({ note(2.0, 0.2, 0, 1), note(20.0, 0.2, 5, 22), note(40.0, 0.2, 0, 1), note(60.0, 0.2, 5, 22) }) };
        capture.setSong(jumps, 0);
        HighwaySettings lane; // the look without twinkling stars
        lane.look = HighwayLook::lane;
        const auto low = capture.render({ 10.05 }, 1280, 500, lane);
        const auto high = capture.render({ 30.05 }, 1280, 500, lane);
        const auto lowAgain = capture.render({ 50.05 }, 1280, 500, lane);
        // Only the measure numbers beside the far end of the board differ.
        expectEquals(differences(low, lowAgain, { 90, 250, 1190, 250 }), 0, "same hand position, same picture");
        expect(differences(low, high, { 0, 280, 75, 170 }) == 0, "the strings behind the nut stay put wherever the hand is");
        expect(differences(low, high, low.getBounds()) > 1000, "the lit frets do move");
    }

    // Pixels that differ by more than rounding.
    static int differences(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area)
    {
        constexpr int kRounding = 2; // of 255
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto p = a.getPixelAt(x, y);
                const auto q = b.getPixelAt(x, y);
                count += std::max({ std::abs(p.getRed() - q.getRed()), std::abs(p.getGreen() - q.getGreen()),
                                    std::abs(p.getBlue() - q.getBlue()) }) > kRounding ? 1 : 0;
            }
        return count;
    }

    // Contrast ratio as WCAG defines it.
    static double contrastIn(const juce::Image& image, juce::Rectangle<int> area)
    {
        const auto linear = [](float c) { return c <= 0.04045f ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
        auto darkest = 1.0, lightest = 0.0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto c = image.getPixelAt(x, y);
                const auto light = 0.2126 * linear(c.getFloatRed()) + 0.7152 * linear(c.getFloatGreen())
                                 + 0.0722 * linear(c.getFloatBlue());
                darkest = std::min(darkest, light);
                lightest = std::max(lightest, light);
            }
        return (lightest + 0.05) / (darkest + 0.05);
    }

    void testNumbers()
    {
        const auto dense = prepareSong(makeDenseHighwaySong(), 0);
        const auto demo = prepareSong(makeHighwayDemoSong(), 0);
        for (const auto look : { HighwayLook::stage, HighwayLook::lane })
            for (const auto height : { HighwayCameraHeight::low, HighwayCameraHeight::high })
                for (const auto size : { juce::Point<int>(860, 400), juce::Point<int>(1280, 500), juce::Point<int>(1900, 800) })
                {
                    beginTest("nothing touches a number, look " + juce::String(static_cast<int>(look)) + ", height "
                              + juce::String(static_cast<int>(height)) + ", " + size.toString());
                    HighwaySettings settings;
                    settings.look = look;
                    settings.cameraHeight = height;
                    for (const auto* song : { dense.get(), demo.get() })
                    {
                        const auto from = song == demo.get() ? 2.0 : 30.0;
                        const auto audit = auditHighway(*song, settings, size.x, size.y, from, from + 42.0, 0.1);
                        expect(audit.numbers > 1000);
                        expectEquals(audit.touched, 0);
                        expectEquals(audit.nextHidden, 0);
                        logMessage(juce::String(audit.percentShown()) + "% of the notes within 2 s show their number, the next at least "
                                   + juce::String(audit.smallestNextPx, 1) + " px tall");
                    }
                }

        beginTest("Lane stays readable on a track from the nut to fret 17");
        Song wide;
        wide.tracks = { guitar({ note(1.0, 0.1, 0, 0), note(2.0, 0.1, 5, 17), note(3.0, 0.1, 2, 9) }) };
        const auto wideSong = prepareSong(wide, 0);
        HighwaySettings lane;
        lane.look = HighwayLook::lane;
        for (const auto& [size, least] : { std::pair { juce::Point<int>(860, 400), 9 }, std::pair { juce::Point<int>(1280, 500), 14 },
                                           std::pair { juce::Point<int>(1900, 800), 21 } })
        {
            const auto areas = numberAreas(*wideSong, lane, size.x, size.y, 2.98);
            expect(!areas.empty() && areas.front().getHeight() >= least, "digits as they are played");
            const auto early = numberAreas(*wideSong, lane, size.x, size.y, 2.0);
            logMessage("Lane at " + size.toString() + ": digits " + juce::String(areas.front().getHeight()) + " px tall when played, "
                       + juce::String(early.front().getHeight()) + " px one second before");
        }

        HighwayCapture capture;
        if (!capture.isReady())
            return;
        beginTest("numbers stand out on every string colour, and nothing shines through them");
        for (const std::size_t track : { 0, 2, 4 })
            for (const auto look : { HighwayLook::stage, HighwayLook::lane })
                for (const auto colourBlind : { false, true })
                {
                    HighwaySettings settings;
                    settings.look = look;
                    settings.colourBlindPalette = colourBlind;
                    settings.revealSeconds = 4.0f;
                    settings.gridBrightness = settings.stringBrightness = 0.0f;
                    auto bright = settings;
                    bright.gridBrightness = bright.stringBrightness = 2.0f;
                    bright.glow = HighwayGlow::soft;

                    const auto source = makeHighwayDemoSong();
                    const auto prepared = prepareSong(source, track);
                    capture.setSong(source, track);
                    int checked = 0;
                    for (auto time = 4.02; time < 40.0; time += 1.43)
                    {
                        const auto dark = capture.render({ time }, 1900, 800, settings);
                        const auto lit = capture.render({ time }, 1900, 800, bright);
                        for (const auto area : numberAreas(*prepared, settings, 1900, 800, time))
                        {
                            if (area.getHeight() < 11)
                                continue; // the strokes are thinner than a pixel
                            ++checked;
                            const auto where = "track " + juce::String(track) + ", look " + juce::String(static_cast<int>(look))
                                             + (colourBlind ? ", colour-blind" : "") + ", " + juce::String(time) + " s, "
                                             + area.toString();
                            expect(contrastIn(lit, area) >= 4.5, "contrast " + juce::String(contrastIn(lit, area), 2) + ", " + where);
                            expectEquals(differences(dark, lit, area), 0, where);
                        }
                    }
                    expect(checked > 50);
                }
    }

    void testSettings()
    {
        beginTest("settings survive being saved, and bad ones are repaired");
        HighwaySettings settings;
        settings.look = HighwayLook::lane;
        settings.camera = HighwayCamera::followHand;
        settings.leftHanded = true;
        settings.visibleSeconds = 2.5f;
        settings.cameraHeight = HighwayCameraHeight::high;
        settings.glow = HighwayGlow::soft;
        const auto xml = settings.toValueTree().toXmlString();
        expect(HighwaySettings::fromValueTree(juce::ValueTree::fromXml(xml)) == settings);
        expect(HighwaySettings::fromValueTree({}) == HighwaySettings {});
        juce::ValueTree bad("Highway");
        bad.setProperty("visibleSeconds", 1.0e9, nullptr);
        bad.setProperty("look", 77, nullptr);
        bad.setProperty("gridBrightness", "nan", nullptr);
        const auto repaired = HighwaySettings::fromValueTree(bad);
        expectEquals(repaired.visibleSeconds, HighwaySettings::kMaxSeconds);
        expect(repaired.look == HighwayLook::lane);

        beginTest("the panel shows and reports changes");
        Theme theme;
        HighwaySettingsPanel panel(settings);
        panel.setLookAndFeel(&theme);
        int calls = 0;
        panel.onChange = [&](const HighwaySettings& changed)
        {
            ++calls;
            settings = changed;
        };
        const auto click = [&](const juce::String& text)
        {
            const std::function<juce::Button*(juce::Component&)> find = [&](juce::Component& parent) -> juce::Button*
            {
                for (auto* child : parent.getChildren())
                {
                    if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText() == text)
                        return button;
                    if (auto* found = find(*child))
                        return found;
                }
                return nullptr;
            };
            auto* button = find(panel);
            expect(button != nullptr, text);
            if (button != nullptr)
                button->onClick();
        };
        click("Stage");
        expect(settings.look == HighwayLook::stage && calls == 1);
        click("Reset to defaults");
        expect(settings == HighwaySettings {} && calls == 2);
        panel.setSettings(settings);
        expectEquals(calls, 2);
        if (const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SNAPSHOT_DIR", {}); folder.isNotEmpty())
        {
            const auto file = juce::File(folder).getChildFile("highway-settings.png");
            file.deleteFile();
            juce::FileOutputStream stream(file);
            juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds(), true, 2.0f), stream);
        }
        panel.setLookAndFeel(nullptr);
    }
};

static HighwayTests highwayTests;

} // namespace toanjam
