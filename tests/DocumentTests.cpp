#include <JuceHeader.h>

#include "song/FixtureSong.h"
#include "song/SongDocument.h"

namespace toanjam
{

class DocumentTests final : public juce::UnitTest
{
public:
    DocumentTests() : juce::UnitTest("SongDocument", "document") {}

    void runTest() override
    {
        beginTest("durations");
        expectEquals(Duration { 4 }.ticks(), 960);
        expectEquals(Duration { 4, 1 }.ticks(), 1440);
        expectEquals(Duration { 4, 2 }.ticks(), 1680);
        expectEquals(Duration { 8, 0, 3, 2 }.ticks(), 320);

        beginTest("undo and redo restore content and names");
        SongDocument document;
        document.edit("Rename", [](Score& s) { s.title = "A"; });
        document.edit("Retitle", [](Score& s) { s.title = "B"; });
        expect(document.isModified());
        expectEquals(document.undoName(), juce::String("Retitle"));
        expect(document.undo());
        expectEquals(juce::String(document.score()->title), juce::String("A"));
        expectEquals(document.undoName(), juce::String("Rename"));
        expectEquals(document.redoName(), juce::String("Retitle"));
        expect(document.redo());
        expectEquals(juce::String(document.score()->title), juce::String("B"));

        beginTest("merged edits undo together");
        document.openScore(makeEmptyScore());
        for (int i = 0; i < 5; ++i)
            document.edit("Volume", [i](Score& s) { s.tracks[0].volume = 0.1f * static_cast<float>(i); }, "volume");
        expect(document.undo());
        expect(!document.undo());
        expectEquals(document.score()->tracks[0].volume, 1.0f);
        expect(!document.isModified());

        beginTest("positions map both ways through the timeline");
        const auto compiled = compileScore(makeEmptyScore(3)); // 120 bpm, 2 s per measure
        const auto score = makeEmptyScore(3);
        const auto position = scorePositionAt(score, compiled.timeline, 3.0);
        expectEquals(position.measureIndex, 1);
        expectEquals(position.tick, 1920);
        expectWithinAbsoluteError(timeAtScorePosition(score, compiled.timeline, position), 3.0, 1.0e-6);

        beginTest("opening a timed song keeps its own timing");
        document.openSong(makeFixtureSong());
        expectEquals(static_cast<int>(document.score()->measures.size()),
                     static_cast<int>(document.timeline().size()));
        expectWithinAbsoluteError(document.timeline()[1].startSec, 4.0 * 60.0 / 122.0, 1.0e-6);
    }
};

static DocumentTests documentTests;

} // namespace toanjam
