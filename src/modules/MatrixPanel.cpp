#include "modules/MatrixPanel.h"

#include <algorithm>
#include <array>

#include "app/Theme.h"
#include "modules/KeyboardView.h"

namespace toanjam
{

namespace
{
constexpr int kNamesWidth = 104;
constexpr int kKeysWidth = 22;
constexpr int kRulerHeight = 24;
constexpr float kRowHeight = 15.0f;
constexpr int kScrollBarWidth = 10;
constexpr float kEdgeGrip = 6.0f;

// Cymbals on top, kick at the bottom, like a drum staff.
constexpr std::array kKitRows { 49, 57, 55, 52, 51, 59, 53, 46, 42, 44, 50, 48, 47, 45, 43, 41, 38, 40, 37, 39, 36, 35 };
constexpr std::array kAlwaysShown { 49, 51, 46, 42, 50, 47, 43, 38, 36 };
} // namespace

MatrixPanel::MatrixPanel(SongDocument& document, TransportEngine& transport)
    : ModulePanel(document, transport), toolbar_(document)
{
    addAndMakeVisible(toolbar_);
    addAndMakeVisible(scrollBar_);
    scrollBar_.addListener(this);
    scrollBar_.setAutoHide(true);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
}

const TrackMeasure* MatrixPanel::shownMeasure() const
{
    const auto* track = activeTrack();
    return track != nullptr && measure_ < static_cast<int>(track->measures.size())
               ? &track->measures[static_cast<std::size_t>(measure_)]
               : nullptr;
}

const MeasureHeader& MatrixPanel::header() const
{
    const auto& measures = document_.score()->measures;
    return measures[static_cast<std::size_t>(juce::jlimit(0, static_cast<int>(measures.size()) - 1, measure_))];
}

void MatrixPanel::contentChanged()
{
    voice_ = document_.cursor().voice;
    if (scrolledTrack_ != document_.activeTrackIndex())
        updateRows();
    showMeasure(isPlaying() ? scorePositionAt(*document_.score(), document_.timeline(), positionSec()).measureIndex
                            : document_.cursor().measure);
    if (scrolledTrack_ != document_.activeTrackIndex())
    {
        scrolledTrack_ = document_.activeTrackIndex();
        scrollToNotes();
    }
    repaint();
}

void MatrixPanel::showMeasure(int measure)
{
    const auto moved = measure != measure_;
    measure_ = measure;
    notes_.clear();
    otherVoice_.clear();
    if (const auto* content = shownMeasure())
    {
        notes_ = readVoice(content->voices[static_cast<std::size_t>(voice_)]);
        otherVoice_ = readVoice(content->voices[static_cast<std::size_t>(1 - voice_)]);
    }
    if (moved)
    {
        selected_.reset();
        scrollToNotes();
        repaint();
    }
    if (selected_ && std::none_of(notes_.begin(), notes_.end(), [&](const VoiceNote& n) { return n.sameAs(*selected_); }))
        selected_.reset();
}

void MatrixPanel::playbackMoved(double positionSec, bool playing)
{
    auto x = -1.0f;
    if (playing)
    {
        const auto position = scorePositionAt(*document_.score(), document_.timeline(), positionSec);
        if (position.measureIndex != measure_)
            showMeasure(position.measureIndex);
        const auto grid = gridArea();
        x = std::round(static_cast<float>(grid.getX())
                       + static_cast<float>(grid.getWidth() * position.tick) / static_cast<float>(juce::jmax(1, header().ticks())));
    }
    else if (restingSec_ != positionSec)
    {
        // Paused, or moved while paused: stay with the music rather than where the last edit was.
        restingSec_ = positionSec;
        document_.setCursor(cursorAt(document_, positionSec));
        showMeasure(document_.cursor().measure);
        repaint(); // the cursor column comes back
    }
    if (playing)
        restingSec_.reset();
    if (x == playheadX_)
        return;
    for (const auto edge : { std::exchange(playheadX_, x), x })
        if (edge >= 0.0f)
            repaint(juce::roundToInt(edge) - 2, PanelToolbar::kHeight, 5, getHeight());
}

void MatrixPanel::updateRows()
{
    rows_.clear();
    const auto* track = activeTrack();
    if (track == nullptr)
        return;
    if (track->percussion)
    {
        std::set<int> used(kAlwaysShown.begin(), kAlwaysShown.end());
        for (const auto& measure : track->measures)
            for (const auto& voice : measure.voices)
                for (const auto& beat : voice.beats)
                    for (const auto& note : beat.notes)
                        used.insert(note.fret);
        for (const auto key : kKitRows)
            if (used.erase(key) > 0)
                rows_.push_back(key);
        rows_.insert(rows_.end(), used.rbegin(), used.rend());
    }
    else if (const auto neck = neckOf(*track); neck.strings() > 0)
    {
        const auto open = neck.openPitches();
        const auto lowest = *std::min_element(open.begin(), open.end());
        for (int pitch = *std::max_element(open.begin(), open.end()) + neck.lastFret(); pitch >= lowest; --pitch)
            rows_.push_back(pitch);
    }
    resized();
}

juce::Rectangle<int> MatrixPanel::gridArea() const
{
    return getLocalBounds().withTrimmedTop(PanelToolbar::kHeight + kRulerHeight).withTrimmedLeft(kNamesWidth)
        .withTrimmedRight(kScrollBarWidth);
}

void MatrixPanel::resized()
{
    toolbar_.setBounds(getLocalBounds().removeFromTop(PanelToolbar::kHeight));
    const auto grid = gridArea();
    scrollBar_.setBounds(grid.getRight(), grid.getY(), kScrollBarWidth, grid.getHeight());
    // A drum kit usually fits whole; a neck's worth of pitches scrolls, about two octaves at a time.
    const auto rowCount = static_cast<float>(juce::jmax<std::size_t>(1, rows_.size()));
    const auto fitting = static_cast<float>(grid.getHeight()) / rowCount;
    const auto percussion = activeTrack() != nullptr && activeTrack()->percussion;
    const auto comfortable = juce::jlimit(kRowHeight, 28.0f, static_cast<float>(grid.getHeight()) / 24.0f);
    rowHeight_ = fitting >= (percussion ? 12.0f : 20.0f) ? juce::jmin(fitting, 30.0f) : comfortable;
    scrollBar_.setRangeLimits(0.0, static_cast<double>(rowCount * rowHeight_), juce::dontSendNotification);
    scrollBar_.setCurrentRange(scrollBar_.getCurrentRangeStart(), grid.getHeight(), juce::dontSendNotification);
    scrollBar_.setSingleStepSize(rowHeight_);
}

// Brings the measure's notes into view, moving no further than needed.
void MatrixPanel::scrollToNotes()
{
    const auto grid = gridArea();
    if (grid.getHeight() <= 0 || rows_.empty())
        return;

    auto top = static_cast<int>(rows_.size());
    auto bottom = -1;
    const auto* track = activeTrack();
    for (const auto& note : notes_)
        if (const auto it = std::find(rows_.begin(), rows_.end(), soundingPitch(*track, { note.note.stringIndex, note.note.fret }));
            it != rows_.end())
        {
            top = juce::jmin(top, static_cast<int>(it - rows_.begin()));
            bottom = juce::jmax(bottom, static_cast<int>(it - rows_.begin()) + 1);
        }
    if (bottom < 0)
    {
        if (scrollBar_.getCurrentRangeStart() > 0.0)
            return;
        top = bottom = static_cast<int>(rows_.size()) * 2 / 3; // around the low positions of the neck
    }

    const auto view = scrollBar_.getCurrentRange();
    const auto topY = static_cast<double>(rowHeight_) * top;
    const auto bottomY = static_cast<double>(rowHeight_) * bottom;
    if (topY < view.getStart() || bottomY > view.getEnd())
        scrollBar_.setCurrentRangeStart((topY + bottomY) * 0.5 - grid.getHeight() * 0.5, juce::dontSendNotification);
}

juce::Point<float> MatrixPanel::pointFor(int tick, int pitch) const
{
    const auto grid = gridArea().toFloat();
    const auto row = std::find(rows_.begin(), rows_.end(), pitch) - rows_.begin();
    return { grid.getX() + grid.getWidth() * static_cast<float>(tick) / static_cast<float>(juce::jmax(1, header().ticks())),
             grid.getY() + (static_cast<float>(row) + 0.5f) * rowHeight_
                 - static_cast<float>(scrollBar_.getCurrentRangeStart()) };
}

int MatrixPanel::tickAt(float x) const
{
    const auto grid = gridArea().toFloat();
    const auto ticks = header().ticks();
    return juce::jlimit(0, ticks, juce::roundToInt((x - grid.getX()) / juce::jmax(1.0f, grid.getWidth()) * static_cast<float>(ticks)));
}

std::optional<int> MatrixPanel::pitchAt(float y) const
{
    const auto row = static_cast<int>(std::floor((y - static_cast<float>(gridArea().getY())
                                                  + static_cast<float>(scrollBar_.getCurrentRangeStart())) / rowHeight_));
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return std::nullopt;
    return rows_[static_cast<std::size_t>(row)];
}

juce::Rectangle<float> MatrixPanel::noteArea(const VoiceNote& note) const
{
    const auto pitch = soundingPitch(*activeTrack(), { note.note.stringIndex, note.note.fret });
    const auto start = pointFor(note.startTick, pitch);
    const auto end = pointFor(note.endTick, pitch);
    return { start.x + 1.0f, start.y - rowHeight_ * 0.5f + 1.0f, juce::jmax(4.0f, end.x - start.x - 2.0f), rowHeight_ - 2.0f };
}

float MatrixPanel::fontSize() const { return juce::jlimit(12.0f, 17.0f, rowHeight_ * 0.7f); }

int MatrixPanel::snapTicks() const
{
    // Dotted values step by the dot, or most of the measure would be out of reach.
    auto duration = settings_->values().entryDuration;
    const auto dotted = std::exchange(duration.dots, 0) > 0;
    return juce::jmax(1, duration.ticks() / (dotted ? 2 : 1));
}

std::optional<std::size_t> MatrixPanel::noteAt(juce::Point<float> point) const
{
    for (std::size_t i = 0; i < notes_.size(); ++i)
        if (noteArea(notes_[i]).expanded(1.0f).contains(point))
            return i;
    return std::nullopt;
}

bool MatrixPanel::onRightEdge(const VoiceNote& note, float x) const
{
    const auto area = noteArea(note);
    return x > area.getRight() - juce::jmin(kEdgeGrip, area.getWidth() * 0.35f);
}

void MatrixPanel::mouseMove(const juce::MouseEvent& event)
{
    auto pointer = juce::MouseCursor::NormalCursor;
    if (const auto index = noteAt(event.position))
        pointer = onRightEdge(notes_[*index], event.position.x) ? juce::MouseCursor::LeftRightResizeCursor
                                                                : juce::MouseCursor::PointingHandCursor;
    setMouseCursor(pointer);
}

void MatrixPanel::beginDrag(Grip grip, const VoiceNote& note, std::vector<VoiceNote> others, int grabTick)
{
    drag_ = { grip, note, std::move(others), {}, grabTick, "matrix " + juce::String(++dragCount_) };
    if (const auto* content = shownMeasure())
        drag_.voice = content->voices[static_cast<std::size_t>(voice_)];
}

void MatrixPanel::mouseDown(const juce::MouseEvent& event)
{
    drag_ = {};
    const auto grid = gridArea().toFloat();
    if (isPlaying() || activeTrack() == nullptr || event.position.x < grid.getX() || event.position.x > grid.getRight())
        return;

    const auto tick = tickAt(event.position.x);
    if (event.position.y < grid.getY())
    {
        selectBeatAt(tick);
        return;
    }

    if (const auto index = noteAt(event.position))
    {
        const auto note = notes_[*index];
        selected_ = note;
        repaint();
        if (event.mods.isPopupMenu())
        {
            deleteNote(note);
            return;
        }
        auto others = notes_;
        others.erase(others.begin() + static_cast<std::ptrdiff_t>(*index));
        beginDrag(onRightEdge(note, event.position.x) ? Grip::resize : Grip::move, note, std::move(others), tick);
        return;
    }

    const auto pitch = pitchAt(event.position.y);
    if (!pitch || event.mods.isPopupMenu())
        return;

    VoiceNote note;
    note.startTick = juce::jmin(tick, header().ticks() - 1) / snapTicks() * snapTicks();
    note.endTick = juce::jmin(header().ticks(), note.startTick + settings_->values().entryDuration.ticks());
    // Inside a tuplet the grid lines up with nothing; take over the beat that is there.
    if (const auto* content = shownMeasure())
    {
        auto start = 0;
        for (const auto& beat : content->voices[static_cast<std::size_t>(voice_)].beats)
        {
            const auto end = start + beat.duration.ticks();
            if (tick >= start && tick < end && start % snapTicks() != 0 && beat.duration.tupletNotes != 1)
            {
                note.startTick = start;
                note.endTick = end;
            }
            start = end;
        }
    }
    note.note.fret = *pitch;
    note.note.stringIndex = -1;
    beginDrag(Grip::create, note, notes_, tick);
    if (!putNote(note, "Add note"))
        drag_ = {};
    else
        drag_.note = *selected_;
}

void MatrixPanel::mouseDrag(const juce::MouseEvent& event)
{
    if (drag_.grip == Grip::none || !event.mouseWasDraggedSinceMouseDown())
        return;

    auto note = drag_.note;
    const auto snap = snapTicks();
    const auto tick = tickAt(event.position.x);
    if (drag_.grip == Grip::move)
    {
        const auto moved = tick - drag_.grabTick;
        const auto start = std::abs(moved) < snap / 3 ? note.startTick
                                                      : juce::roundToInt(static_cast<double>(note.startTick + moved) / snap) * snap;
        note.startTick = juce::jlimit(0, juce::jmax(0, header().ticks() - note.length()), start);
        note.endTick = note.startTick + drag_.note.length();
        const StringFret from { drag_.note.note.stringIndex, drag_.note.note.fret };
        if (const auto pitch = pitchAt(event.position.y); pitch && *pitch != soundingPitch(*activeTrack(), from))
        {
            note.note.fret = *pitch;
            note.note.stringIndex = -1;
        }
        putNote(note, "Move note");
    }
    else
    {
        const auto end = juce::roundToInt(static_cast<double>(tick) / snap) * snap;
        note.endTick = juce::jlimit(juce::jmin(header().ticks(), note.startTick + snap), header().ticks(), end);
        if (drag_.grip == Grip::create)
            note.endTick = juce::jmax(note.endTick, drag_.note.endTick);
        putNote(note, drag_.grip == Grip::create ? "Add note" : "Resize note");
    }
}

void MatrixPanel::mouseUp(const juce::MouseEvent&)
{
    if (drag_.grip != Grip::none && selected_)
        selectBeatAt(selected_->startTick);
    drag_ = {};
}

void MatrixPanel::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (const auto index = noteAt(event.position); index && !isPlaying())
    {
        drag_ = {};
        deleteNote(notes_[*index]);
    }
}

bool MatrixPanel::putNote(VoiceNote note, const juce::String& name)
{
    if (selected_ && note.sameAs(*selected_))
        return true;

    // stringIndex -1 stands for a pitch that still needs a string.
    const auto& track = *activeTrack();
    std::vector<int> busy;
    for (const auto& other : drag_.others)
        if (other.startTick < note.endTick && note.startTick < other.endTick)
            busy.push_back(other.note.stringIndex);
    auto string = note.note.stringIndex;
    if (string < 0 || std::find(busy.begin(), busy.end(), string) != busy.end())
    {
        const auto pitch = string < 0 ? note.note.fret : soundingPitch(track, { string, note.note.fret });
        const auto near = drag_.grip == Grip::create ? handPosition(drag_.voice) : drag_.note.note.fret;
        auto position = findPosition(track, pitch, busy, near);
        if (!position)
            position = findPosition(track, pitch, {}, near); // cuts the note that is in the way
        if (!position)
            return false;
        note.note.stringIndex = position->stringIndex;
        note.note.fret = position->fret;
    }

    auto voice = drag_.voice;
    auto notes = drag_.others;
    placeNote(notes, note);
    if (!writeVoice(voice, std::move(notes), header()))
        return false;

    selected_ = note;
    document_.edit(name, [&](Score& score)
    {
        auto& target = score.tracks[document_.activeTrackIndex()];
        target.measures[static_cast<std::size_t>(measure_)].voices[static_cast<std::size_t>(voice_)] = voice;
        dropBrokenTies(target, measure_, voice_);
    }, drag_.mergeId);
    selected_ = note; // the edit's own refresh may have dropped it while the old notes were shown
    return true;
}

void MatrixPanel::deleteNote(const VoiceNote& note)
{
    editNotes(document_, "Delete note", [&](Score& score)
    {
        auto& track = score.tracks[document_.activeTrackIndex()];
        auto& voice = track.measures[static_cast<std::size_t>(measure_)].voices[static_cast<std::size_t>(voice_)];
        auto notes = readVoice(voice);
        std::erase_if(notes, [&](const VoiceNote& other) { return other.sameAs(note); });
        if (!writeVoice(voice, std::move(notes), score.measures[static_cast<std::size_t>(measure_)]))
            return false;
        dropBrokenTies(track, measure_, voice_);
        return true;
    });
}

void MatrixPanel::selectBeatAt(int tick)
{
    const auto* content = shownMeasure();
    if (content == nullptr)
        return;
    auto target = document_.cursor();
    target.measure = measure_;
    target.beat = 0;
    auto start = 0;
    const auto& beats = content->voices[static_cast<std::size_t>(voice_)].beats;
    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        if (tick >= start)
            target.beat = static_cast<int>(i);
        start += beats[i].duration.ticks();
    }
    if (selected_)
        target.stringIndex = selected_->note.stringIndex;
    document_.setCursor(target);
}

bool MatrixPanel::keyPressed(const juce::KeyPress& key)
{
    if ((key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) || !selected_ || isPlaying())
        return false;
    deleteNote(*selected_);
    return true;
}

void MatrixPanel::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (gridArea().withLeft(0).contains(event.getPosition()))
        scrollBar_.mouseWheelMove(event, wheel);
}

void MatrixPanel::paint(juce::Graphics& g)
{
    ModulePanel::paint(g);
    if (activeTrack() == nullptr || rows_.empty())
        return;

    const auto grid = gridArea();
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(grid.withLeft(0));
        drawRows(g, grid);
        drawNotes(g);
    }
    drawRuler(g, grid);

    if (playheadX_ >= 0.0f)
    {
        g.setColour(Theme::of(*this).text);
        g.fillRect(playheadX_ - 1.0f, static_cast<float>(PanelToolbar::kHeight), 2.0f, static_cast<float>(getHeight()));
    }
}

void MatrixPanel::drawRows(juce::Graphics& g, juce::Rectangle<int> grid) const
{
    const auto& palette = Theme::of(*this);
    const auto& values = settings_->values();
    const auto percussion = activeTrack()->percussion;
    const auto scale = percussion ? std::nullopt : values.scale();
    const auto key = header().keySignature;

    for (std::size_t i = 0; i < rows_.size(); ++i)
    {
        const auto pitch = rows_[i];
        const auto centre = pointFor(0, pitch).y;
        const auto row = juce::Rectangle<float>(0.0f, centre - rowHeight_ * 0.5f, static_cast<float>(grid.getRight()), rowHeight_);
        if (!g.clipRegionIntersects(row.toNearestIntEdges()))
            continue;

        const auto black = !percussion && KeyboardGeometry::isBlack(pitch);
        const auto interval = scale ? scale->intervalOf(pitch) : std::nullopt;
        auto fill = black || (percussion && i % 2 == 1) ? palette.background : palette.surface;
        if (interval)
            fill = palette.surface.interpolatedWith(palette.accent, interval->semitones == 0 ? 0.30f : 0.13f);
        else if (scale)
            fill = palette.background;
        g.setColour(fill);
        g.fillRect(row.withLeft(static_cast<float>(grid.getX())));
        g.setColour(palette.line.withMultipliedAlpha(0.45f));
        g.fillRect(row.withTop(row.getBottom() - 1.0f).withLeft(static_cast<float>(grid.getX())));

        auto names = row.withWidth(static_cast<float>(grid.getX()));
        if (percussion)
        {
            g.setColour(palette.text);
            g.setFont(Theme::uiFont(juce::jmin(14.0f, fontSize())));
            g.drawText(theory::drumName(pitch), names.withTrimmedLeft(10.0f).withTrimmedRight(6.0f), juce::Justification::centredLeft, true);
            continue;
        }
        // A sliver of keyboard keeps the eye oriented.
        const auto keys = names.removeFromLeft(kKeysWidth);
        g.setColour(juce::Colour(0xffe9e8e4));
        g.fillRect(keys);
        if (black)
        {
            g.setColour(juce::Colour(0xff1c1e23));
            g.fillRect(keys.withTrimmedRight(7.0f).reduced(0.0f, 1.0f));
            g.setColour(juce::Colour(0xff9b9c9f));
            g.fillRect(keys.getX(), keys.getCentreY() - 0.5f, keys.getWidth(), 1.0f);
        }
        else if (pitch % 12 == 0 || pitch % 12 == 5)
        {
            g.setColour(juce::Colour(0xff9b9c9f));
            g.fillRect(keys.withTop(keys.getBottom() - 1.0f));
        }
        const auto spelled = scale ? scale->spell(pitch) : std::nullopt;
        const auto name = spelled ? theory::pitchName(pitch, *spelled, values.middleCOctave)
                                  : theory::pitchName(pitch, key, values.middleCOctave);
        const auto strong = interval ? interval->semitones == 0 : (!scale && pitch % 12 == 0);
        g.setColour(strong ? palette.text : (scale && !interval ? palette.muted.withMultipliedAlpha(0.55f) : palette.muted));
        g.setFont(Theme::uiFont(fontSize(), strong));
        g.drawText(name, names.withTrimmedLeft(8.0f), juce::Justification::centredLeft, false);
        if (interval)
            g.drawText(interval->name(), names.withTrimmedRight(10.0f), juce::Justification::centredRight, false);
    }

    const auto& bar = header();
    const auto snap = snapTicks();
    const auto beat = kTicksPerQuarter * 4 / juce::jmax(1, bar.denominator);
    const auto line = [&](int tick, juce::Colour colour)
    {
        g.setColour(colour);
        g.fillRect(std::round(pointFor(tick, 0).x), static_cast<float>(grid.getY()), 1.0f, static_cast<float>(grid.getHeight()));
    };
    for (int tick = snap; tick < bar.ticks(); tick += snap)
        if (tick % beat != 0)
            line(tick, palette.line.withMultipliedAlpha(0.6f));
    for (int tick = 0; tick <= bar.ticks(); tick += beat)
        line(tick, palette.muted.withAlpha(0.45f));

    if (const auto* content = shownMeasure(); content != nullptr && playheadX_ < 0.0f)
    {
        const auto& voice = content->voices[static_cast<std::size_t>(voice_)];
        const auto at = document_.cursor().beat;
        const auto start = startTickOf(voice, at);
        const auto end = at < static_cast<int>(voice.beats.size()) ? startTickOf(voice, at + 1) : bar.ticks();
        g.setColour(palette.accent.withAlpha(0.12f));
        g.fillRect(juce::Rectangle<float>(pointFor(start, 0).x, static_cast<float>(grid.getY()),
                                          pointFor(end, 0).x - pointFor(start, 0).x, static_cast<float>(grid.getHeight())));
    }
}

void MatrixPanel::drawNotes(juce::Graphics& g) const
{
    const auto& palette = Theme::of(*this);
    const auto colour = trackColour();
    const auto& track = *activeTrack();
    for (const auto& note : otherVoice_)
    {
        g.setColour(colour.withAlpha(0.35f));
        g.drawRoundedRectangle(noteArea(note).reduced(0.5f), 3.0f, 1.0f);
    }
    for (const auto& note : notes_)
    {
        const auto area = noteArea(note);
        if (!g.clipRegionIntersects(area.expanded(3.0f).toNearestIntEdges()))
            continue;
        g.setColour(colour);
        g.fillRoundedRectangle(area, 3.0f);
        if (note.note.tied) // comes in from the measure before
        {
            g.setColour(colour.darker(0.6f));
            g.fillRect(area.withWidth(4.0f));
        }
        if (selected_ && note.sameAs(*selected_))
        {
            g.setColour(palette.text);
            g.drawRoundedRectangle(area.expanded(1.0f), 4.0f, 1.5f);
        }
        const auto text = track.percussion ? juce::String()
                                           : labelFor(soundingPitch(track, { note.note.stringIndex, note.note.fret }), {});
        if (area.getWidth() > 24.0f)
        {
            g.setColour(colour.contrasting(0.9f));
            g.setFont(Theme::uiFont(fontSize() - 1.0f, true));
            g.drawText(text, area.withTrimmedLeft(6.0f), juce::Justification::centredLeft, false);
        }
    }
}

void MatrixPanel::drawRuler(juce::Graphics& g, juce::Rectangle<int> grid) const
{
    const auto& palette = Theme::of(*this);
    const auto ruler = juce::Rectangle<int>(0, PanelToolbar::kHeight, getWidth(), kRulerHeight);
    g.setColour(palette.surface);
    g.fillRect(ruler);
    g.setColour(palette.line);
    g.fillRect(ruler.withTop(ruler.getBottom() - 1));

    g.setFont(Theme::uiFont(14.0f, true));
    g.setColour(palette.text);
    g.drawText("Bar " + juce::String(measure_ + 1), ruler.withWidth(grid.getX()).withTrimmedLeft(10), juce::Justification::centredLeft, false);
    g.setFont(Theme::uiFont(14.0f));
    g.setColour(palette.muted);
    const auto beat = kTicksPerQuarter * 4 / juce::jmax(1, header().denominator);
    for (int i = 0; i * beat < header().ticks(); ++i)
        g.drawText(juce::String(i + 1), juce::roundToInt(pointFor(i * beat, 0).x) + 5, ruler.getY(), 30, kRulerHeight,
                   juce::Justification::centredLeft, false);
}

} // namespace toanjam
