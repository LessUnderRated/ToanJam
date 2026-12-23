#include <JuceHeader.h>

#include "ingest/CdlcLoader.h"
#include "modules/OverviewBar.h"
#include "sheet/SheetComponent.h"

namespace toanjam
{

// TOANJAM_SNAPSHOT_DIR saves pictures. With TOANJAM_SHEET_SONG they are of that song.
class SheetTests final : public juce::UnitTest
{
public:
    SheetTests() : juce::UnitTest("Tabs and chords", "sheet") {}

    void runTest() override
    {
        testChoice();
        testStrums();
        testPage();
        testAccent();
    }

private:
    static Beat strum(std::vector<int> frets, int denominator = 8)
    {
        Beat beat;
        beat.duration.denominator = denominator;
        for (std::size_t s = 0; s < frets.size(); ++s)
            if (frets[s] >= 0)
            {
                ScoreNote note;
                note.stringIndex = static_cast<int>(s);
                note.fret = frets[s];
                beat.notes.push_back(note);
            }
        return beat;
    }
    static Beat single(int fret, int denominator = 8) { return strum({ -1, -1, -1, -1, fret, -1 }, denominator); }

    static std::vector<Beat> repeated(const Beat& beat, int count) { return std::vector<Beat>(static_cast<std::size_t>(count), beat); }

    static Score scoreOf(const std::vector<std::vector<Beat>>& bars, TrackRole role = TrackRole::lead)
    {
        auto score = makeEmptyScore(static_cast<int>(bars.size()));
        score.tracks[0].role = role;
        for (std::size_t i = 0; i < bars.size(); ++i)
            score.tracks[0].measures[i].voices[0].beats = bars[i];
        return score;
    }

    static inline const std::vector<int> kE { 0, 2, 2, 1, 0, 0 }, kA { -1, 0, 2, 2, 2, 0 }, kG5 { 3, 5, -1, -1, -1, -1 };

    void testChoice()
    {
        const auto chords = repeated(strum(kE), 8), melody = repeated(single(5), 8);

        beginTest("strumming becomes a chart, melodies stay tab");
        const auto score = scoreOf({ chords, chords, melody, melody, chords, chords });
        const auto sheet = makePlaySheet(score, 0);
        expectEquals(static_cast<int>(sheet.parts.size()), 3);
        if (sheet.parts.size() == 3)
        {
            expect(sheet.parts[0].strummed && !sheet.parts[1].strummed && sheet.parts[2].strummed);
            expect(sheet.parts[1].first == 2 && sheet.parts[1].last == 3);
        }

        beginTest("silence goes with the music around it, one lone chord bar with the riff");
        const auto rest = std::vector<Beat> { {} };
        expectEquals(static_cast<int>(makePlaySheet(scoreOf({ rest, chords, rest, chords }), 0).parts.size()), 1);
        const auto riff = makePlaySheet(scoreOf({ melody, chords, melody }), 0);
        expect(riff.parts.size() == 1 && !riff.parts[0].strummed);

        beginTest("a solo is tab unless it is all chords");
        auto mostly = repeated(strum(kE), 6);
        mostly.push_back(single(5));
        mostly.push_back(single(7));
        auto solo = scoreOf({ mostly, mostly });
        expect(makePlaySheet(solo, 0).parts[0].strummed);
        solo.measures[0].label = "Guitar solo";
        expect(!makePlaySheet(solo, 0).parts[0].strummed);

        beginTest("the choice can be made by hand, and bass is tab");
        expect(!makePlaySheet(score, 0, SheetMode::tab).parts[0].strummed);
        expect(makePlaySheet(score, 0, SheetMode::chords).parts.size() == 1);
        expect(!makePlaySheet(scoreOf({ chords }, TrackRole::bass), 0).parts[0].strummed);

        beginTest("sections of a chart have their own heading and chords");
        auto sections = scoreOf({ chords, repeated(strum(kA), 8) });
        sections.measures[1].label = "Chorus";
        const auto two = makePlaySheet(sections, 0);
        expect(two.parts.size() == 2 && two.parts[1].label == "Chorus" && two.parts[1].chords.size() == 1);

        beginTest("odd scores do no harm");
        expect(makePlaySheet(makeEmptyScore(2), 0).parts.size() == 1);
        expect(makePlaySheet(makeEmptyScore(2), 7).parts.empty());
    }

    void testStrums()
    {
        beginTest("chords are named, also when only some strings are caught");
        auto partial = strum({ -1, -1, 2, 1, 0, -1 });
        const auto sheet = makePlaySheet(scoreOf({ { strum(kE), partial, strum(kA), strum(kG5), strum(kG5, 2) } }), 0, SheetMode::chords);
        const auto& strums = sheet.parts[0].bars[0].strums;
        const auto nameOf = [&](std::size_t i) { return juce::String(sheet.chords[static_cast<std::size_t>(strums[i].chord)].name); };
        expectEquals(static_cast<int>(strums.size()), 5);
        expectEquals(nameOf(0), juce::String("E"));
        expectEquals(strums[1].chord, strums[0].chord);
        expectEquals(nameOf(2), juce::String("A"));
        expectEquals(nameOf(3), juce::String("G5"));

        beginTest("the hand goes down on the beat and up in between");
        const auto directions = [](const Score& score)
        {
            juce::String text;
            const auto drawn = makePlaySheet(score, 0, SheetMode::chords);
            for (const auto& stroke : drawn.parts[0].bars[0].strums)
                text << (stroke.up ? "u" : "d");
            return text;
        };
        expectEquals(directions(scoreOf({ repeated(strum(kE), 8) })), juce::String("dudududu"));
        expectEquals(directions(scoreOf({ repeated(strum(kE, 4), 4) })), juce::String("dddd"));
        expectEquals(directions(scoreOf({ { strum(kE, 4), strum(kE), strum(kE), Beat {}, strum(kE, 4) } })), juce::String("ddud"));
        expectEquals(directions(scoreOf({ repeated(strum(kE, 16), 4) })), juce::String("dudu"));

        beginTest("a shuffle goes down and up, a full triplet down, up, down");
        auto third = strum(kE);
        third.duration = { 8, 0, 3, 2 };
        auto slow = strum(kE, 4);
        slow.duration = { 4, 0, 3, 2 };
        expectEquals(directions(scoreOf({ { slow, third, slow, third } })), juce::String("dudu"));
        expectEquals(directions(scoreOf({ { third, third, third, slow, third } })), juce::String("duddu"));

        beginTest("strokes written in the tab win");
        auto written = repeated(strum(kE), 2);
        written[0].stroke = Stroke::up;
        written[1].stroke = Stroke::pickDown;
        expectEquals(directions(scoreOf({ written })), juce::String("ud"));
    }

    void testPage()
    {
        beginTest("the page lays out at any size, follows, and tells what it shows");
        Theme theme;
        SongDocument document;
        TransportEngine transport(TransportEngine::Output::manual);
        const auto path = juce::SystemStats::getEnvironmentVariable("TOANJAM_SHEET_SONG", {});
        if (path.isNotEmpty())
        {
            document.openSong(ingest::loadImportedSong(juce::File(path)).song);
            document.setActiveTrackIndex(static_cast<std::size_t>(juce::SystemStats::getEnvironmentVariable("TOANJAM_SHEET_TRACK", "0").getIntValue()));
        }
        else
        {
            std::vector<std::vector<Beat>> bars;
            for (int i = 0; i < 40; ++i)
                bars.push_back(i / 8 % 2 == 0 ? repeated(strum(i % 2 == 0 ? kE : kA), 8) : repeated(single(i % 12), 8));
            document.openScore(scoreOf(bars));
        }
        transport.setSong(document.song());

        SheetComponent page(document, transport);
        page.setLookAndFeel(&theme);
        page.setVisible(true);
        for (const auto size : { juce::Point<int>(300, 120), juce::Point<int>(860, 300), juce::Point<int>(1280, 700) })
        {
            page.setSize(size.x, size.y);
            page.updateFrame(1.0);
            snapshot(page, "sheet-top-" + juce::String(size.x));
        }
        const auto top = page.visibleMusic();
        expect(top.has_value() && top->from.measureIndex == 0);

        const auto seek = [&](double share)
        {
            transport.seek(transport.getDurationSec() * share);
            juce::AudioBuffer<float> block(2, 512);
            transport.render(block);
            for (int frame = 0; frame < 200; ++frame)
                page.updateFrame(2.0 + share * 10.0 + frame * 0.05);
        };
        seek(0.3);
        snapshot(page, "sheet-30");
        seek(0.7);
        snapshot(page, "sheet-70");
        const auto later = page.visibleMusic();
        const auto now = scorePositionAt(*document.score(), document.timeline(), transport.getPositionSec()).measureIndex;
        expect(later.has_value() && later->from.measureIndex > 0, "the page did not move along");
        expect(later.has_value() && later->from.measureIndex <= now && later->to.measureIndex >= now, "what plays is not in sight");
        if (later)
            expect(timesOf(document, *later, transport.getPositionSec()).contains(transport.getPositionSec()));

        OverviewBar overview(document, transport);
        overview.setLookAndFeel(&theme);
        overview.setSize(1280, OverviewBar::kHeight);
        overview.update(transport.getPositionSec(), false);
        if (later)
            overview.setPageRange(timesOf(document, *later, transport.getPositionSec()));
        snapshot(overview, "sheet-overview");
        overview.setLookAndFeel(nullptr);

        for (const auto mode : { SheetMode::tab, SheetMode::chords, SheetMode::automatic })
        {
            page.setMode(mode);
            page.updateFrame(100.0);
            snapshot(page, "sheet-mode-" + juce::String(static_cast<int>(mode)));
        }
        theme.setDark(false);
        page.sendLookAndFeelChange();
        snapshot(page, "sheet-light");
        page.setLookAndFeel(nullptr);
    }

    void testAccent()
    {
        beginTest("the yellow and the orange can be changed; tracks with a colour of their own keep it");
        Theme tinted;
        tinted.setHighlight(juce::Colours::pink);
        tinted.setMute(juce::Colours::navy);
        tinted.setDark(false);
        expect(tinted.palette().ofTrack(0xfffdd31b) == juce::Colours::pink);
        expect(tinted.palette().ofTrack(0xff123456) == juce::Colour(0xff123456));
        expect(tinted.palette().mute == juce::Colours::navy && Palette::inkOn(juce::Colours::navy) == juce::Colours::white);

        beginTest("any accent stays readable in both themes");
        for (const auto dark : { true, false })
            for (const auto colour : { 0xff1fcfa8, 0xffe5c84b, 0xffe5873d, 0xff000000, 0xffffffff, 0xff1010a0 })
            {
                Theme theme(dark);
                theme.setAccent(juce::Colour(static_cast<juce::uint32>(colour)));
                const auto& palette = theme.palette();
                const auto light = [](juce::Colour c)
                {
                    const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
                    return 0.2126f * linear(c.getFloatRed()) + 0.7152f * linear(c.getFloatGreen()) + 0.0722f * linear(c.getFloatBlue()) + 0.05f;
                };
                const auto contrast = [&](juce::Colour a, juce::Colour b) { return juce::jmax(light(a), light(b)) / juce::jmin(light(a), light(b)); };
                expect(contrast(palette.accent, palette.background) >= 4.4f, palette.accent.toString());
                expect(contrast(palette.accent, palette.onAccent) >= 4.4f, palette.accent.toString());
            }
    }

    static void snapshot(juce::Component& component, const juce::String& name)
    {
        const auto image = component.createComponentSnapshot(component.getLocalBounds());
        const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SNAPSHOT_DIR", {});
        if (folder.isEmpty())
            return;
        const auto file = juce::File(folder).getChildFile(name + ".png");
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(image, stream);
    }
};

static SheetTests sheetTests;

} // namespace toanjam
