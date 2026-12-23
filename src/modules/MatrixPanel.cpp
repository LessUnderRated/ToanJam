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
constexpr double kQuarterWidth = 90.0; // side by side, at 100 %
constexpr double kPlayheadPlace = 0.3; // of the width, while the music glides past
constexpr double kViewEase = 6.0;      // per second
constexpr double kRowsEase = 4.0;
constexpr double kHandsOffMs = 3000.0;

// Auto fit
constexpr double kFitEase = 2.2;      // per second
constexpr double kFitTimeEase = 1.0;
constexpr double kFitMargin = 1.5;    // rows above and below the notes
constexpr double kLeastFitRow = 9.0, kMostFitRow = 44.0;
constexpr double kNoteWidth = 34.0;   // for the shortest note, so that its name can be read
constexpr double kLeastFitQuarter = 55.0, kMostFitQuarter = 210.0;
constexpr double kFitSlack = 0.15;    // smaller changes are not worth the movement
constexpr float kLeastZoom = 0.35f, kMostZoom = 3.0f;

// Cymbals on top, kick at the bottom, like a drum staff.
constexpr std::array kKitRows { 49, 57, 55, 52, 51, 59, 53, 46, 42, 44, 50, 48, 47, 45, 43, 41, 38, 40, 37, 39, 36, 35 };
constexpr std::array kAlwaysShown { 49, 51, 46, 42, 50, 47, 43, 38, 36 };
} // namespace

MatrixPanel::MatrixPanel(SongDocument& document, TransportEngine& transport)
    : ModulePanel(document, transport), toolbar_(document), vblank_(this, [this]
      {
          // In step with the screen, or the music would stutter past.
          if (continuous_ && isShowing() && transport_.isPlaying())
              update(transport_.getPositionSec(), true);
      })
{
    continuousButton_.setTooltip("All bars side by side, gliding past while the song plays");
    continuousButton_.setWantsKeyboardFocus(false);
    continuousButton_.onClick = [this] { setContinuous(continuousButton_.getToggleState()); };
    fitButton_.setTooltip("While the song plays, zoom and scroll to keep all the notes in sight");
    fitButton_.setWantsKeyboardFocus(false);
    fitButton_.onClick = [this] { setAutoFit(fitButton_.getToggleState()); };
    toolbar_.addTool(fitButton_);
    toolbar_.addTool(continuousButton_);
    addAndMakeVisible(toolbar_);
    addChildComponent(timeBar_);
    timeBar_.addListener(this);
    timeBar_.setAutoHide(false);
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

const MeasureHeader& MatrixPanel::headerOf(int measure) const
{
    const auto& measures = document_.score()->measures;
    return measures[static_cast<std::size_t>(juce::jlimit(0, static_cast<int>(measures.size()) - 1, measure))];
}

// ---------------------------------------------------------------- Side by side

void MatrixPanel::setContinuous(bool continuous)
{
    continuousButton_.setToggleState(continuous, juce::dontSendNotification);
    if (continuous == continuous_)
        return;
    continuous_ = continuous;
    resized();
    if (measure_ < static_cast<int>(starts_.size()))
        setViewStart(starts_[static_cast<std::size_t>(measure_)]);
    scrollToNotes();
    repaint();
}

void MatrixPanel::setAutoFit(bool fit)
{
    fitButton_.setToggleState(fit, juce::dontSendNotification);
    if (fit == autoFit_)
        return;
    autoFit_ = fit;
    if (!fit && fit_.quarter > 0.0)
        zoom_ = juce::jlimit(kLeastZoom, kMostZoom, static_cast<float>(fit_.quarter / kQuarterWidth)); // go on from here
    fit_ = fitTarget_ = {};
    resized();
    setViewStart(viewStart_);
    repaint();
}

void MatrixPanel::placeRows(float height)
{
    rowHeight_ = height;
    scrollBar_.setRangeLimits(0.0, static_cast<double>(rows_.size()) * rowHeight_, juce::dontSendNotification);
    scrollBar_.setCurrentRange(scrollBar_.getCurrentRangeStart(), gridArea().getHeight(), juce::dontSendNotification);
    scrollBar_.setSingleStepSize(rowHeight_);
}

bool MatrixPanel::fitRows(double elapsedSec)
{
    const auto height = static_cast<double>(gridArea().getHeight());
    if (height <= 0.0 || rows_.empty() || juce::Time::getMillisecondCounterHiRes() < followRowsAgainMs_)
        return false;
    if (fit_.rowHeight <= 0.0)
        fit_.rowHeight = rowHeight_;
    fit_.centre = (scrollBar_.getCurrentRangeStart() + height * 0.5) / fit_.rowHeight;

    // What is in sight now, which includes what is about to be played.
    auto top = static_cast<int>(rows_.size()), bottom = -1;
    const auto from = viewStart(), to = from + ticksInView();
    const auto shown = measuresInView();
    for (int measure = shown.getStart(); measure <= shown.getEnd() && measure + 1 < static_cast<int>(starts_.size()); ++measure)
        for (const auto other : { false, true })
            for (const auto& note : notesOf(measure, other))
            {
                const auto start = starts_[static_cast<std::size_t>(measure)];
                const auto row = std::find(rows_.begin(), rows_.end(), soundingPitch(*activeTrack(), { note.note.stringIndex, note.note.fret }));
                if (row == rows_.end() || start + note.endTick <= from || start + note.startTick >= to)
                    continue;
                top = juce::jmin(top, static_cast<int>(row - rows_.begin()));
                bottom = juce::jmax(bottom, static_cast<int>(row - rows_.begin()) + 1);
            }
    if (bottom >= 0)
    {
        const auto span = bottom - top + 2.0 * kFitMargin;
        const auto wanted = juce::jlimit(kLeastFitRow, kMostFitRow, height / span);
        const auto centre = (top + bottom) * 0.5;
        const auto half = height * 0.5 / juce::jmax(1.0, fitTarget_.rowHeight);
        const auto fits = top >= fitTarget_.centre - half && bottom <= fitTarget_.centre + half;
        if (fitTarget_.rowHeight <= 0.0 || !fits || wanted > fitTarget_.rowHeight * (1.0 + 2.0 * kFitSlack))
        {
            fitTarget_.rowHeight = wanted;
            fitTarget_.centre = centre;
        }
    }
    if (fitTarget_.rowHeight <= 0.0)
        return false;

    const auto share = 1.0 - std::exp(-elapsedSec * kFitEase);
    const auto before = std::pair { rowHeight_, scrollBar_.getCurrentRangeStart() };
    fit_.rowHeight += (fitTarget_.rowHeight - fit_.rowHeight) * share;
    fit_.centre += (fitTarget_.centre - fit_.centre) * share;
    placeRows(static_cast<float>(fit_.rowHeight));
    scrollBar_.setCurrentRangeStart(fit_.centre * fit_.rowHeight - height * 0.5, juce::dontSendNotification);
    rowsTarget_ = scrollBar_.getCurrentRangeStart();
    return std::abs(before.first - rowHeight_) > 0.001f || std::abs(before.second - rowsTarget_) > 0.05;
}

// Fast passages get more room. Looks at a fixed stretch of music, whatever the zoom shows of it.
void MatrixPanel::fitTime(double now, double elapsedSec)
{
    constexpr double kBehind = 2.0 * kTicksPerQuarter, kAhead = 6.0 * kTicksPerQuarter;
    auto shortest = 0;
    for (std::size_t measure = 0; measure < bars_.size() && measure + 1 < starts_.size(); ++measure)
        if (starts_[measure + 1] > now - kBehind && starts_[measure] < now + kAhead)
            for (const auto& note : bars_[measure].notes)
                if (note.length() >= kTicksPerQuarter / 8)
                    shortest = shortest == 0 ? note.length() : juce::jmin(shortest, note.length());
    if (fit_.quarter <= 0.0)
        fit_.quarter = fitTarget_.quarter = kQuarterWidth * zoom_;
    if (shortest > 0)
    {
        const auto wanted = juce::jlimit(kLeastFitQuarter, kMostFitQuarter, kNoteWidth * kTicksPerQuarter / shortest);
        if (std::abs(wanted / fitTarget_.quarter - 1.0) > kFitSlack)
            fitTarget_.quarter = wanted;
    }
    const auto before = pixelsPerTick();
    fit_.quarter += (fitTarget_.quarter - fit_.quarter) * (1.0 - std::exp(-elapsedSec * kFitTimeEase));
    setViewStart(now - (now - viewStart_) * before / pixelsPerTick()); // grows around the playhead
}

void MatrixPanel::setZoom(float zoom)
{
    zoom_ = juce::jlimit(kLeastZoom, kMostZoom, zoom);
    resized();
    setViewStart(viewStart_);
    repaint();
}

double MatrixPanel::pixelsPerTick() const
{
    return continuous_ ? (fit_.quarter > 0.0 ? fit_.quarter : kQuarterWidth * zoom_) / kTicksPerQuarter
                       : juce::jmax(1.0, static_cast<double>(gridArea().getWidth())) / juce::jmax(1, header().ticks());
}

double MatrixPanel::ticksInView() const { return gridArea().getWidth() / pixelsPerTick(); }

double MatrixPanel::viewStart() const
{
    if (continuous_)
        return viewStart_;
    return measure_ < static_cast<int>(starts_.size()) ? starts_[static_cast<std::size_t>(measure_)] : 0;
}

void MatrixPanel::setViewStart(double tick)
{
    const auto total = starts_.empty() ? 0.0 : static_cast<double>(starts_.back());
    const auto view = ticksInView();
    viewStart_ = juce::jlimit(0.0, juce::jmax(0.0, total - view), tick);
    timeBar_.setRangeLimits(0.0, juce::jmax(total, view), juce::dontSendNotification);
    timeBar_.setCurrentRange(viewStart_, view, juce::dontSendNotification);
    if (continuous_)
        repaint();
}

float MatrixPanel::xOf(int measure, int tick) const
{
    const auto start = measure < static_cast<int>(starts_.size()) ? starts_[static_cast<std::size_t>(juce::jmax(0, measure))] : 0;
    return static_cast<float>(gridArea().getX() + (start + tick - viewStart()) * pixelsPerTick());
}

int MatrixPanel::measureAt(float x) const
{
    if (!continuous_ || starts_.size() < 2)
        return measure_;
    const auto tick = viewStart_ + (x - static_cast<float>(gridArea().getX())) / pixelsPerTick();
    return juce::jlimit(0, static_cast<int>(starts_.size()) - 2,
                        static_cast<int>(std::upper_bound(starts_.begin(), starts_.end(), tick) - starts_.begin()) - 1);
}

juce::Range<int> MatrixPanel::measuresInView() const
{
    const auto grid = gridArea().toFloat();
    return { measureAt(grid.getX()), measureAt(grid.getRight()) };
}

const std::vector<VoiceNote>& MatrixPanel::notesOf(int measure, bool otherVoice) const
{
    static const std::vector<VoiceNote> none;
    if (measure == measure_)
        return otherVoice ? otherVoice_ : notes_;
    if (measure < 0 || measure >= static_cast<int>(bars_.size()))
        return none;
    const auto& bar = bars_[static_cast<std::size_t>(measure)];
    return otherVoice ? bar.otherVoice : bar.notes;
}

MusicSpan MatrixPanel::visibleMusic() const
{
    if (!continuous_ || starts_.size() < 2)
        return { { measure_, 0 }, { measure_, header().ticks() } };
    const auto placeOf = [this](double tick)
    {
        const auto measure = measureAt(static_cast<float>(gridArea().getX() + (tick - viewStart_) * pixelsPerTick()));
        return ScorePosition { measure, juce::jlimit(0, headerOf(measure).ticks(), juce::roundToInt(tick) - starts_[static_cast<std::size_t>(measure)]) };
    };
    return { placeOf(viewStart_), placeOf(viewStart_ + ticksInView()) };
}

void MatrixPanel::reveal(int measure)
{
    if (!continuous_ || pressed_ || measure + 1 >= static_cast<int>(starts_.size()))
        return;
    const auto from = starts_[static_cast<std::size_t>(measure)];
    const auto to = starts_[static_cast<std::size_t>(measure) + 1];
    const auto view = ticksInView();
    if (from < viewStart_ || to > viewStart_ + view)
        setViewStart(from - juce::jmax(0.0, view - (to - from)) * kPlayheadPlace);
}

// Eases after the music, so that starting and small jumps do not jolt; far jumps are cuts.
void MatrixPanel::glide(double now, double elapsedSec)
{
    if (autoFit_)
        fitTime(now, elapsedSec);
    else
        easeRows(elapsedSec);
    if (juce::Time::getMillisecondCounterHiRes() < followAgainMs_)
        return;
    const auto view = ticksInView();
    const auto target = now - view * kPlayheadPlace;
    const auto away = target - viewStart_;
    setViewStart(std::abs(away) > view ? target : viewStart_ + away * (1.0 - std::exp(-elapsedSec * kViewEase)));
}

void MatrixPanel::easeRows(double elapsedSec)
{
    const auto at = scrollBar_.getCurrentRangeStart();
    if (std::abs(rowsTarget_ - at) > 0.25)
        scrollBar_.setCurrentRangeStart(at + (rowsTarget_ - at) * (1.0 - std::exp(-elapsedSec * kRowsEase)), juce::dontSendNotification);
}

void MatrixPanel::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    const auto handsOff = juce::Time::getMillisecondCounterHiRes() + kHandsOffMs;
    if (bar == &timeBar_)
    {
        followAgainMs_ = handsOff;
        setViewStart(newRangeStart);
    }
    else
    {
        followRowsAgainMs_ = handsOff;
        rowsTarget_ = newRangeStart;
    }
    repaint();
}

// ---------------------------------------------------------------- Content

void MatrixPanel::contentChanged()
{
    voice_ = document_.cursor().voice;
    starts_.assign(1, 0);
    for (const auto& measure : document_.score()->measures)
        starts_.push_back(starts_.back() + measure.ticks());
    bars_.clear();
    if (const auto* track = activeTrack())
        for (const auto& measure : track->measures)
            bars_.push_back({ readVoice(measure.voices[static_cast<std::size_t>(voice_)]), readVoice(measure.voices[static_cast<std::size_t>(1 - voice_)]) });
    if (scrolledTrack_ != document_.activeTrackIndex())
        updateRows();
    showMeasure(isPlaying() ? scorePositionAt(*document_.score(), document_.timeline(), positionSec()).measureIndex
                            : document_.cursor().measure);
    if (scrolledTrack_ != document_.activeTrackIndex())
    {
        scrolledTrack_ = document_.activeTrackIndex();
        scrollToNotes();
    }
    setViewStart(viewStart_); // the score may have become shorter
    if (!isPlaying())
        reveal(measure_);
    repaint();
}

void MatrixPanel::showMeasure(int measure)
{
    const auto moved = measure != measure_;
    loadMeasure(measure);
    if (moved)
    {
        scrollToNotes();
        repaint();
    }
}

void MatrixPanel::loadMeasure(int measure)
{
    if (measure != measure_)
        selected_.reset();
    measure_ = measure;
    notes_.clear();
    otherVoice_.clear();
    if (const auto* content = shownMeasure())
    {
        notes_ = readVoice(content->voices[static_cast<std::size_t>(voice_)]);
        otherVoice_ = readVoice(content->voices[static_cast<std::size_t>(1 - voice_)]);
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
        const auto clock = juce::Time::getMillisecondCounterHiRes();
        const auto elapsed = juce::jlimit(0.0, 0.1, (clock - std::exchange(lastFrameMs_, clock)) / 1000.0);
        if (autoFit_ && fitRows(elapsed))
            repaint();
        if (continuous_)
        {
            glide(starts_[static_cast<std::size_t>(measure_)] + position.tick, elapsed);
            playheadX_ = xOf(measure_, position.tick);
            restingSec_.reset();
            repaint(getLocalBounds().withTrimmedTop(PanelToolbar::kHeight));
            return;
        }
        x = std::round(xOf(measure_, position.tick));
    }
    else if (restingSec_ != positionSec)
    {
        // Paused, or moved while paused: stay with the music rather than where the last edit was.
        restingSec_ = positionSec;
        document_.setCursor(cursorAt(document_, positionSec));
        showMeasure(document_.cursor().measure);
        reveal(measure_);
        repaint(); // the cursor column comes back
    }
    if (playing)
        restingSec_.reset();
    if (x == playheadX_)
        return;
    if (playheadX_ < 0.0f)
        repaint(); // the cursor column goes as a whole, not where the playhead passes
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
        .withTrimmedRight(kScrollBarWidth).withTrimmedBottom(continuous_ ? kScrollBarWidth : 0);
}

void MatrixPanel::resized()
{
    toolbar_.setBounds(getLocalBounds().removeFromTop(PanelToolbar::kHeight));
    const auto grid = gridArea();
    scrollBar_.setBounds(grid.getRight(), grid.getY(), kScrollBarWidth, grid.getHeight());
    timeBar_.setVisible(continuous_);
    timeBar_.setBounds(grid.getX(), grid.getBottom(), grid.getWidth(), kScrollBarWidth);
    // A drum kit usually fits whole; a neck's worth of pitches scrolls, about two octaves at a time.
    const auto rowCount = static_cast<float>(juce::jmax<std::size_t>(1, rows_.size()));
    const auto fitting = static_cast<float>(grid.getHeight()) / rowCount;
    const auto percussion = activeTrack() != nullptr && activeTrack()->percussion;
    const auto comfortable = juce::jlimit(kRowHeight, 28.0f, static_cast<float>(grid.getHeight()) / 24.0f);
    rowHeight_ = fitting >= (percussion ? 12.0f : 20.0f) ? juce::jmin(fitting, 30.0f) : comfortable;
    rowHeight_ = juce::jmax(juce::jmin(fitting, 30.0f), juce::jlimit(7.0f, 60.0f, rowHeight_ * zoom_)); // zoomed out, they still fill the panel
    placeRows(fit_.rowHeight > 0.0 ? static_cast<float>(fit_.rowHeight) : rowHeight_);
}

// Brings the measure's notes into view, moving no further than needed.
void MatrixPanel::scrollToNotes()
{
    const auto grid = gridArea();
    if (grid.getHeight() <= 0 || rows_.empty()
        || (isPlaying() && (autoFit_ || juce::Time::getMillisecondCounterHiRes() < followRowsAgainMs_)))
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
    {
        rowsTarget_ = juce::jlimit(0.0, juce::jmax(0.0, static_cast<double>(rowHeight_) * static_cast<double>(rows_.size()) - grid.getHeight()),
                                   (topY + bottomY) * 0.5 - grid.getHeight() * 0.5);
        if (!continuous_ || !isPlaying()) // else it glides there
            scrollBar_.setCurrentRangeStart(rowsTarget_, juce::dontSendNotification);
    }
    else
    {
        rowsTarget_ = view.getStart();
    }
}

juce::Point<float> MatrixPanel::pointFor(int tick, int pitch) const
{
    const auto grid = gridArea().toFloat();
    const auto row = std::find(rows_.begin(), rows_.end(), pitch) - rows_.begin();
    return { xOf(measure_, tick),
             grid.getY() + (static_cast<float>(row) + 0.5f) * rowHeight_
                 - static_cast<float>(scrollBar_.getCurrentRangeStart()) };
}

int MatrixPanel::tickAt(float x) const
{
    return juce::jlimit(0, header().ticks(), juce::roundToInt((x - xOf(measure_, 0)) / pixelsPerTick()));
}

std::optional<int> MatrixPanel::pitchAt(float y) const
{
    const auto row = static_cast<int>(std::floor((y - static_cast<float>(gridArea().getY())
                                                  + static_cast<float>(scrollBar_.getCurrentRangeStart())) / rowHeight_));
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return std::nullopt;
    return rows_[static_cast<std::size_t>(row)];
}

juce::Rectangle<float> MatrixPanel::noteArea(const VoiceNote& note, int measure) const
{
    const auto pitch = soundingPitch(*activeTrack(), { note.note.stringIndex, note.note.fret });
    const auto start = xOf(measure, note.startTick);
    const auto end = xOf(measure, note.endTick);
    return { start + 1.0f, pointFor(0, pitch).y - rowHeight_ * 0.5f + 1.0f, juce::jmax(4.0f, end - start - 2.0f), rowHeight_ - 2.0f };
}

float MatrixPanel::fontSize() const { return juce::jlimit(9.0f, 22.0f, juce::jmax(juce::jmin(12.0f, rowHeight_ * 0.8f), rowHeight_ * 0.7f)); }

int MatrixPanel::snapTicks() const
{
    // Dotted values step by the dot, or most of the measure would be out of reach.
    auto duration = settings_->values().entryDuration;
    const auto dotted = std::exchange(duration.dots, 0) > 0;
    return juce::jmax(1, duration.ticks() / (dotted ? 2 : 1));
}

std::optional<std::size_t> MatrixPanel::noteAt(juce::Point<float> point, int measure) const
{
    const auto& notes = notesOf(measure, false);
    for (std::size_t i = 0; i < notes.size(); ++i)
        if (noteArea(notes[i], measure).expanded(1.0f).contains(point))
            return i;
    return std::nullopt;
}

bool MatrixPanel::onRightEdge(juce::Rectangle<float> area, float x) const
{
    return x > area.getRight() - juce::jmin(kEdgeGrip, area.getWidth() * 0.35f);
}

void MatrixPanel::mouseMove(const juce::MouseEvent& event)
{
    auto pointer = juce::MouseCursor::NormalCursor;
    if (const auto measure = measureAt(event.position.x); const auto index = noteAt(event.position, measure))
        pointer = onRightEdge(noteArea(notesOf(measure, false)[*index], measure), event.position.x) ? juce::MouseCursor::LeftRightResizeCursor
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

    // Side by side, the bar under the mouse becomes the one that is edited.
    pressed_ = true;
    if (const auto measure = measureAt(event.position.x); measure != measure_ || measure != document_.cursor().measure)
    {
        loadMeasure(measure);
        auto target = document_.cursor();
        target.measure = measure;
        target.beat = 0;
        document_.setCursor(target);
    }
    const auto tick = tickAt(event.position.x);
    if (event.position.y < grid.getY())
    {
        selectBeatAt(tick);
        return;
    }

    if (const auto index = noteAt(event.position, measure_))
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
        beginDrag(onRightEdge(noteArea(note), event.position.x) ? Grip::resize : Grip::move, note, std::move(others), tick);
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
    pressed_ = false;
}

void MatrixPanel::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (const auto index = noteAt(event.position, measure_); index && !isPlaying() && measureAt(event.position.x) == measure_)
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
    const auto grid = gridArea();
    if (event.mods.isCommandDown())
    {
        setAutoFit(false); // zooming by hand takes over
        // What is under the mouse stays there.
        const auto x = juce::jlimit(static_cast<float>(grid.getX()), static_cast<float>(grid.getRight()), event.position.x) - static_cast<float>(grid.getX());
        const auto y = juce::jlimit(static_cast<float>(grid.getY()), static_cast<float>(grid.getBottom()), event.position.y) - static_cast<float>(grid.getY());
        const auto tick = viewStart_ + x / pixelsPerTick();
        const auto row = (scrollBar_.getCurrentRangeStart() + y) / rowHeight_;
        setZoom(zoom_ * std::pow(2.0f, wheel.deltaY));
        scrollBar_.setCurrentRangeStart(row * rowHeight_ - y, juce::dontSendNotification);
        rowsTarget_ = scrollBar_.getCurrentRangeStart();
        if (continuous_)
            setViewStart(tick - x / pixelsPerTick());
        repaint();
        return;
    }
    if (continuous_ && (event.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY)))
    {
        const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
        followAgainMs_ = juce::Time::getMillisecondCounterHiRes() + kHandsOffMs;
        setViewStart(viewStart_ - delta * ticksInView() * 0.5);
        return;
    }
    if (grid.withLeft(0).contains(event.getPosition()))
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
        g.reduceClipRegion(grid);
        const auto shown = measuresInView();
        for (int measure = shown.getStart(); measure <= shown.getEnd(); ++measure)
            drawGrid(g, grid, measure);
        for (int measure = shown.getStart(); measure <= shown.getEnd(); ++measure)
            drawNotes(g, measure);
    }
    drawRuler(g, grid);

    if (playheadX_ >= static_cast<float>(grid.getX()) - 1.0f && playheadX_ <= static_cast<float>(grid.getRight()))
    {
        g.setColour(Theme::of(*this).accent);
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
        if (rowHeight_ < 11.0f && pitch % 12 != 0) // too small to read; the Cs keep the place
            continue;
        const auto strong = interval ? interval->semitones == 0 : (!scale && pitch % 12 == 0);
        g.setColour(strong ? palette.text : (scale && !interval ? palette.muted.withMultipliedAlpha(0.55f) : palette.muted));
        g.setFont(Theme::uiFont(fontSize(), strong));
        g.drawText(name, names.withTrimmedLeft(8.0f), juce::Justification::centredLeft, false);
        if (interval)
            g.drawText(interval->name(), names.withTrimmedRight(10.0f), juce::Justification::centredRight, false);
    }
}

void MatrixPanel::drawGrid(juce::Graphics& g, juce::Rectangle<int> grid, int measure) const
{
    const auto& palette = Theme::of(*this);
    const auto& bar = headerOf(measure);
    const auto snap = snapTicks();
    const auto beat = kTicksPerQuarter * 4 / juce::jmax(1, bar.denominator);
    const auto line = [&](int tick, juce::Colour colour)
    {
        g.setColour(colour);
        const auto x = xOf(measure, tick);
        g.fillRect(continuous_ ? x : std::round(x), static_cast<float>(grid.getY()), 1.0f, static_cast<float>(grid.getHeight()));
    };
    constexpr auto closest = 6.0; // pixels between lines
    for (int tick = snap; tick < bar.ticks(); tick += snap)
        if (tick % beat != 0 && snap * pixelsPerTick() >= closest)
            line(tick, palette.line.withMultipliedAlpha(0.6f));
    for (int tick = 0; tick <= bar.ticks(); tick += beat)
        if (beat * pixelsPerTick() >= closest)
            line(tick, palette.muted.withAlpha(0.45f));
    if (continuous_)
    {
        g.setColour(palette.background.interpolatedWith(palette.text, 0.55f));
        for (const auto x : { xOf(measure, 0), xOf(measure, bar.ticks()) })
            g.fillRect(x - 0.75f, static_cast<float>(grid.getY()), 1.5f, static_cast<float>(grid.getHeight()));
    }

    if (const auto* content = shownMeasure(); content != nullptr && playheadX_ < 0.0f && measure == measure_)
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

void MatrixPanel::drawNotes(juce::Graphics& g, int measure) const
{
    const auto& palette = Theme::of(*this);
    const auto colour = trackColour();
    const auto& track = *activeTrack();
    const auto gridLeft = static_cast<float>(gridArea().getX());
    for (const auto& note : notesOf(measure, true))
    {
        g.setColour(colour.withAlpha(0.35f));
        g.drawRoundedRectangle(noteArea(note, measure).reduced(0.5f), 3.0f, 1.0f);
    }
    for (const auto& note : notesOf(measure, false))
    {
        const auto area = noteArea(note, measure);
        if (!g.clipRegionIntersects(area.expanded(3.0f).toNearestIntEdges()))
            continue;
        g.setColour(colour);
        g.fillRoundedRectangle(area, 3.0f);
        if (note.note.tied) // comes in from the measure before
        {
            g.setColour(colour.darker(0.6f));
            g.fillRect(area.withWidth(4.0f));
        }
        if (measure == measure_ && selected_ && note.sameAs(*selected_))
        {
            g.setColour(palette.text);
            g.drawRoundedRectangle(area.expanded(1.0f), 4.0f, 1.5f);
        }
        const auto text = track.percussion ? juce::String()
                                           : labelFor(soundingPitch(track, { note.note.stringIndex, note.note.fret }), {});
        // The name of a long note stays in sight while the note runs out on the left.
        const auto writable = area.withLeft(juce::jmax(area.getX(), gridLeft));
        if (writable.getWidth() > fontSize() * 1.9f && rowHeight_ >= 11.0f)
        {
            g.setColour(colour.contrasting(0.9f));
            g.setFont(Theme::uiFont(fontSize() - 1.0f, true));
            g.drawText(text, writable.withTrimmedLeft(6.0f), juce::Justification::centredLeft, false);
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
    g.saveState();
    g.reduceClipRegion(ruler.withLeft(grid.getX()).withRight(grid.getRight()));
    const auto shown = measuresInView();
    for (int measure = shown.getStart(); measure <= shown.getEnd(); ++measure)
    {
        const auto beat = kTicksPerQuarter * 4 / juce::jmax(1, headerOf(measure).denominator);
        const auto write = [&](const juce::String& text, int tick)
        {
            g.drawText(text, juce::Rectangle<float>(xOf(measure, tick) + 5.0f, static_cast<float>(ruler.getY()), 60.0f, static_cast<float>(kRulerHeight)),
                       juce::Justification::centredLeft, false);
        };
        if (continuous_)
        {
            g.setFont(Theme::uiFont(14.0f, true));
            g.setColour(palette.text);
            // Bars that are narrower than their number take turns.
            const auto width = headerOf(measure).ticks() * pixelsPerTick();
            if (const auto every = juce::jmax(1, static_cast<int>(std::ceil(34.0 / width))); measure % every == 0)
                write(juce::String(measure + 1), 0);
        }
        g.setFont(Theme::uiFont(continuous_ ? 12.0f : 14.0f));
        g.setColour(palette.muted);
        for (int i = continuous_ ? 1 : 0; i * beat < headerOf(measure).ticks() && beat * pixelsPerTick() > 24.0; ++i)
            write(juce::String(i + 1), i * beat);
    }
    g.restoreState();
}

} // namespace toanjam
