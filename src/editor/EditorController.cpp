#include "editor/EditorController.h"

#include <algorithm>

#include "scoreview/Dynamics.h"
#include "scoreview/PlaybackMap.h"
#include "scoreview/Rhythm.h"

namespace toanjam
{

namespace
{
constexpr double kTwoDigitMs = 800.0;
constexpr int kMaxDrumKey = 127;

juce::String number(int value)
{
    return juce::String(value);
}
} // namespace

EditorController::EditorController(SongDocument& document, TransportEngine& transport)
    : document_(document), transport_(transport), score_(document.score())
{
    const auto toggle = [this](std::size_t index, bool ChannelState::*flag)
    {
        auto state = transport_.getChannel(ChannelId::track(index));
        state.*flag = !(state.*flag);
        transport_.setChannel(ChannelId::track(index), state);
    };
    onToggleMute = [toggle](std::size_t index) { toggle(index, &ChannelState::muted); };
    onToggleSolo = [toggle](std::size_t index) { toggle(index, &ChannelState::solo); };
    document_.addListener(this);
    refresh();
}

EditorController::~EditorController()
{
    document_.removeListener(this);
}

void EditorController::songReplaced()
{
    anchor_.reset();
    allTracks_ = false;
    entry_ = { 8 };
    refresh();
}

void EditorController::songEdited()
{
    score_ = document_.score();
    if (anchor_)
    {
        anchor_->measure = juce::jlimit(0, static_cast<int>(score_->measures.size()) - 1, anchor_->measure);
        anchor_->beat = juce::jlimit(0, juce::jmax(0, beatCount(anchor_->measure) - 1), anchor_->beat);
    }
    refresh();
}

void EditorController::cursorChanged()
{
    if (!extending_)
    {
        anchor_.reset();
        allTracks_ = false;
    }
    typedFret_ = -1;
    refresh();
}

void EditorController::refresh()
{
    score_ = document_.score();
    if (score_->tracks.empty())
        return;
    state_ = describeSelection(*score_, notes());
    // New beats follow the one the cursor is on.
    if (!hasRange())
        if (const auto* beat = edits::beatAt(*score_, cursor().track, cursor().voice, { cursor().measure, cursor().beat }))
            entry_ = beat->duration;
    if (onChange)
        onChange();
}

int EditorController::beatCount(int measure) const
{
    const auto* voice = edits::voiceAt(*score_, cursor().track, measure, cursor().voice);
    return voice != nullptr ? static_cast<int>(voice->beats.size()) : 0;
}

bool EditorController::hasRoom(int measure) const
{
    const auto* voice = edits::voiceAt(*score_, cursor().track, measure, cursor().voice);
    if (voice == nullptr)
        return false;
    const auto fill = measureFill(*voice, score_->measures[static_cast<std::size_t>(measure)]);
    return fill == MeasureFill::empty || fill == MeasureFill::underfull;
}

bool EditorController::onEmptyPlace() const
{
    return cursor().beat >= beatCount(cursor().measure);
}

edits::BeatRange EditorController::beats() const
{
    const edits::BeatAddress here { cursor().measure, cursor().beat };
    edits::BeatRange range { cursor().track, cursor().voice, here, here };
    if (anchor_)
    {
        range.first = std::min(*anchor_, here);
        range.last = std::max(*anchor_, here);
        range.last.beat = juce::jmin(range.last.beat, juce::jmax(0, beatCount(range.last.measure) - 1));
    }
    return range;
}

edits::NoteTarget EditorController::notes() const
{
    edits::NoteTarget target { beats() };
    const auto* beat = edits::beatAt(*score_, target.beats.track, target.beats.voice, target.beats.first);
    if (!anchor_ && beat != nullptr && edits::noteAt(*beat, cursor().stringIndex) != nullptr)
        target.stringIndex = cursor().stringIndex;
    return target;
}

juce::Range<int> EditorController::measures() const
{
    const auto range = beats();
    return { range.first.measure, range.last.measure + 1 };
}

void EditorController::moveCursor(SongDocument::Cursor to, bool extend)
{
    const auto from = cursor();
    if (extend && !anchor_)
        anchor_ = edits::BeatAddress { from.measure, from.beat };
    if (!extend && anchor_)
    {
        anchor_.reset();
        allTracks_ = false;
        refresh();
    }
    if (to.track != from.track || to.voice != from.voice)
        anchor_.reset();

    {
        const juce::ScopedValueSetter<bool> setter(extending_, true);
        document_.setCursor(to);
    }
    // Play starts from the cursor.
    if (!transport_.isPlaying() && !(cursor() == from))
    {
        const auto* voice = edits::voiceAt(*score_, cursor().track, cursor().measure, cursor().voice);
        const auto spans = voice != nullptr ? beatSpans(*voice) : std::vector<BeatSpan>();
        const auto at = static_cast<std::size_t>(cursor().beat);
        const auto tick = at < spans.size() ? spans[at].start : spans.empty() ? 0 : spans.back().end();
        transport_.seek(nearestTimeOf(document_, { cursor().measure, tick }, transport_.getPositionSec()));
    }
}

void EditorController::moveByBeat(int step, bool extend)
{
    auto to = cursor();
    const auto lastMeasure = static_cast<int>(score_->measures.size()) - 1;
    if (step > 0)
    {
        const auto count = beatCount(to.measure);
        if (to.beat + 1 < count || (to.beat + 1 == count && hasRoom(to.measure) && !extend))
        {
            ++to.beat;
        }
        else
        {
            // Walking off a finished song makes room to go on writing.
            if (to.measure == lastMeasure && !extend && !hasRoom(to.measure))
                addMeasures(lastMeasure + 1, 1);
            if (to.measure + 1 >= static_cast<int>(score_->measures.size()))
                return;
            ++to.measure;
            to.beat = 0;
        }
    }
    else if (to.beat > 0)
    {
        --to.beat;
    }
    else if (to.measure > 0)
    {
        --to.measure;
        to.beat = juce::jmax(0, beatCount(to.measure) - 1);
    }
    moveCursor(to, extend);
}

void EditorController::moveByString(int step)
{
    auto to = cursor();
    to.stringIndex += step;
    moveCursor(to, false);
}

void EditorController::moveByMeasure(int step, bool extend)
{
    auto to = cursor();
    if (step < 0 && to.beat > 0 && !extend)
    {
        to.beat = 0;
    }
    else
    {
        to.measure = juce::jlimit(0, static_cast<int>(score_->measures.size()) - 1, to.measure + step);
        to.beat = extend && step > 0 ? juce::jmax(0, beatCount(to.measure) - 1) : 0;
    }
    moveCursor(to, extend);
}

void EditorController::moveToEdge(bool end, bool wholeSong, bool extend)
{
    auto to = cursor();
    if (wholeSong)
        to.measure = end ? static_cast<int>(score_->measures.size()) - 1 : 0;
    to.beat = end ? juce::jmax(0, beatCount(to.measure) - 1) : 0;
    moveCursor(to, extend);
}

void EditorController::selectBeat()
{
    if (onEmptyPlace())
        return;
    anchor_ = edits::BeatAddress { cursor().measure, cursor().beat };
    refresh();
}

void EditorController::selectMeasures(int first, int last)
{
    const auto top = static_cast<int>(score_->measures.size()) - 1;
    first = juce::jlimit(0, top, first);
    last = juce::jlimit(0, top, last);
    auto to = cursor();
    to.measure = last;
    to.beat = first <= last ? juce::jmax(0, beatCount(last) - 1) : 0;
    anchor_ = edits::BeatAddress { first, first <= last ? 0 : juce::jmax(0, beatCount(first) - 1) };
    allTracks_ = true;
    {
        const juce::ScopedValueSetter<bool> setter(extending_, true);
        document_.setCursor(to);
    }
    refresh();
}

void EditorController::selectAll()
{
    selectMeasures(0, static_cast<int>(score_->measures.size()) - 1);
}

void EditorController::dropRange()
{
    anchor_.reset();
    allTracks_ = false;
    refresh();
}

void EditorController::loopSelection()
{
    const auto range = beats();
    const auto tickOf = [&](edits::BeatAddress at, bool end)
    {
        const auto length = score_->measures[static_cast<std::size_t>(at.measure)].ticks();
        const auto* voice = edits::voiceAt(*score_, range.track, at.measure, range.voice);
        const auto spans = voice != nullptr ? beatSpans(*voice) : std::vector<BeatSpan>();
        if (!hasRange() || allTracks_ || at.beat >= static_cast<int>(spans.size()))
            return end ? length : 0;
        const auto& span = spans[static_cast<std::size_t>(at.beat)];
        return juce::jmin(length, end ? span.end() : span.start);
    };
    const auto start = nearestTimeOf(document_, { range.first.measure, tickOf(range.first, false) }, transport_.getPositionSec());
    const auto end = timeAtScorePosition(*score_, document_.timeline(), { range.last.measure, tickOf(range.last, true) }, start);
    transport_.setLoopRegion(start, end, true);
}

void EditorController::edit(const juce::String& name, const std::function<void(Score&)>& change, const juce::String& mergeId)
{
    const juce::ScopedValueSetter<bool> setter(extending_, true); // a clamped cursor keeps the range
    document_.edit(name, change, mergeId);
}

void EditorController::typeDigit(int digit, double nowMs)
{
    const auto limit = track().percussion ? kMaxDrumKey : edits::kMaxFret;
    const auto joined = typedFret_ > 0 && nowMs - lastDigitMs_ < kTwoDigitMs ? typedFret_ * 10 + digit : -1;
    if (joined < 0 || joined > limit)
    {
        ++typingRun_;
        typedFret_ = digit;
    }
    else
    {
        typedFret_ = joined;
    }
    const auto fret = typedFret_;
    lastDigitMs_ = nowMs;

    if (hasRange())
        dropRange();
    const auto at = cursor();
    auto appended = Beat();
    appended.duration = entry_;
    if (const auto* before = edits::previousBeat(*score_, at.track, at.voice, { at.measure, at.beat }))
        appended.velocity = before->velocity;
    edit("Enter fret", [&](Score& s)
         { edits::setFret(s, at.track, at.voice, { at.measure, at.beat }, at.stringIndex, fret, appended); },
         "fret " + number(typingRun_));
    typedFret_ = fret;
}

void EditorController::copy()
{
    if (allTracks_)
        clip_ = edits::copyMeasures(*score_, measures().getStart(), measures().getEnd() - 1);
    else if (state_.beats > 0)
        clip_ = edits::copyBeats(*score_, beats());
}

void EditorController::cut()
{
    if (!allTracks_ && state_.beats == 0)
        return;
    copy();
    if (allTracks_)
        deleteMeasures();
    else if (clip_.isMeasures())
        edit("Cut measures", [range = measures(), t = cursor().track](Score& s)
             { edits::clearMeasures(s, t, range.getStart(), range.getEnd() - 1); });
    else
        edit("Cut beats", [range = beats()](Score& s) { edits::deleteBeats(s, range); });
    dropRange();
}

void EditorController::paste(bool insert)
{
    if (clip_.isEmpty())
        return;
    const auto first = beats().first;
    const auto at = cursor();
    auto end = first;
    if (clip_.isMeasures())
    {
        edit(insert ? "Insert measures" : "Paste measures", [&](Score& s)
             { edits::pasteMeasures(s, at.track, first.measure, clip_, insert); });
        end = { first.measure + static_cast<int>(clip_.headers.size()), 0 };
    }
    else if (insert)
    {
        edit("Insert beats", [&](Score& s)
        {
            for (std::size_t i = 0; i < clip_.beats.size(); ++i)
                edits::insertBeat(s, at.track, at.voice, { first.measure, first.beat + static_cast<int>(i) }, clip_.beats[i]);
        });
        end.beat += static_cast<int>(clip_.beats.size());
    }
    else
    {
        edit("Paste beats", [&](Score& s) { end = edits::pasteBeats(s, at.track, at.voice, first, clip_.beats); });
    }

    // Go on after the pasted music, so pasting again repeats it.
    dropRange();
    auto to = cursor();
    to.measure = juce::jmin(end.measure, static_cast<int>(score_->measures.size()) - 1);
    to.beat = end.measure == to.measure ? end.beat : juce::jmax(0, beatCount(to.measure) - 1);
    if (to.beat >= beatCount(to.measure) && !hasRoom(to.measure) && to.measure + 1 < static_cast<int>(score_->measures.size()))
        to = { to.track, to.measure + 1, to.voice, 0, to.stringIndex };
    moveCursor(to, false);
}

void EditorController::remove()
{
    if (allTracks_)
    {
        edit("Clear measures", [range = measures(), n = score_->tracks.size()](Score& s)
        {
            for (std::size_t t = 0; t < n; ++t)
                edits::clearMeasures(s, t, range.getStart(), range.getEnd() - 1);
        });
        return;
    }
    if (hasRange())
    {
        deleteBeats();
        return;
    }
    const auto* beat = edits::beatAt(*score_, cursor().track, cursor().voice, { cursor().measure, cursor().beat });
    if (beat == nullptr)
        return;
    if (beat->isRest())
        deleteBeats();
    else if (edits::noteAt(*beat, cursor().stringIndex) != nullptr)
        edit("Delete note", [target = notes()](Score& s) { edits::removeNotes(s, target); });
}

void EditorController::insertRest()
{
    Beat rest;
    rest.duration = entry_;
    const auto at = beats();
    if (const auto* here = edits::beatAt(*score_, at.track, at.voice, at.first))
        rest.velocity = here->velocity;
    edit("Insert rest", [&](Score& s) { edits::insertBeat(s, at.track, at.voice, at.first, rest); });
}

void EditorController::clearBeats()
{
    if (state_.beats > 0)
        edit("Clear beats", [range = beats()](Score& s) { edits::clearBeats(s, range); });
}

void EditorController::deleteBeats()
{
    if (state_.beats == 0)
        return;
    const auto range = beats();
    edit("Delete beats", [&](Score& s) { edits::deleteBeats(s, range); });
    dropRange();
    auto to = cursor();
    to.measure = range.first.measure;
    to.beat = range.first.beat;
    if (to.beat > 0 && to.beat >= beatCount(to.measure))
        to.beat = beatCount(to.measure) - 1;
    moveCursor(to, false);
}

void EditorController::setDenominator(int denominator)
{
    if (state_.beats > 0)
        edit("Change duration", [&, range = beats()](Score& s) { edits::setDuration(s, range, denominator); });
    entry_.denominator = denominator;
    refresh();
}

void EditorController::stepDuration(bool longer)
{
    if (state_.beats > 0)
        edit("Change duration", [&, range = beats()](Score& s) { edits::stepDuration(s, range, longer); });
    else
        entry_.denominator = longer ? juce::jmax(1, entry_.denominator / 2) : juce::jmin(64, entry_.denominator * 2);
    refresh();
}

void EditorController::toggleDots(int dots)
{
    const auto current = state_.beats > 0 ? state_.dots.value_or(0) : entry_.dots;
    const auto next = current == dots ? 0 : dots;
    if (state_.beats > 0)
        edit("Dotted", [&, range = beats()](Score& s) { edits::setDots(s, range, next); });
    entry_.dots = next;
    refresh();
}

void EditorController::setTuplet(int notes)
{
    const auto space = notes > 1 ? edits::tupletSpaceFor(notes) : 1;
    if (state_.beats > 0)
        edit(notes > 1 ? "Tuplet" : "Remove tuplet", [&, range = beats()](Score& s) { edits::setTuplet(s, range, notes, space); });
    entry_.tupletNotes = notes;
    entry_.tupletSpace = space;
    refresh();
}

void EditorController::toggleTie()
{
    const auto target = notes();
    if (state_.tied)
    {
        edit("Remove tie", [&](Score& s) { edits::untie(s, target); });
        return;
    }
    if (onEmptyPlace())
    {
        const auto at = cursor();
        const auto* before = edits::previousBeat(*score_, at.track, at.voice, { at.measure, at.beat });
        if (before == nullptr || before->isRest())
            return;
        Beat held;
        held.duration = entry_;
        held.velocity = before->velocity;
        edit("Tie", [&](Score& s)
        {
            edits::insertBeat(s, at.track, at.voice, { at.measure, at.beat }, held);
            edits::tie(s, target);
        });
        return;
    }
    auto trial = *score_;
    if (edits::tie(trial, target))
        edit("Tie", [&](Score& s) { edits::tie(s, target); });
}

void EditorController::setDynamic(int level)
{
    if (state_.beats > 0)
        edit("Dynamics", [&, range = beats()](Score& s)
             { edits::eachBeat(s, range, [&](Beat& b, edits::BeatAddress) { b.velocity = dynamicVelocity(level); }); });
}

void EditorController::toggleStroke(Stroke stroke)
{
    const auto next = state_.stroke == stroke ? Stroke::none : stroke;
    if (state_.beats > 0)
        edit("Stroke", [&, range = beats()](Score& s)
             { edits::eachBeat(s, range, [&](Beat& b, edits::BeatAddress) { b.stroke = next; }); });
}

void EditorController::setText(const juce::String& text)
{
    if (state_.beats > 0 && text.toStdString() != state_.text)
        edit("Beat text", [&, at = beats()](Score& s)
             { edits::beatAt(s, at.track, at.voice, at.first)->text = text.trim().toStdString(); });
}

void EditorController::setChordName(const juce::String& name)
{
    if (state_.beats == 0 || name.toStdString() == state_.chord)
        return;
    edit("Chord", [&, at = beats()](Score& s)
    {
        auto& beat = *edits::beatAt(s, at.track, at.voice, at.first);
        if (name.trim().isEmpty())
        {
            beat.chord.reset();
            return;
        }
        // The shape is whatever the beat plays.
        ScoreChord chord;
        chord.name = name.trim().toStdString();
        chord.frets.assign(s.tracks[at.track].tuningMidi.size(), -1);
        chord.fingers.assign(chord.frets.size(), -1);
        for (const auto& note : beat.notes)
            if (note.stringIndex >= 0 && static_cast<std::size_t>(note.stringIndex) < chord.frets.size())
                chord.frets[static_cast<std::size_t>(note.stringIndex)] = note.fret;
        beat.chord = std::move(chord);
    });
}

void EditorController::setVoice(int voice)
{
    auto to = cursor();
    to.voice = voice;
    to.beat = 0;
    moveCursor(to, false);
}

void EditorController::toggleTechnique(Technique technique, const juce::String& name, bool wholeBeat)
{
    auto target = notes();
    auto on = !state_.has(technique);
    if (wholeBeat)
    {
        target.stringIndex = edits::NoteTarget::kAllStrings;
        on = !describeSelection(*score_, target).has(technique);
    }
    if (state_.notes > 0)
        edit(name, [&](Score& s) { edits::setTechnique(s, target, technique, on); });
}

void EditorController::toggleHammer()
{
    const auto on = !state_.has(Technique::hammerOn) && !state_.has(Technique::pullOff);
    if (state_.notes > 0)
        edit("Hammer / pull", [&, target = notes()](Score& s) { edits::setHammer(s, target, on); });
}

void EditorController::setHarmonic(HarmonicType type)
{
    if (state_.notes > 0)
        edit("Harmonic", [&, target = notes()](Score& s) { edits::setHarmonic(s, target, type); });
}

void EditorController::setSlide(SlideType type)
{
    if (state_.notes > 0)
        edit("Slide", [&, target = notes()](Score& s) { edits::setSlide(s, target, type); });
}

void EditorController::setBend(const std::vector<CurvePoint>& curve)
{
    if (state_.notes > 0)
        edit("Bend", [&, target = notes()](Score& s) { edits::setBend(s, target, curve); }, "bend");
}

void EditorController::setTremoloBar(const std::vector<CurvePoint>& curve)
{
    if (state_.notes > 0)
        edit("Tremolo bar", [&, target = notes()](Score& s) { edits::setTremoloBar(s, target, curve); }, "tremolo bar");
}

void EditorController::setGrace(const std::optional<GraceNote>& grace)
{
    if (state_.notes > 0)
        edit("Grace note", [&, target = notes()](Score& s) { edits::setGrace(s, target, grace); }, "grace");
}

void EditorController::setTrill(int fretsAbove, int denominator)
{
    if (state_.notes > 0)
        edit("Trill", [&, target = notes()](Score& s) { edits::setTrill(s, target, fretsAbove, denominator); });
}

void EditorController::setTremoloPicking(int denominator)
{
    if (state_.notes > 0)
        edit("Tremolo picking", [&, target = notes()](Score& s) { edits::setTremoloPicking(s, target, denominator); });
}

void EditorController::transpose(int semitones)
{
    const auto target = notes();
    auto trial = *score_;
    if (edits::transpose(trial, target, semitones))
        edit("Transpose", [&](Score& s) { edits::transpose(s, target, semitones); });
}

void EditorController::moveNotes(int strings)
{
    const auto target = notes();
    auto trial = *score_;
    if (!edits::moveToString(trial, target, strings))
        return;
    edit("Change string", [&](Score& s) { edits::moveToString(s, target, strings); });
    if (target.stringIndex != edits::NoteTarget::kAllStrings)
        moveByString(strings); // stay on the note
}

juce::Range<int> EditorController::runOrSelection(int endOfRun) const
{
    return hasRange() ? measures() : juce::Range<int>(cursor().measure, endOfRun + 1);
}

void EditorController::addMeasures(int at, int count)
{
    edit(count > 1 ? "Add measures" : "Add measure", [&](Score& s) { edits::insertMeasures(s, at, count); });
}

void EditorController::clearMeasures()
{
    edit("Clear measures", [&, range = measures(), t = cursor().track](Score& s)
         { edits::clearMeasures(s, t, range.getStart(), range.getEnd() - 1); });
}

void EditorController::deleteMeasures()
{
    const auto range = measures();
    edit("Delete measures", [&](Score& s) { edits::deleteMeasures(s, range.getStart(), range.getEnd() - 1); });
    dropRange();
    auto to = cursor();
    to.measure = range.getStart();
    to.beat = 0;
    moveCursor(to, false);
}

void EditorController::setClef(Clef clef)
{
    const auto t = cursor().track;
    const auto range = runOrSelection(edits::endOfClef(*score_, t, cursor().measure));
    edit("Clef", [&](Score& s) { edits::setClef(s, t, range.getStart(), range.getEnd() - 1, clef); });
}

void EditorController::setKeySignature(int fifths, bool minor)
{
    const auto range = runOrSelection(edits::endOfKeySignature(*score_, cursor().measure));
    edit("Key signature", [&](Score& s) { edits::setKeySignature(s, range.getStart(), range.getEnd() - 1, fifths, minor); });
}

void EditorController::setTimeSignature(int numerator, int denominator)
{
    const auto range = runOrSelection(edits::endOfTimeSignature(*score_, cursor().measure));
    edit("Time signature", [&](Score& s)
         { edits::setTimeSignature(s, range.getStart(), range.getEnd() - 1, numerator, denominator); });
}

void EditorController::setTempo(std::optional<double> bpm)
{
    edit("Tempo", [&, m = beats().first.measure](Score& s) { edits::setTempo(s, m, bpm); });
}

void EditorController::setTripletFeel(TripletFeel feel)
{
    const auto range = runOrSelection(edits::endOfTripletFeel(*score_, cursor().measure));
    edit("Triplet feel", [&](Score& s) { edits::setTripletFeel(s, range.getStart(), range.getEnd() - 1, feel); });
}

void EditorController::toggleRepeatOpen()
{
    edit("Repeat start", [m = static_cast<std::size_t>(beats().first.measure)](Score& s)
         { s.measures[m].repeatOpen = !s.measures[m].repeatOpen; });
}

void EditorController::setRepeatClose(int passes)
{
    edit("Repeat end", [&, m = static_cast<std::size_t>(beats().last.measure)](Score& s)
         { s.measures[m].repeatCloseCount = passes; });
}

void EditorController::toggleEnding(int pass)
{
    edit("Alternate ending", [&, range = measures()](Score& s)
    {
        const auto bit = 1u << (pass - 1);
        const auto on = (s.measures[static_cast<std::size_t>(range.getStart())].alternateEndings & bit) == 0;
        for (int m = range.getStart(); m < range.getEnd(); ++m)
        {
            auto& endings = s.measures[static_cast<std::size_t>(m)].alternateEndings;
            endings = on ? endings | bit : endings & ~bit;
        }
    });
}

void EditorController::setLabel(int measure, const juce::String& text)
{
    if (measure < 0 || measure >= static_cast<int>(score_->measures.size()))
        return;
    const auto name = text.trim().toStdString();
    const auto& before = score_->measures[static_cast<std::size_t>(measure)].label;
    if (name != before)
        edit(name.empty() ? "Delete label" : before.empty() ? "Add label" : "Rename label", [&](Score& s)
             { s.measures[static_cast<std::size_t>(measure)].label = name; });
}

std::vector<int> EditorController::labelledMeasures() const
{
    std::vector<int> result;
    for (std::size_t m = 0; m < score_->measures.size(); ++m)
        if (!score_->measures[m].label.empty())
            result.push_back(static_cast<int>(m));
    return result;
}

void EditorController::goToMeasure(int measure)
{
    auto to = cursor();
    to.measure = measure;
    to.beat = 0;
    moveCursor(to, false);
}

int EditorController::labelTarget(int which) const
{
    const auto labels = labelledMeasures();
    if (labels.empty())
        return -1;
    if (std::abs(which) == 2)
        return which < 0 ? labels.front() : labels.back();
    auto target = -1;
    for (const auto m : labels)
    {
        if (which < 0 && m < cursor().measure)
            target = m;
        if (which > 0 && m > cursor().measure)
            return m;
    }
    return target;
}

bool EditorController::canGoToLabel(int which) const
{
    return labelTarget(which) >= 0;
}

void EditorController::goToLabel(int which)
{
    if (const auto target = labelTarget(which); target >= 0)
        goToMeasure(target);
}

void EditorController::addTrack(const edits::TrackProperties& properties)
{
    const auto at = cursor().track + 1;
    edit("Add track", [&](Score& s) { edits::addTrack(s, at, properties); });
    document_.setActiveTrackIndex(at);
}

void EditorController::cloneTrack()
{
    const auto index = cursor().track;
    edit("Clone track", [&](Score& s) { edits::cloneTrack(s, index); });
    document_.setActiveTrackIndex(index + 1);
}

void EditorController::deleteTrack()
{
    if (score_->tracks.size() > 1)
        edit("Delete track", [index = cursor().track](Score& s) { edits::deleteTrack(s, index); });
}

void EditorController::moveTrack(std::size_t from, std::size_t to)
{
    if (from == to || from >= score_->tracks.size() || to >= score_->tracks.size())
        return;
    const auto active = cursor().track;
    edit("Move track", [&](Score& s) { edits::moveTrack(s, from, to); });
    // The same track stays active wherever it went.
    auto now = active;
    if (active == from)
        now = to;
    else if (from < active && active <= to)
        --now;
    else if (to <= active && active < from)
        ++now;
    document_.setActiveTrackIndex(now);
}

void EditorController::setTrackProperties(std::size_t index, const edits::TrackProperties& properties)
{
    edit("Track properties", [&](Score& s) { edits::applyProperties(s.tracks[index], properties); });
}

void EditorController::renameTrack(std::size_t index, const juce::String& name)
{
    if (name.trim().isNotEmpty() && name.toStdString() != score_->tracks[index].name)
        edit("Rename track", [&](Score& s) { s.tracks[index].name = name.trim().toStdString(); });
}

} // namespace toanjam
