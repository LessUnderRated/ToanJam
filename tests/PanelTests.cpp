#include <JuceHeader.h>

#include <cmath>

#include "modules/AudioSync.h"
#include "modules/FretboardPanel.h"
#include "modules/LevelMeter.h"
#include "modules/MatrixPanel.h"
#include "modules/MixerPanel.h"
#include "modules/OverviewBar.h"
#include "modules/PianoPanel.h"
#include "modules/TimelinePanel.h"
#include "tools/ChordBrowser.h"
#include "tools/ScaleBrowser.h"
#include "tools/SpeedTrainerPanel.h"
#include "tools/TunerComponent.h"

namespace toanjam
{

namespace
{
template <typename Type>
Type* findChild(juce::Component& parent, const std::function<bool(Type&)>& matches = {})
{
    for (auto* child : parent.getChildren())
    {
        if (auto* found = dynamic_cast<Type*>(child); found != nullptr && (!matches || matches(*found)))
            return found;
        if (auto* found = findChild<Type>(*child, matches))
            return found;
    }
    return nullptr;
}

// Plays the mouse without touching the real one.
class Hand
{
public:
    explicit Hand(juce::Component& component) : component_(component) {}

    void press(juce::Point<float> at, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
    {
        down_ = at;
        mods_ = mods;
        dragged_ = false;
        component_.mouseDown(event(at));
    }
    void dragTo(juce::Point<float> at)
    {
        // Through a point on the way, as a real pointer would go.
        dragged_ = true;
        component_.mouseDrag(event(down_ + (at - down_) * 0.5f));
        component_.mouseDrag(event(at));
        last_ = at;
    }
    juce::MouseEvent at(juce::Point<float> position, juce::ModifierKeys mods)
    {
        mods_ = mods;
        return event(position);
    }
    void release() { component_.mouseUp(event(dragged_ ? last_ : down_)); }
    void click(juce::Point<float> at, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
    {
        press(at, mods);
        release();
    }
    void drag(juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
    {
        press(from, mods);
        dragTo(to);
        release();
    }
    void doubleClick(juce::Point<float> at)
    {
        click(at);
        component_.mouseDoubleClick(event(at));
    }

private:
    juce::MouseEvent event(juce::Point<float> at) const
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, mods_, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 &component_, &component_, now, down_, now, 1, dragged_ };
    }

    juce::Component& component_;
    juce::ModifierKeys mods_;
    juce::Point<float> down_;
    juce::Point<float> last_;
    bool dragged_ = false;
};
} // namespace

class PanelTests final : public juce::UnitTest
{
public:
    PanelTests() : juce::UnitTest("Panels", "modules") {}

    void runTest() override
    {
        testTimeAxis();
        testAudioSync();
        testMeterAndFader();
        testTunerReading();
        testTrainerRates();
        testVisibility();
        testFretboardAndPiano();
        testMatrix();
        testTimelineAndOverview();
        testMixer();
        testChordBrowser();
    }

private:
    const Voice& voice(const SongDocument& document, int measure = 0) const
    {
        return document.score()->tracks[document.activeTrackIndex()].measures[static_cast<std::size_t>(measure)].voices[0];
    }

    std::vector<int> pitchesAt(const SongDocument& document, int beat) const
    {
        std::vector<int> pitches;
        const auto& track = document.score()->tracks[document.activeTrackIndex()];
        for (const auto& note : voice(document).beats[static_cast<std::size_t>(beat)].notes)
            pitches.push_back(soundingPitch(track, { note.stringIndex, note.fret }));
        return pitches;
    }

    void testTimeAxis()
    {
        beginTest("time and pixels map both ways at any zoom");
        TimeAxis axis;
        axis.setWidth(1000.0f);
        axis.setDuration(200.0);
        axis.showAll();
        expect(axis.showsAll());
        expectWithinAbsoluteError(axis.xAt(100.0), 500.0f, 0.01f);
        auto random = getRandom();
        for (int i = 0; i < 500; ++i)
        {
            const auto x = random.nextFloat() * 1000.0f;
            const auto before = axis.timeAt(x);
            axis.zoomAround(x, 0.5 + random.nextDouble() * 1.8);
            expect(axis.start() >= 0.0 && axis.end() <= 200.0 + 1.0e-6);
            // The point under the mouse stays, unless the edge of the song pushes back.
            if (axis.start() > 0.0 && axis.end() < 200.0 - 1.0e-6)
                expectWithinAbsoluteError(axis.timeAt(x), before, 1.0e-6);
            const auto time = axis.start() + random.nextDouble() * (axis.end() - axis.start());
            expectWithinAbsoluteError(axis.timeAt(axis.xAt(time)), time, 1.0e-3);
        }

        beginTest("the view turns the page and keeps showing all when resized");
        axis.zoomTo(0.01); // ten seconds
        axis.scrollTo(50.0);
        expect(!axis.reveal(55.0));
        expect(axis.reveal(60.5));
        expect(axis.start() < 60.5 && axis.end() > 60.5);
        axis.showAll();
        axis.setWidth(400.0f);
        expect(axis.showsAll());
        axis.zoomTo(0.0);
        expectWithinAbsoluteError(axis.secPerPixel(), TimeAxis::kFinestSecPerPixel, 1.0e-9);
        axis.zoomTo(0.1);
        expectWithinAbsoluteError(axis.rulerStep(60.0f), 10.0, 1.0e-9);
    }

    void testAudioSync()
    {
        beginTest("pinned bars stay in order");
        auto score = makeEmptyScore(8);
        const auto timeline = compileScore(score).timeline; // two seconds a bar
        expect(pinMeasure(score, timeline, 4, 8.5));
        expectEquals(static_cast<int>(score.syncPoints.size()), 2); // the first bar is held too
        expectEquals(score.syncPoints[0].measureIndex, 0);
        expectWithinAbsoluteError(score.syncPoints[1].audioSec, 8.5, 1.0e-9);
        expect(pinMeasure(score, timeline, 6, 3.0)); // before bar 4: pushed behind it
        expect(score.syncPoints[2].audioSec > 8.5);
        expect(pinMeasure(score, timeline, 4, 100.0));
        expect(score.syncPoints[1].audioSec < score.syncPoints[2].audioSec);
        expect(!pinMeasure(score, timeline, 8, 1.0));

        beginTest("later pins can travel along");
        score.syncPoints = { { 0, 0.0 }, { 2, 4.0 }, { 6, 12.0 } };
        expect(pinMeasure(score, timeline, 2, 4.5, true));
        expectWithinAbsoluteError(score.syncPoints[2].audioSec, 12.5, 1.0e-9);
        expect(unpinMeasure(score, 2));
        expect(!pinnedTime(score, 2) && pinnedTime(score, 6));

        beginTest("beats pinned inside the bars around a moved one stretch with it");
        constexpr auto half = kTicksPerQuarter * 2;
        score.syncPoints = { { 0, 0.0 }, { 1, 2.0 }, { 1, 3.0, half }, { 2, 4.0 }, { 2, 5.0, half }, { 3, 6.0 } };
        expect(pinMeasure(score, timeline, 2, 4.4));
        const std::vector<double> stretched { 0.0, 2.0, 3.2, 4.4, 5.2, 6.0 };
        for (std::size_t i = 0; i < stretched.size(); ++i)
            expectWithinAbsoluteError(score.syncPoints[i].audioSec, stretched[i], 1.0e-9);
        expectEquals(static_cast<int>(score.syncPoints.size()), 6);

        beginTest("the music lands where its bars were pinned");
        SongDocument document;
        document.openScore(makeEmptyScore(8));
        document.edit("Pin", [&](Score& s) { pinMeasure(s, document.timeline(), 4, 8.8); });
        expectWithinAbsoluteError(document.timeline()[0].startSec, 0.0, 1.0e-6);
        expectWithinAbsoluteError(document.timeline()[2].startSec, 4.4, 1.0e-6);
        expectWithinAbsoluteError(document.timeline()[4].startSec, 8.8, 1.0e-6);
        expectWithinAbsoluteError(document.timeline()[5].startSec, 11.0, 1.0e-6); // and carries on at that pace

        beginTest("tap tempo averages an unsteady hand");
        TapTempo taps;
        auto random = getRandom();
        for (int i = 0; i < 16; ++i)
            taps.tap(10.0 + i * 0.5 + (random.nextDouble() - 0.5) * 0.02);
        expectWithinAbsoluteError(taps.result()->beatsPerMinute, 120.0, 0.6);
        expectWithinAbsoluteError(taps.result()->firstBeatSec, 10.0, 0.012);
        taps.tap(30.0); // a pause starts over
        expectEquals(taps.count(), 1);
        expect(!taps.result().has_value());

        beginTest("a tapped tempo counts in the meter's beats");
        score = makeEmptyScore(4);
        score.measures[1].numerator = 6;
        score.measures[1].denominator = 8;
        expect(applyTapTempo(score, compileScore(score).timeline, 1, { 80.0, 2.2, 3 }));
        expectWithinAbsoluteError(*score.measures[1].tempoBpm, 120.0, 1.0e-9); // dotted quarters
        expectWithinAbsoluteError(*pinnedTime(score, 1), 2.2, 1.0e-9);

        beginTest("bars after the tapped ones keep the tapped tempo");
        score = makeEmptyScore(12);
        expect(applyTapTempo(score, compileScore(score).timeline, 2, { 100.0, 5.0, 9 }));
        const auto tapped = compileScore(score).timeline;
        for (int bar = 2; bar < 12; ++bar)
            expectWithinAbsoluteError(tapped[static_cast<std::size_t>(bar)].startSec, 5.0 + (bar - 2) * 2.4, 1.0e-6);
    }

    void testMeterAndFader()
    {
        beginTest("fader travel and decibels map both ways");
        for (float db = -59.0f; db <= kFaderTopDb; db += 0.5f)
            expectWithinAbsoluteError(faderDecibels(faderPosition(db)), db, 0.05f);
        expectWithinAbsoluteError(faderPosition(kFaderTopDb), 1.0f, 1.0e-6f);
        expectWithinAbsoluteError(faderPosition(-90.0f), 0.0f, 1.0e-6f);

        beginTest("a meter jumps up, falls slowly and holds its peak");
        MeterBallistics meter;
        meter.advance(1.0f, 0.02);
        expectWithinAbsoluteError(meter.levelDb(), 0.0f, 0.01f);
        for (int i = 0; i < 50; ++i)
            meter.advance(0.0f, 0.02);
        expect(meter.levelDb() < -20.0f && meter.levelDb() > -32.0f);
        expectWithinAbsoluteError(meter.holdDb(), 0.0f, 0.01f);
        auto settled = 0;
        while (meter.advance(0.0f, 0.02) && settled < 1000)
            ++settled;
        expect(settled < 1000, "a silent meter must stop repainting");
        expectWithinAbsoluteError(meter.holdDb(), MeterBallistics::kFloorDb, 0.01f);
    }

    void testTunerReading()
    {
        beginTest("tuner readings");
        expectEquals(readChromatic(440.0, 440.0).midi, 69);
        expectWithinAbsoluteError(readChromatic(440.0, 442.0).cents, -7.85, 0.01);
        const auto sharp = readChromatic(82.407 * std::pow(2.0, 20.0 / 1200.0), 440.0);
        expectEquals(sharp.midi, 40);
        expectWithinAbsoluteError(sharp.cents, 20.0, 0.05);

        const std::vector<int> dropD { 38, 45, 50, 55, 59, 64 };
        expectEquals(readString(75.0, 440.0, dropD, {}).stringIndex, 0);
        expectEquals(readString(250.0, 440.0, dropD, {}).stringIndex, 4);
        const auto locked = readString(110.0, 440.0, dropD, 0);
        expectEquals(locked.stringIndex, 0);
        expectWithinAbsoluteError(locked.cents, 700.0, 0.1);

        beginTest("the needle ignores a single stray reading but follows a new note");
        PitchSmoother smoother;
        for (int i = 0; i < 5; ++i)
            smoother.add(110.0);
        expectWithinAbsoluteError(smoother.add(220.0), 110.0, 1.0e-6);
        expectWithinAbsoluteError(smoother.add(110.1), 110.0, 0.1);
        smoother.add(146.8);
        expectWithinAbsoluteError(smoother.add(146.8), 146.8, 1.0e-6);

        beginTest("live samples become a reading, and stale ones do not");
        SongDocument document;
        document.edit("Capo", [](Score& score) { score.tracks[0].capo = 1; });
        TunerComponent tuner(document);
        const auto play = [&tuner](double frequency, double seconds)
        {
            // Uneven blocks, as drivers deliver them.
            std::vector<float> block(441);
            auto phase = 0.0;
            for (int i = 0; i < juce::roundToInt(seconds * 100.0); ++i)
            {
                for (auto& sample : block)
                    sample = 0.2f * static_cast<float>(std::sin(phase += juce::MathConstants<double>::twoPi * frequency / 44100.0));
                tuner.pushSamples(block.data(), 100, 44100.0);
                tuner.pushSamples(block.data() + 100, 341, 44100.0);
            }
        };
        play(98.0, 3.0); // more than the queue holds: nobody reads while the tuner is hidden

        juce::Component window;
        window.setBounds(-20000, -20000, 50, 50);
        window.addAndMakeVisible(tuner);
        window.addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses
                            | juce::ComponentPeer::windowIgnoresMouseClicks);
        window.setVisible(true);
        expect(!tuner.reading().has_value(), "old sound must not show");
        play(146.0, 0.3);
        tuner.setVisible(false); // showing it again takes the next look at the queue
        tuner.setVisible(true);
        expect(tuner.reading().has_value());
        if (const auto reading = tuner.reading())
        {
            expectEquals(reading->stringIndex, 2); // D string, a semitone up at the capo
            expectEquals(reading->midi, 51);
            expectWithinAbsoluteError(reading->cents, 1200.0 * std::log2(146.0 / 155.563), 0.5);
        }
        window.removeFromDesktop();
        window.removeChildComponent(&tuner);
    }

    void testTrainerRates()
    {
        beginTest("trainer steps end exactly on the target");
        SpeedTrainer trainer;
        trainer.startRate = 0.6;
        trainer.targetRate = 1.0;
        trainer.step = 0.15;
        const auto rates = trainerRates(trainer);
        expectEquals(static_cast<int>(rates.size()), 4);
        expectWithinAbsoluteError(rates[2], 0.9, 1.0e-9);
        expectWithinAbsoluteError(rates.back(), 1.0, 1.0e-9);
        trainer.startRate = trainer.targetRate;
        expectEquals(static_cast<int>(trainerRates(trainer).size()), 1);
    }

    void testVisibility()
    {
        beginTest("panels tick only while they can be seen");
        juce::Component window;
        juce::Component page;
        auto ticks = 0;
        VisibleTimer timer(page, 60, [&ticks] { ++ticks; });
        window.addAndMakeVisible(page);
        window.setBounds(-20000, -20000, 50, 50); // out of sight, and it never takes the focus
        window.addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses
                            | juce::ComponentPeer::windowIgnoresMouseClicks);
        expect(!timer.isRunning());
        window.setVisible(true);
        expect(timer.isRunning());
        expectEquals(ticks, 1);
        page.setVisible(false);
        expect(!timer.isRunning());
        page.setVisible(true);
        expect(timer.isRunning());
        window.setVisible(false); // hidden through its parent
        expect(!timer.isRunning());
        window.removeFromDesktop();
    }

    void testFretboardAndPiano()
    {
        SongDocument document;
        TransportEngine transport;
        juce::SharedResourcePointer<PanelSettings> settings;
        settings->set({});

        beginTest("clicks on the neck toggle notes at the cursor");
        document.edit("Capo", [](Score& score) { score.tracks[0].capo = 2; });
        FretboardPanel fretboard(document, transport);
        fretboard.setSize(1200, 200);
        fretboard.update(0.0, false);
        auto* neck = findChild<NeckView>(fretboard);
        const auto spot = [&](int string, int physicalFret)
        { return juce::Point<float>(neck->geometry().noteX(physicalFret), neck->geometry().stringY(string)); };
        Hand onNeck(*neck);
        onNeck.click(spot(1, 5)); // three frets above the capo
        expect(pitchesAt(document, 0) == std::vector { 45 + 5 });
        expectEquals(voice(document).beats[0].notes[0].fret, 3);
        onNeck.click(spot(5, 1)); // behind the capo is the open string
        expect(pitchesAt(document, 0) == std::vector { 45 + 5, 64 + 2 });
        onNeck.click(spot(1, 5));
        expect(pitchesAt(document, 0) == std::vector { 66 });
        expectEquals(document.undoName(), juce::String("Toggle note"));

        beginTest("every place on the neck can be hit, both ways round");
        for (const auto left : { false, true })
        {
            neck->setLeftHanded(left);
            for (int s = 0; s < 6; ++s)
                for (int fret = 0; fret <= 24; ++fret)
                    expect(neck->geometry().hit(spot(s, fret)) == StringFret { s, fret });
        }

        beginTest("clicks while playing change nothing");
        fretboard.update(0.0, true);
        const auto revision = document.undoName();
        const auto notesBefore = pitchesAt(document, 0);
        onNeck.click(spot(3, 7));
        expect(pitchesAt(document, 0) == notesBefore);

        beginTest("piano keys can be hit and enter notes");
        document.openScore(makeEmptyScore());
        PianoPanel piano(document, transport);
        piano.setSize(1200, 200);
        piano.update(0.0, false);
        auto* keyboard = findChild<KeyboardView>(piano);
        for (int key = KeyboardGeometry::kFirstKey; key <= KeyboardGeometry::kLastKey; ++key)
        {
            const auto area = keyboard->geometry().keyArea(key);
            expect(keyboard->geometry().hit({ area.getCentreX(), area.getBottom() - 3.0f }) == key);
        }
        const auto area = keyboard->geometry().keyArea(61);
        Hand(*keyboard).click({ area.getCentreX(), area.getBottom() - 3.0f });
        expect(pitchesAt(document, 0) == std::vector { 61 });
        const auto tooLow = keyboard->geometry().keyArea(30);
        Hand(*keyboard).click({ tooLow.getCentreX(), tooLow.getBottom() - 3.0f });
        expect(pitchesAt(document, 0) == std::vector { 61 }, "no string can play it");

        beginTest("a MIDI chord fills one beat, then the cursor moves on");
        document.openScore(makeEmptyScore());
        piano.update(0.0, false);
        piano.midiInput().handleMessages({ juce::MidiMessage::noteOn(1, 45, 0.8f), juce::MidiMessage::noteOn(1, 52, 0.8f),
                                           juce::MidiMessage::noteOff(1, 45), juce::MidiMessage::noteOn(1, 57, 0.8f) });
        expect(pitchesAt(document, 0) == std::vector { 45, 52, 57 });
        expectEquals(document.cursor().beat, 0);
        piano.midiInput().handleMessages({ juce::MidiMessage::noteOff(1, 52), juce::MidiMessage::noteOff(1, 57),
                                           juce::MidiMessage::noteOn(1, 47, 0.8f) });
        expectEquals(document.cursor().beat, 1);
        expect(pitchesAt(document, 1) == std::vector { 47 });
    }

    void testMatrix()
    {
        SongDocument document;
        TransportEngine transport;
        juce::SharedResourcePointer<PanelSettings> settings;
        PanelSettings::Values values;
        values.entryDuration = { 8 };
        settings->set(values);

        MatrixPanel matrix(document, transport);
        matrix.setSize(1000, 1100); // tall enough for the whole neck, so nothing scrolls
        auto resting = 0.0;
        matrix.update(resting, false);
        Hand hand(matrix);
        const auto middleOf = [&](int tick, int pitch) { return matrix.pointFor(tick + 240, pitch); };
        const auto heard = [&]
        {
            std::vector<std::array<int, 3>> result;
            for (const auto& note : readVoice(voice(document)))
                result.push_back({ note.startTick, note.length(), soundingPitch(document.score()->tracks[0], { note.note.stringIndex, note.note.fret }) });
            return result;
        };
        using Notes = std::vector<std::array<int, 3>>;

        beginTest("matrix: pausing or jumping stays with the music, editing stays with the cursor");
        const auto barTime = [&](int bar) { return document.timeline()[static_cast<std::size_t>(bar)].startSec + 0.1; };
        matrix.update(barTime(2), true);
        expectEquals(matrix.visibleMusic().from.measureIndex, 2);
        matrix.update(barTime(2) + 0.01, false);
        matrix.update(barTime(2) + 0.01, false);
        expectEquals(matrix.visibleMusic().from.measureIndex, 2);
        expectEquals(document.cursor().measure, 2);
        matrix.update(barTime(3), false);
        expectEquals(matrix.visibleMusic().from.measureIndex, 3);
        auto first = document.cursor();
        first.measure = 0;
        first.beat = 0;
        document.setCursor(first);
        resting = barTime(3);
        matrix.update(resting, false);
        expectEquals(matrix.visibleMusic().from.measureIndex, 0);

        beginTest("matrix: click adds a note on the grid");
        hand.click(middleOf(960, 60));
        matrix.update(resting, false);
        expect(heard() == Notes { { 960, 480, 60 } });
        expectEquals(document.cursor().beat, 1);

        beginTest("matrix: dragging moves in time and pitch as one undo step");
        hand.drag(middleOf(960, 60), middleOf(1920, 64));
        matrix.update(resting, false);
        expect(heard() == Notes { { 1920, 480, 64 } });
        expect(document.undo());
        matrix.update(resting, false);
        expect(heard() == Notes { { 960, 480, 60 } });
        expect(document.redo());
        matrix.update(resting, false);

        beginTest("matrix: the right edge resizes");
        const auto edge = matrix.pointFor(2400, 64);
        hand.drag({ edge.x - 3.0f, edge.y }, matrix.pointFor(3360, 64));
        matrix.update(resting, false);
        expect(heard() == Notes { { 1920, 1440, 64 } });

        beginTest("matrix: a note dragged across another leaves it alone");
        hand.click(middleOf(0, 64));
        matrix.update(resting, false);
        expect(heard() == Notes { { 0, 480, 64 }, { 1920, 1440, 64 } });
        hand.press(middleOf(0, 64));
        hand.dragTo(middleOf(1920, 64));
        hand.dragTo(middleOf(3360, 64));
        hand.release();
        matrix.update(resting, false);
        expect(heard() == Notes { { 1920, 1440, 64 }, { 3360, 480, 64 } });

        beginTest("matrix: double click and Delete remove");
        hand.doubleClick(middleOf(3360, 64));
        matrix.update(resting, false);
        expect(heard() == Notes { { 1920, 1440, 64 } });
        hand.click(middleOf(1920, 64));
        expect(matrix.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        matrix.update(resting, false);
        expect(heard().empty());

        beginTest("matrix: side by side, any bar can be edited and the view stays put");
        matrix.setContinuous(true);
        matrix.update(resting, false);
        const auto seen = matrix.visibleMusic();
        expect(seen.from.measureIndex == 0 && seen.to.measureIndex >= 1);
        const auto second = matrix.pointFor(3840 + 960 + 100, 64); // from bar 1 on into bar 2
        hand.click(second);
        matrix.update(resting, false);
        expectEquals(document.cursor().measure, 1);
        expect(matrix.visibleMusic().from.measureIndex == seen.from.measureIndex && matrix.visibleMusic().from.tick == seen.from.tick);
        const auto written = readVoice(document.score()->tracks[0].measures[1].voices[0]);
        expect(written.size() == 1 && written[0].startTick == 960);
        hand.doubleClick(matrix.pointFor(960 + 100, 64));
        matrix.update(resting, false);
        expect(readVoice(document.score()->tracks[0].measures[1].voices[0]).empty());

        beginTest("matrix: zooming keeps what is under the mouse, and playing brings the music along");
        const auto spot = matrix.pointFor(1920, 64);
        juce::MouseWheelDetails notch;
        notch.deltaY = 0.8f;
        const auto before = matrix.zoom();
        matrix.mouseWheelMove(hand.at(spot, juce::ModifierKeys::commandModifier), notch);
        expectGreaterThan(matrix.zoom(), before);
        expectWithinAbsoluteError(matrix.pointFor(1920, 64).x, spot.x, 1.0f);
        expectWithinAbsoluteError(matrix.pointFor(1920, 64).y, spot.y, 1.0f);
        const auto last = static_cast<int>(document.timeline().size()) - 1;
        for (int frame = 0; frame < 3; ++frame)
            matrix.update(document.timeline()[static_cast<std::size_t>(last)].startSec + 0.2 + frame * 0.01, true);
        expect(matrix.visibleMusic().to.measureIndex == last);

        beginTest("matrix: scrolling up and down while playing does not hold the music back");
        const auto barAt = [&](int bar) { return document.timeline()[static_cast<std::size_t>(bar)].startSec + 0.1; };
        matrix.setZoom(3.0f);
        matrix.update(barAt(0), true);
        juce::MouseWheelDetails turn;
        turn.deltaY = -0.5f;
        const auto rowBefore = matrix.pointFor(0, 64).y;
        matrix.mouseWheelMove(hand.at({ 500.0f, 500.0f }, {}), turn);
        if (matrix.pointFor(0, 64).y == rowBefore) // at the end already, so the other way
        {
            turn.deltaY = 0.5f;
            matrix.mouseWheelMove(hand.at({ 500.0f, 500.0f }, {}), turn);
        }
        expect(matrix.pointFor(0, 64).y != rowBefore, "the rows did not scroll");
        matrix.update(barAt(last), true);
        expectEquals(matrix.visibleMusic().to.measureIndex, last);

        beginTest("matrix: scrolling sideways while playing does");
        turn.deltaY = 1.0f;
        matrix.mouseWheelMove(hand.at(matrix.pointFor(960, 64), juce::ModifierKeys::shiftModifier), turn);
        const auto held = matrix.visibleMusic().from;
        matrix.update(barAt(0), true);
        expect(matrix.visibleMusic().from.measureIndex == held.measureIndex && matrix.visibleMusic().from.tick == held.tick);
        matrix.setZoom(1.0f);
        matrix.setContinuous(false);
        matrix.update(resting = 0.0, false);
        auto home = document.cursor();
        home.measure = home.beat = 0;
        document.setCursor(home);
        matrix.update(resting, false);

        testAutoFit();

        beginTest("matrix: any mix of gestures leaves a full, valid measure");
        auto random = getRandom();
        for (int i = 0; i < 250; ++i)
        {
            values.entryDuration = std::array { Duration { 4 }, Duration { 8 }, Duration { 16 }, Duration { 8, 0, 3, 2 }, Duration { 8, 1 } }
                [static_cast<std::size_t>(random.nextInt(5))];
            settings->set(values);
            matrix.update(resting, false);
            const auto somewhere = [&] { return matrix.pointFor(random.nextInt(3840), 40 + random.nextInt(48)); };
            if (random.nextInt(6) == 0)
                hand.doubleClick(somewhere());
            else
                hand.drag(somewhere(), somewhere());
            matrix.update(resting, false);
            const auto& beats = voice(document).beats;
            if (!beats.empty())
                expectEquals(startTickOf(voice(document), static_cast<int>(beats.size())), 3840);
        }
        settings->set({});
    }

    void testAutoFit()
    {
        beginTest("matrix: auto fit keeps wide and narrow music in sight, and gives fast notes room");
        auto score = makeEmptyScore(12);
        const auto fill = [&](int bar, std::vector<StringFret> places, int denominator)
        {
            auto& beats = score.tracks[0].measures[static_cast<std::size_t>(bar)].voices[0].beats;
            beats.clear();
            for (int i = 0; i < denominator; ++i)
            {
                Beat beat;
                beat.duration = { denominator };
                ScoreNote note;
                note.stringIndex = places[static_cast<std::size_t>(i) % places.size()].stringIndex;
                note.fret = places[static_cast<std::size_t>(i) % places.size()].fret;
                beat.notes.push_back(note);
                beats.push_back(beat);
            }
        };
        for (int bar = 0; bar < 6; ++bar)
            fill(bar, { { 0, 0 }, { 5, 19 } }, 4); // three and a half octaves
        for (int bar = 6; bar < 12; ++bar)
            fill(bar, { { 3, 5 }, { 3, 7 } }, 16); // two close notes, fast

        SongDocument document;
        document.openScore(score);
        TransportEngine transport(TransportEngine::Output::manual);
        for (const auto continuous : { true, false })
        {
            MatrixPanel matrix(document, transport);
            matrix.setSize(1000, 460);
            matrix.setContinuous(continuous);
            matrix.setAutoFit(true);
            const auto playIn = [&](int bar)
            {
                for (int frame = 0; frame < 90; ++frame)
                {
                    juce::Thread::sleep(20);
                    matrix.update(document.timeline()[static_cast<std::size_t>(bar)].startSec + frame * 0.002, true);
                }
            };
            const auto inSight = [&](int pitch) { const auto y = matrix.pointFor(0, pitch).y; return y > 60.0f && y < 460.0f; };
            playIn(1);
            expect(inSight(40) && inSight(83), "wide music does not fit");
            const auto wideRow = matrix.pointFor(0, 60).y - matrix.pointFor(0, 61).y;
            const auto slowNote = matrix.pointFor(240, 60).x - matrix.pointFor(0, 60).x;
            playIn(9);
            expect(inSight(60) && inSight(62), "narrow music is out of sight");
            expectGreaterThan(matrix.pointFor(0, 60).y - matrix.pointFor(0, 61).y, wideRow * 1.5f);
            if (continuous)
                expectGreaterThan(matrix.pointFor(240, 60).x - matrix.pointFor(0, 60).x, slowNote * 1.3f);
        }
    }

    void testTimelineAndOverview()
    {
        SongDocument document;
        document.openScore(makeEmptyScore(16)); // 32 seconds
        document.edit("Note", [](Score& score) { toggleNote(score, { 0, 15, 0, 0, 0 }, { 0, 3 }, { 1 }); });
        TransportEngine transport;
        transport.setSong(document.song());

        TimelinePanel timeline(document, transport);
        timeline.setSize(1600, 220); // 50 pixels a second
        timeline.update(0.0, false);
        Hand hand(timeline);
        constexpr auto y = 120.0f;

        beginTest("timeline: click seeks and takes the cursor along");
        hand.click({ 1005.0f, y });
        expectWithinAbsoluteError(transport.getPositionSec(), 20.1, 0.01);
        expectEquals(document.cursor().measure, 10);

        beginTest("timeline: drag loops whole beats, edges adjust");
        hand.drag({ 203.0f, y }, { 595.0f, y });
        auto loop = transport.getLoopRegion();
        expect(loop.isActive());
        expectWithinAbsoluteError(loop.startSec, 4.0, 1.0e-6);
        expectWithinAbsoluteError(loop.endSec, 12.0, 1.0e-6);
        hand.drag({ 600.0f, y }, { 702.0f, y });
        expectWithinAbsoluteError(transport.getLoopRegion().endSec, 14.0, 1.0e-6);
        hand.drag({ 201.0f, y }, { 98.0f, y });
        expectWithinAbsoluteError(transport.getLoopRegion().startSec, 2.0, 1.0e-6);
        hand.drag({ 900.0f, y }, { 1000.0f, y }, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
        expectWithinAbsoluteError(transport.getLoopRegion().startSec, 18.0, 0.011);

        beginTest("timeline: align mode pins the dragged bar in one undo step");
        transport.clearLoop();
        timeline.setAligning(true);
        timeline.update(0.0, false);
        const auto barX = timeline.axis().xAt(document.timeline()[5].startSec);
        hand.drag({ barX, 180.0f }, { barX + 20.0f, 180.0f });
        const auto pins = document.score()->syncPoints;
        expectEquals(static_cast<int>(pins.size()), 2);
        expectEquals(pins[1].measureIndex, 5);
        expectWithinAbsoluteError(pins[1].audioSec, 10.4, 0.02);
        expect(document.undo());
        expect(document.score()->syncPoints.empty());

        beginTest("overview: drag seeks, shift-drag loops");
        OverviewBar overview(document, transport);
        overview.setSize(812, OverviewBar::kHeight); // 800 pixels of song
        overview.update(0.0, false);
        Hand onOverview(overview);
        onOverview.drag({ 100.0f, 20.0f }, { 406.0f, 20.0f });
        expectWithinAbsoluteError(transport.getPositionSec(), 16.0, 0.05);
        onOverview.drag({ 606.0f, 20.0f }, { 206.0f, 20.0f },
                        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier));
        loop = transport.getLoopRegion();
        expectWithinAbsoluteError(loop.startSec, 8.0, 0.05);
        expectWithinAbsoluteError(loop.endSec, 24.0, 0.05);
        expectWithinAbsoluteError(transport.getPositionSec(), 16.0, 0.05);
    }

    void testMixer()
    {
        beginTest("mixer strips drive the transport's channels and follow them");
        SongDocument document;
        document.edit("Tracks", [](Score& score)
        {
            score.tracks.push_back(score.tracks[0]);
            score.tracks[1].name = "Second";
        });
        TransportEngine transport;
        MixerPanel mixer(document, transport);
        mixer.setSize(900, 200);
        mixer.update(0.0, false);

        std::vector<juce::Slider*> faders;
        const std::function<void(juce::Component&)> collect = [&](juce::Component& parent)
        {
            for (auto* child : parent.getChildren())
            {
                if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && slider->getTitle() == "Volume")
                    faders.push_back(slider);
                collect(*child);
            }
        };
        collect(mixer);
        expectEquals(static_cast<int>(faders.size()), 4 + 2 + 1);
        faders[5]->setValue(-6.0, juce::sendNotificationSync);
        expectWithinAbsoluteError(transport.getChannel(ChannelId::track(1)).gain, 0.501f, 0.005f);
        expectWithinAbsoluteError(transport.getChannel(ChannelId::track(0)).gain, 1.0f, 0.001f);
        expect(faders[5]->isDoubleClickReturnEnabled());
        expectWithinAbsoluteError(faders[5]->getDoubleClickReturnValue(), 0.0, 1.0e-9);

        transport.setChannel(ChannelId::track(1), { 1.0f, 0.5f, true, false });
        mixer.update(0.0, false);
        expectWithinAbsoluteError(faders[5]->getValue(), 0.0, 0.01);
        Hand(*faders[5]->getParentComponent()).click({ 20.0f, 10.0f });
        expectEquals(static_cast<int>(document.activeTrackIndex()), 1);
    }

    void testChordBrowser()
    {
        beginTest("the chord browser names shapes and hands over a complete chord");
        SongDocument document;
        ChordBrowser browser(document);
        browser.setSize(900, 600);
        browser.setChord(5, theory::chordIndex(""));
        expectEquals(browser.chordName(), juce::String("F"));
        ScoreChord inserted;
        browser.onInsert = [&](const ScoreChord& chord) { inserted = chord; };
        browser.setShape({ 1, 3, 3, 2, 1, 1 });
        expectEquals(browser.chordName(), juce::String("F"));
        inserted = browser.scoreChord();
        expect(inserted.fingers == std::vector { 1, 3, 4, 2, 1, 1 });
        expectEquals(inserted.baseFret, 1);
        browser.setShape({ -1, -1, 0, 2, 3, 2 });
        expectEquals(browser.chordName(), juce::String("D"));
        expect(browser.scoreChord().fingers == std::vector { -1, -1, -1, 1, 3, 2 });
        browser.setShape({ -1, -1, -1, -1, -1, -1 });
        expect(browser.chordName().isEmpty());

        beginTest("a drum track falls back to a guitar neck");
        document.edit("Drums", [](Score& score) { score.tracks[0].percussion = true; });
        expectEquals(static_cast<int>(browser.shape().size()), 6);
    }
};

static PanelTests panelTests;

} // namespace toanjam
