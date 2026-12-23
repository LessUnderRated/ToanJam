#include "modules/TimelinePanel.h"

#include <algorithm>
#include <cmath>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kAlignRowHeight = 32;
constexpr int kSectionsHeight = 17;
constexpr int kBarsHeight = 18;
constexpr int kSecondsHeight = 16;
constexpr int kScrollBarHeight = 8;
constexpr float kGripPixels = 5.0f;
constexpr float kDragThreshold = 4.0f;
constexpr int kSamplesPerPoint = 128; // finer than the closest zoom can show

juce::String clockText(double seconds, bool tenths)
{
    const auto total = juce::roundToInt(seconds * 10.0);
    auto text = juce::String(total / 600) + ":" + juce::String(total / 10 % 60).paddedLeft('0', 2);
    return tenths ? text + "." + juce::String(total % 10) : text;
}
} // namespace

// The backing track's outline, read in the background by JUCE's thumbnail thread.
class TimelinePanel::Waveform final : private juce::ChangeListener
{
public:
    explicit Waveform(TimelinePanel& owner) : owner_(owner)
    {
        formats_.registerBasicFormats();
        thumbnail_.addChangeListener(this);
    }

    ~Waveform() override { thumbnail_.removeChangeListener(this); }

    void setFile(const juce::File& file)
    {
        if (file == file_)
            return;
        file_ = file;
        thumbnail_.setSource(file.existsAsFile() ? new juce::FileInputSource(file) : nullptr);
        owner_.repaint(owner_.lanes_.wave);
    }

    bool hasAudio() const { return thumbnail_.getNumChannels() > 0; }
    double length() const { return thumbnail_.getTotalLength(); }

    void draw(juce::Graphics& g, juce::Rectangle<int> area, double from, double to)
    {
        const auto shown = juce::jmin(to, length());
        if (shown <= from)
            return;
        // Past the end of the audio there is nothing to draw, so narrow the area to match.
        area.setWidth(juce::roundToInt(area.getWidth() * (shown - from) / (to - from)));
        const auto gain = 0.95f / juce::jmax(0.1f, thumbnail_.getApproximatePeak());
        for (int channel = 0; channel < thumbnail_.getNumChannels(); ++channel)
            thumbnail_.drawChannel(g, area, from, shown, channel, gain);
    }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override
    {
        if (length() > owner_.axis_.duration())
            owner_.axisChanged();
        owner_.repaint(owner_.lanes_.wave);
    }

    TimelinePanel& owner_;
    juce::AudioFormatManager formats_;
    juce::AudioThumbnailCache cache_ { 2 };
    juce::AudioThumbnail thumbnail_ { kSamplesPerPoint, formats_, cache_ };
    juce::File file_;
};

TimelinePanel::TimelinePanel(SongDocument& document, TransportEngine& transport)
    : ModulePanel(document, transport), toolbar_(document, PanelToolbar::track | PanelToolbar::steps),
      waveform_(std::make_unique<Waveform>(*this))
{
    addAndMakeVisible(toolbar_);
    toolbar_.onStep = [this](int direction) { stepBeat(direction); };

    zoom_.setSliderStyle(juce::Slider::LinearHorizontal);
    zoom_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    zoom_.setRange(0.0, 1.0);
    zoom_.setTitle("Zoom");
    zoom_.setTooltip("Zoom. The mouse wheel over the timeline does the same");
    zoom_.onValueChange = [this]
    {
        // Equal steps of the slider are equal ratios of zoom.
        const auto widest = axis_.duration() / static_cast<double>(axis_.width());
        const auto wanted = widest * std::pow(TimeAxis::kFinestSecPerPixel / widest, zoom_.getValue());
        const auto x = juce::jlimit(0.0f, axis_.width(), playheadX_);
        axis_.zoomAround(x, axis_.secPerPixel() / wanted);
        axisChanged();
    };
    zoomLabel_.setFont(Theme::uiFont(13.0f));
    zoomLabel_.setBorderSize({});
    toolbar_.addTool(zoomLabel_, 34);
    toolbar_.addTool(zoom_, 100);
    for (auto* toggle : { &showWave_, &showNotes_, &showBeats_ })
    {
        toggle->setToggleState(true, juce::dontSendNotification);
        toggle->onClick = [this] { repaint(); };
        toolbar_.addTool(*toggle);
    }
    align_.setTooltip("Drag barlines to line the score up with the recording");
    align_.onClick = [this] { setAligning(align_.getToggleState()); };
    toolbar_.addTool(align_);

    alignHint_.setText("Drag a barline onto the beat you hear. Hold Shift to move the later ones with it, double-click to unpin.",
                       juce::dontSendNotification);
    alignHint_.setMinimumHorizontalScale(0.8f);
    for (auto* label : { &alignHint_, &tapReadout_ })
        label->setFont(Theme::uiFont(13.0f));
    tapReadout_.setJustificationType(juce::Justification::centredRight);
    tapButton_.setTooltip("While the song plays, tap on every beat, starting on the first beat of a bar");
    tapButton_.setTriggeredOnMouseDown(true);
    tapButton_.onClick = [this] { tap(); };
    useTapsButton_.onClick = [this] { useTaps(); };
    clearPinsButton_.onClick = [this]
    { document_.edit("Clear pinned bars", [](Score& score) { score.syncPoints.clear(); }); };
    for (auto* child : std::initializer_list<juce::Component*> { &alignHint_, &tapReadout_, &tapButton_, &useTapsButton_, &clearPinsButton_ })
        alignRow_.addAndMakeVisible(*child);
    addChildComponent(alignRow_);

    scrollBar_.addListener(this);
    addAndMakeVisible(scrollBar_);
    updateTapReadout();
}

TimelinePanel::~TimelinePanel() = default;

void TimelinePanel::setAligning(bool aligning)
{
    align_.setToggleState(aligning, juce::dontSendNotification);
    alignRow_.setVisible(aligning);
    taps_.reset();
    updateTapReadout();
    resized();
    repaint();
}

void TimelinePanel::contentChanged()
{
    loadWaveform();
    collectNotes();
    axisChanged();
    if (!std::exchange(fitted_, true))
        axis_.showAll();
    clearPinsButton_.setEnabled(!document_.score()->syncPoints.empty());
    axisChanged();
}

void TimelinePanel::loadWaveform()
{
    const auto path = document_.song()->backingAudioPath;
    waveform_->setFile(path && !path->empty() ? juce::File(juce::String::fromUTF8(path->c_str())) : juce::File());
}

void TimelinePanel::collectNotes()
{
    noteBars_.clear();
    const auto song = document_.song();
    const auto* track = song->trackAt(document_.activeTrackIndex());
    if (track == nullptr)
        return;

    const auto pitchOf = [track](const Note& note)
    {
        const auto fretted = !track->percussion && note.stringIndex < static_cast<int>(track->tuningMidi.size());
        return fretted ? theory::Neck { track->tuningMidi, track->capo }.pitch(note.stringIndex, note.fret) : note.fret;
    };
    auto lowest = 127;
    auto highest = 0;
    for (const auto& note : track->notes)
    {
        lowest = juce::jmin(lowest, pitchOf(note));
        highest = juce::jmax(highest, pitchOf(note));
    }
    for (const auto& note : track->notes)
        noteBars_.push_back({ static_cast<float>(note.timeSec), static_cast<float>(note.timeSec + note.durationSec),
                              highest > lowest ? static_cast<float>(pitchOf(note) - lowest) / static_cast<float>(highest - lowest) : 0.5f });
}

void TimelinePanel::axisChanged()
{
    const auto& timeline = document_.timeline();
    axis_.setDuration(juce::jmax(transport_.getDurationSec(), waveform_->length(), timeline.empty() ? 0.0 : timeline.back().endSec));
    scrollBar_.setRangeLimits(0.0, axis_.duration(), juce::dontSendNotification);
    scrollBar_.setCurrentRange(axis_.start(), axis_.end() - axis_.start(), juce::dontSendNotification);
    const auto widest = axis_.duration() / static_cast<double>(axis_.width());
    if (widest > TimeAxis::kFinestSecPerPixel)
        zoom_.setValue(std::log(axis_.secPerPixel() / widest) / std::log(TimeAxis::kFinestSecPerPixel / widest),
                       juce::dontSendNotification);
    playheadX_ = axis_.xAt(positionSec());
    repaint();
}

void TimelinePanel::scrollBarMoved(juce::ScrollBar*, double start)
{
    axis_.scrollTo(start);
    axisChanged();
}

void TimelinePanel::repaintAround(float x)
{
    repaint(juce::roundToInt(x) - 7, lanes_.bars.getY(), 14, lanes_.seconds.getBottom() - lanes_.bars.getY());
}

void TimelinePanel::playbackMoved(double positionSec, bool playing)
{
    const auto loop = transport_.getLoopRegion();
    if (loop.startSec != shownLoop_.startSec || loop.endSec != shownLoop_.endSec || loop.enabled != shownLoop_.enabled)
    {
        shownLoop_ = loop;
        repaint();
    }
    if (playing && grip_ == Grip::none && axis_.reveal(positionSec))
    {
        axisChanged();
        return;
    }
    const auto x = axis_.xAt(positionSec);
    if (std::abs(x - playheadX_) < 0.25f)
        return;
    repaintAround(std::exchange(playheadX_, x));
    repaintAround(x);
}

void TimelinePanel::stepBeat(int direction)
{
    const auto song = document_.song();
    const auto now = transport_.getPositionSec();
    const auto& beats = song->beats;
    auto target = now;
    if (direction > 0)
    {
        const auto it = std::find_if(beats.begin(), beats.end(), [=](const BeatMarker& b) { return b.timeSec > now + 0.01; });
        if (it != beats.end())
            target = it->timeSec;
    }
    else
    {
        const auto it = std::find_if(beats.rbegin(), beats.rend(), [=](const BeatMarker& b) { return b.timeSec < now - 0.01; });
        if (it != beats.rend())
            target = it->timeSec;
    }
    transport_.seek(target);
    if (!isPlaying())
        document_.setCursor(cursorAt(document_, target));
    axis_.reveal(target);
    axisChanged();
}

void TimelinePanel::tap()
{
    const auto now = transport_.isPlaying() ? transport_.getPositionSec() : juce::Time::getMillisecondCounterHiRes() * 0.001;
    taps_.tap(now);
    if (taps_.count() == 1)
    {
        // The first tap is a downbeat: take the barline closest to it.
        const auto& timeline = document_.timeline();
        const auto at = transport_.getPositionSec();
        const auto closest = std::min_element(timeline.begin(), timeline.end(), [=](const PlayedMeasure& a, const PlayedMeasure& b)
        { return std::abs(a.startSec - at) < std::abs(b.startSec - at); });
        tapMeasure_ = closest != timeline.end() ? closest->measureIndex : 0;
    }
    updateTapReadout();
}

void TimelinePanel::useTaps()
{
    const auto tapped = taps_.result();
    if (!tapped)
        return;
    editNotes(document_, "Tap tempo", [&](Score& score)
    {
        if (transport_.isPlaying())
            return applyTapTempo(score, document_.timeline(), tapMeasure_, *tapped);
        // Tapped in silence: there is a tempo but no moment to pin.
        auto& header = score.measures[static_cast<std::size_t>(document_.cursor().measure)];
        header.tempoBpm = tapped->beatsPerMinute * beatTicks(header) / kTicksPerQuarter;
        return true;
    });
    taps_.reset();
    updateTapReadout();
}

void TimelinePanel::updateTapReadout()
{
    const auto tapped = taps_.result();
    tapReadout_.setText(tapped ? juce::String(tapped->beatsPerMinute, 1) + " bpm"
                               : (taps_.count() > 0 ? juce::String("Keep tapping") : juce::String()), juce::dontSendNotification);
    useTapsButton_.setEnabled(tapped.has_value());
}

void TimelinePanel::resized()
{
    auto area = getLocalBounds();
    toolbar_.setBounds(area.removeFromTop(PanelToolbar::kHeight));
    if (alignRow_.isVisible())
    {
        alignRow_.setBounds(area.removeFromTop(kAlignRowHeight));
        auto row = alignRow_.getLocalBounds().reduced(10, 4);
        clearPinsButton_.setBounds(row.removeFromRight(86));
        row.removeFromRight(18);
        useTapsButton_.setBounds(row.removeFromRight(86));
        row.removeFromRight(8);
        tapReadout_.setBounds(row.removeFromRight(92));
        row.removeFromRight(4);
        tapButton_.setBounds(row.removeFromRight(56));
        row.removeFromRight(18);
        alignHint_.setBounds(row);
        alignHint_.setBorderSize({});
    }

    scrollBar_.setBounds(area.removeFromBottom(kScrollBarHeight));
    // With the align row open in a low panel the recording matters more than its rulers.
    const auto cramped = area.getHeight() < kSectionsHeight + kBarsHeight + kSecondsHeight + 24;
    lanes_.sections = area.removeFromTop(cramped ? 0 : kSectionsHeight);
    lanes_.bars = area.removeFromTop(kBarsHeight);
    lanes_.seconds = area.removeFromBottom(cramped ? 0 : kSecondsHeight);
    lanes_.wave = area;
    axis_.setWidth(static_cast<float>(getWidth()));
    axisChanged();
}

double TimelinePanel::snapped(double timeSec, const juce::ModifierKeys& mods) const
{
    const auto song = document_.song();
    const auto& beats = song->beats;
    if (mods.isAltDown() || beats.empty())
        return juce::jlimit(0.0, axis_.duration(), timeSec);

    // Bars when zoomed out, single beats when they are far enough apart to aim at.
    const auto bar = 60.0 / juce::jmax(1.0, song->bpmAt(timeSec));
    const auto barsOnly = bar / axis_.secPerPixel() < 10.0;
    auto best = document_.timeline().empty() ? beats.back().timeSec : document_.timeline().back().endSec;
    for (const auto& beat : beats)
        if ((!barsOnly || beat.beatInMeasure == 0) && std::abs(beat.timeSec - timeSec) < std::abs(best - timeSec))
            best = beat.timeSec;
    return best;
}

int TimelinePanel::barlineNear(float x) const
{
    const auto& timeline = document_.timeline();
    const auto it = std::lower_bound(timeline.begin(), timeline.end(), axis_.timeAt(x - kGripPixels),
                                     [](const PlayedMeasure& m, double t) { return m.startSec < t; });
    if (it == timeline.end() || std::abs(axis_.xAt(it->startSec) - x) > kGripPixels)
        return -1;
    // A repeated measure has one pin, set where it is first played.
    const auto first = std::find_if(timeline.begin(), timeline.end(),
                                    [&](const PlayedMeasure& m) { return m.measureIndex == it->measureIndex; });
    return first == it ? static_cast<int>(it - timeline.begin()) : -1;
}

TimelinePanel::Grip TimelinePanel::loopEdgeNear(float x) const
{
    const auto loop = transport_.getLoopRegion();
    if (!loop.isActive())
        return Grip::none;
    const auto toStart = std::abs(axis_.xAt(loop.startSec) - x);
    const auto toEnd = std::abs(axis_.xAt(loop.endSec) - x);
    if (juce::jmin(toStart, toEnd) > kGripPixels)
        return Grip::none;
    return toStart < toEnd ? Grip::loopStart : Grip::loopEnd;
}

void TimelinePanel::mouseMove(const juce::MouseEvent& event)
{
    const auto inside = event.y >= lanes_.sections.getY() && event.y < lanes_.seconds.getBottom();
    const auto bar = inside && align_.getToggleState() ? barlineNear(event.position.x) : -1;
    if (bar != hoverBar_)
    {
        hoverBar_ = bar;
        repaint(lanes_.bars.getUnion(lanes_.wave));
    }
    setMouseCursor(bar >= 0 || (inside && loopEdgeNear(event.position.x) != Grip::none)
                       ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void TimelinePanel::mouseExit(const juce::MouseEvent&)
{
    if (std::exchange(hoverBar_, -1) >= 0)
        repaint(lanes_.bars.getUnion(lanes_.wave));
}

void TimelinePanel::mouseDown(const juce::MouseEvent& event)
{
    if (event.y < lanes_.sections.getY() || event.mods.isPopupMenu())
        return;

    const auto x = event.position.x;
    anchorSec_ = axis_.timeAt(x);
    if (align_.getToggleState())
        if (draggedBar_ = barlineNear(x); draggedBar_ >= 0)
        {
            grip_ = Grip::barline;
            draggedBarSec_ = document_.timeline()[static_cast<std::size_t>(draggedBar_)].startSec;
            mergeId_ = "pin bar " + juce::String(++dragCount_);
            return;
        }
    grip_ = loopEdgeNear(x);
    if (grip_ == Grip::none)
        grip_ = Grip::press;
}

void TimelinePanel::mouseDrag(const juce::MouseEvent& event)
{
    const auto time = axis_.timeAt(event.position.x);
    const auto loop = transport_.getLoopRegion();
    if (grip_ == Grip::press && std::abs(event.position.x - event.mouseDownPosition.x) > kDragThreshold)
        grip_ = Grip::loopNew;

    switch (grip_)
    {
        case Grip::loopNew: setLoop(snapped(anchorSec_, event.mods), snapped(time, event.mods)); break;
        case Grip::loopStart: setLoop(juce::jmin(snapped(time, event.mods), loop.endSec), loop.endSec); break;
        case Grip::loopEnd: setLoop(loop.startSec, juce::jmax(snapped(time, event.mods), loop.startSec)); break;
        case Grip::barline:
        {
            if (!event.mouseWasDraggedSinceMouseDown())
                break;
            const auto measure = document_.timeline()[static_cast<std::size_t>(draggedBar_)].measureIndex;
            draggedBarSec_ = juce::jlimit(0.0, axis_.duration(), time);
            editNotes(document_, "Align bar", [&](Score& score)
            {
                return pinMeasure(score, document_.timeline(), measure, draggedBarSec_, event.mods.isShiftDown());
            }, mergeId_);
            for (const auto& pin : document_.score()->syncPoints)
                if (pin.measureIndex == measure)
                    draggedBarSec_ = pin.audioSec; // held between its neighbours
            repaint();
            break;
        }
        case Grip::press:
        case Grip::none: break;
    }
}

void TimelinePanel::setLoop(double from, double to)
{
    if (from > to)
        std::swap(from, to);
    transport_.setLoopRegion(from, to, true);
    playbackMoved(positionSec(), isPlaying());
}

void TimelinePanel::mouseUp(const juce::MouseEvent&)
{
    if (std::exchange(grip_, Grip::none) == Grip::press)
    {
        const auto time = juce::jlimit(0.0, axis_.duration(), anchorSec_);
        transport_.seek(time);
        if (!isPlaying())
            document_.setCursor(cursorAt(document_, time));
        update(transport_.getPositionSec(), isPlaying());
    }
    if (std::exchange(draggedBar_, -1) >= 0)
        repaint();
}

void TimelinePanel::mouseDoubleClick(const juce::MouseEvent& event)
{
    const auto bar = align_.getToggleState() ? barlineNear(event.position.x) : -1;
    if (bar < 0)
        return;
    const auto measure = document_.timeline()[static_cast<std::size_t>(bar)].measureIndex;
    editNotes(document_, "Unpin bar", [=](Score& score) { return unpinMeasure(score, measure); });
}

void TimelinePanel::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto sideways = std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
    if (sideways || event.mods.isShiftDown())
        axis_.scrollTo(axis_.start() - (sideways ? wheel.deltaX : wheel.deltaY) * (axis_.end() - axis_.start()) * 0.5);
    else
        axis_.zoomAround(event.position.x, std::pow(2.0, wheel.deltaY * 1.6));
    axisChanged();
}

void TimelinePanel::mouseMagnify(const juce::MouseEvent& event, float scaleFactor)
{
    axis_.zoomAround(event.position.x, scaleFactor);
    axisChanged();
}

void TimelinePanel::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.background);
    g.setColour(palette.surface);
    g.fillRect(getLocalBounds().withBottom(lanes_.bars.getBottom()));
    g.fillRect(lanes_.seconds);

    drawGrid(g);
    if (showWave_.getToggleState())
    {
        g.setColour(palette.muted.withAlpha(0.6f));
        waveform_->draw(g, lanes_.wave.reduced(0, 3), axis_.start(), axis_.end());
    }
    if (showNotes_.getToggleState())
        drawNotes(g);
    drawLoop(g);
    drawSections(g);
    drawBarNumbers(g);
    drawSeconds(g);
    drawPlayhead(g);
}

void TimelinePanel::drawGrid(juce::Graphics& g) const
{
    const auto& palette = Theme::of(*this);
    const auto clip = g.getClipBounds();
    const auto from = axis_.timeAt(static_cast<float>(clip.getX() - 2));
    const auto to = axis_.timeAt(static_cast<float>(clip.getRight() + 2));
    const auto wave = lanes_.wave.toFloat();
    const auto line = [&](double time, juce::Colour colour, float top)
    {
        g.setColour(colour);
        g.fillRect(std::round(axis_.xAt(time)), top, 1.0f, wave.getBottom() - top);
    };

    const auto song = document_.song();
    const auto& beats = song->beats;
    if (showBeats_.getToggleState() && beats.size() > 1)
    {
        auto it = std::lower_bound(beats.begin(), beats.end(), from, [](const BeatMarker& b, double t) { return b.timeSec < t; });
        const auto spacing = 60.0 / juce::jmax(1.0, song->bpmAt(axis_.start())) / axis_.secPerPixel();
        const auto strength = static_cast<float>(juce::jlimit(0.0, 1.0, (spacing - 5.0) / 12.0)); // fades out with zoom
        for (; it != beats.end() && it->timeSec < to && strength > 0.0f; ++it)
            if (it->beatInMeasure != 0)
                line(it->timeSec, palette.line.withMultipliedAlpha(strength), wave.getY());
    }

    const auto& timeline = document_.timeline();
    const auto barSpacing = timeline.empty() ? 0.0 : (timeline.back().endSec - timeline.front().startSec)
                                                         / static_cast<double>(timeline.size()) / axis_.secPerPixel();
    const auto strength = static_cast<float>(juce::jlimit(0.25, 1.0, barSpacing / 40.0));
    for (auto it = std::lower_bound(timeline.begin(), timeline.end(), from, [](const PlayedMeasure& m, double t) { return m.startSec < t; });
         it != timeline.end() && it->startSec < to; ++it)
        line(it->startSec, palette.muted.withAlpha(0.6f * strength), static_cast<float>(lanes_.bars.getY()));
    if (!timeline.empty())
        line(timeline.back().endSec, palette.muted, static_cast<float>(lanes_.bars.getY()));
}

void TimelinePanel::drawNotes(juce::Graphics& g) const
{
    const auto clip = g.getClipBounds();
    const auto from = static_cast<float>(axis_.timeAt(static_cast<float>(clip.getX() - 2)));
    const auto to = static_cast<float>(axis_.timeAt(static_cast<float>(clip.getRight() + 2)));
    const auto area = lanes_.wave.toFloat().reduced(0.0f, 5.0f);
    const auto thickness = juce::jlimit(2.0f, 5.0f, area.getHeight() / 24.0f);
    g.setColour(trackColour());
    juce::RectangleList<float> bars;
    for (const auto& bar : noteBars_)
    {
        if (bar.startSec > to)
            break;
        if (bar.endSec < from)
            continue;
        const auto x = axis_.xAt(bar.startSec);
        const auto y = area.getBottom() - thickness - bar.height * (area.getHeight() - thickness);
        bars.addWithoutMerging({ x, y, juce::jmax(1.5f, axis_.xAt(bar.endSec) - x - 1.0f), thickness });
    }
    g.fillRectList(bars);
}

void TimelinePanel::drawLoop(juce::Graphics& g) const
{
    const auto loop = shownLoop_;
    if (!loop.isActive())
        return;
    const auto& palette = Theme::of(*this);
    const auto left = axis_.xAt(loop.startSec);
    const auto right = axis_.xAt(loop.endSec);
    const auto top = static_cast<float>(lanes_.bars.getY());
    const auto bottom = static_cast<float>(lanes_.wave.getBottom());
    g.setColour(palette.accent.withAlpha(0.16f));
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, top, right, bottom));
    g.setColour(palette.accent);
    g.fillRect(left, top, right - left, 2.0f);
    for (const auto edge : { left, right })
    {
        g.fillRect(edge - 1.0f, top, 2.0f, bottom - top);
        g.fillRoundedRectangle(edge - 3.0f, (top + bottom) * 0.5f + 1.0f, 6.0f, 18.0f, 3.0f); // something to grab
    }
}

void TimelinePanel::drawSections(juce::Graphics& g) const
{
    if (lanes_.sections.isEmpty())
        return;
    const auto& palette = Theme::of(*this);
    const auto song = document_.song();
    const auto lane = lanes_.sections.toFloat().reduced(0.0f, 1.0f);
    g.setFont(Theme::uiFont(12.0f));

    // Rocksmith songs carry sections with an end; scores label the measure one starts in.
    std::vector<std::pair<double, juce::String>> labels;
    for (const auto& section : song->sections)
        labels.emplace_back(section.startSec, juce::String::fromUTF8(section.name.c_str()));
    if (labels.empty())
        for (const auto& played : document_.timeline())
            if (const auto& label = document_.score()->measures[static_cast<std::size_t>(played.measureIndex)].label; !label.empty())
                labels.emplace_back(played.startSec, juce::String::fromUTF8(label.c_str()));

    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const auto end = i + 1 < labels.size() ? labels[i + 1].first : axis_.duration();
        const auto area = juce::Rectangle<float>::leftTopRightBottom(axis_.xAt(labels[i].first), lane.getY(),
                                                                     axis_.xAt(end) - 1.0f, lane.getBottom());
        if (area.getRight() < 0.0f || area.getX() > static_cast<float>(getWidth()))
            continue;
        g.setColour(palette.raised);
        g.fillRoundedRectangle(area, 3.0f);
        const auto text = area.withLeft(juce::jmax(0.0f, area.getX())).withTrimmedLeft(6.0f).withTrimmedRight(3.0f);
        g.setColour(palette.text);
        if (text.getWidth() > 14.0f)
            g.drawText(labels[i].second, text, juce::Justification::centredLeft, true);
    }
}

void TimelinePanel::drawBarNumbers(juce::Graphics& g) const
{
    const auto& palette = Theme::of(*this);
    const auto& timeline = document_.timeline();
    const auto lane = lanes_.bars.toFloat();
    const auto aligning = align_.getToggleState();
    g.setFont(Theme::uiFont(12.0f));

    auto lastLabelEnd = -100.0f;
    const auto average = timeline.empty() ? 1.0 : (timeline.back().endSec - timeline.front().startSec)
                                                      / static_cast<double>(timeline.size()) / axis_.secPerPixel();
    auto every = 1;
    for (const auto step : { 1, 2, 4, 8, 16, 32, 64 })
        if (every = step; average * step >= 34.0)
            break;
    for (std::size_t i = 0; i < timeline.size(); ++i)
    {
        const auto x = axis_.xAt(static_cast<int>(i) == draggedBar_ ? draggedBarSec_ : timeline[i].startSec);
        if (x > static_cast<float>(getWidth()))
            break;
        const auto measure = timeline[i].measureIndex;
        const auto pinned = aligning && isPinned(*document_.score(), measure);
        const auto active = aligning && (static_cast<int>(i) == hoverBar_ || static_cast<int>(i) == draggedBar_);
        if (active)
        {
            g.setColour(palette.accent);
            g.fillRect(x - 1.0f, lane.getY(), 2.0f, static_cast<float>(lanes_.wave.getBottom()) - lane.getY());
        }
        if ((pinned || active) && x > -8.0f)
        {
            juce::Path pin;
            pin.addTriangle(x - 6.0f, lane.getBottom() - 9.0f, x + 6.0f, lane.getBottom() - 9.0f, x, lane.getBottom());
            g.setColour(palette.accent);
            g.fillPath(pin);
        }
        if (measure % every != 0 || x < lastLabelEnd || x < -40.0f)
            continue;
        g.setColour(palette.muted);
        g.drawText(juce::String(measure + 1), juce::Rectangle<float>(x + (pinned || active ? 8.0f : 5.0f), lane.getY(), 40.0f, lane.getHeight()),
                   juce::Justification::centredLeft, false);
        lastLabelEnd = x + 26.0f;
    }
}

void TimelinePanel::drawSeconds(juce::Graphics& g) const
{
    if (lanes_.seconds.isEmpty())
        return;
    const auto& palette = Theme::of(*this);
    const auto lane = lanes_.seconds.toFloat();
    const auto step = axis_.rulerStep(64.0f);
    g.setFont(Theme::uiFont(11.0f));
    for (auto i = static_cast<int>(axis_.start() / step); i * step < axis_.end(); ++i)
    {
        const auto x = axis_.xAt(i * step);
        g.setColour(palette.line);
        g.fillRect(x, lane.getY(), 1.0f, lane.getHeight());
        for (int part = 1; part < 5; ++part)
            g.fillRect(axis_.xAt((i + part * 0.2) * step), lane.getY(), 1.0f, 4.0f);
        g.setColour(palette.muted);
        g.drawText(clockText(i * step, step < 1.0), juce::Rectangle<float>(x + 4.0f, lane.getY() + 1.0f, 58.0f, lane.getHeight() - 1.0f),
                   juce::Justification::centredLeft, false);
    }
}

void TimelinePanel::drawPlayhead(juce::Graphics& g) const
{
    const auto top = static_cast<float>(lanes_.bars.getY());
    g.setColour(Theme::of(*this).text);
    g.fillRect(playheadX_ - 0.75f, top, 1.5f, static_cast<float>(lanes_.seconds.getBottom()) - top);
    juce::Path head;
    head.addTriangle(playheadX_ - 5.5f, top, playheadX_ + 5.5f, top, playheadX_, top + 7.0f);
    g.fillPath(head);
}

} // namespace toanjam
