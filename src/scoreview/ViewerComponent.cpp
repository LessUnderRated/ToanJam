#include "scoreview/ViewerComponent.h"

#include "scoreview/Pitch.h"

namespace toanjam
{

namespace
{
constexpr int kToolbarHeight = 40;
constexpr float kSpacePixels = 8.0f; // staff space at 100 %
constexpr float kSideMargin = 28.0f;
constexpr float kHeaderHeight = 92.0f;
constexpr float kFooterHeight = 60.0f;
constexpr double kHandsOffSec = 4.0; // after scrolling by hand
constexpr double kEase = 10.0;       // per second
} // namespace

ViewerComponent::ViewerComponent(SongDocument& document, TransportEngine& transport)
    : document_(document), transport_(transport), vblank_(this, [this](double now) { updateFrame(now); })
{
    setOpaque(true);
    trackBox_.setTooltip("Track to read");
    trackBox_.onChange = [this]
    {
        if (trackBox_.getSelectedItemIndex() >= 0)
            document_.setActiveTrackIndex(static_cast<std::size_t>(trackBox_.getSelectedItemIndex()));
    };
    notationButton_.onClick = [this] { setNotationVisible(!options_.notation); };
    tabButton_.onClick = [this] { setTablatureVisible(!options_.tablature); };
    rhythmButton_.onClick = [this] { setRhythmVisible(!options_.rhythm); };
    rhythmButton_.setTooltip("Show note values under the tab while the notation is hidden");
    followButton_.onClick = [this] { setFollowing(!following_); };
    followButton_.setTooltip("Scroll with playback");
    zoomOut_.onClick = [this] { setZoom(zoom_ / 1.15f); };
    zoomIn_.onClick = [this] { setZoom(zoom_ * 1.15f); };
    zoomLabel_.onClick = [this] { setZoom(1.0f); };
    zoomLabel_.setTooltip("Back to 100%");

    notationButton_.setConnectedEdges(juce::Button::ConnectedOnRight);
    tabButton_.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    rhythmButton_.setConnectedEdges(juce::Button::ConnectedOnLeft);
    zoomOut_.setConnectedEdges(juce::Button::ConnectedOnRight);
    zoomLabel_.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    zoomIn_.setConnectedEdges(juce::Button::ConnectedOnLeft);
    for (auto* button : { &notationButton_, &tabButton_, &rhythmButton_, &followButton_, &zoomOut_, &zoomLabel_, &zoomIn_ })
    {
        button->setWantsKeyboardFocus(false);
        addAndMakeVisible(*button);
    }
    trackBox_.setWantsKeyboardFocus(false);
    addAndMakeVisible(trackBox_);
    scrollBar_.setAutoHide(false);
    scrollBar_.addListener(this);
    addAndMakeVisible(scrollBar_);
    document_.addListener(this);
    refreshToolbar();
}

ViewerComponent::~ViewerComponent()
{
    document_.removeListener(this);
}

void ViewerComponent::setZoom(float zoom)
{
    zoom = juce::jlimit(0.5f, 3.0f, zoom);
    if (juce::approximatelyEqual(zoom, zoom_))
        return;
    zoom_ = zoom;
    refreshToolbar();
    invalidateLayout();
}

void ViewerComponent::setNotationVisible(bool visible)
{
    auto options = options_;
    options.notation = visible;
    options.tablature = options.tablature || !visible; // something has to stay
    changeOptions(options);
}

void ViewerComponent::setTablatureVisible(bool visible)
{
    auto options = options_;
    options.tablature = visible;
    options.notation = options.notation || !visible;
    changeOptions(options);
}

void ViewerComponent::setRhythmVisible(bool visible)
{
    auto options = options_;
    options.rhythm = visible;
    changeOptions(options);
}

void ViewerComponent::changeOptions(LayoutOptions options)
{
    options_ = options;
    refreshToolbar();
    invalidateLayout();
}

void ViewerComponent::setFollowing(bool follow)
{
    following_ = follow;
    followedSystem_ = -1;
    followAgainSec_ = 0.0;
    refreshToolbar();
}

void ViewerComponent::refreshToolbar()
{
    trackBox_.clear(juce::dontSendNotification);
    const auto score = document_.score();
    for (std::size_t i = 0; i < score->tracks.size(); ++i)
    {
        const auto name = juce::String::fromUTF8(score->tracks[i].name.c_str());
        trackBox_.addItem(name.isEmpty() ? "Track " + juce::String(i + 1) : name, static_cast<int>(i) + 1);
    }
    trackBox_.setSelectedItemIndex(static_cast<int>(document_.activeTrackIndex()), juce::dontSendNotification);

    notationButton_.setToggleState(options_.notation, juce::dontSendNotification);
    tabButton_.setToggleState(options_.tablature, juce::dontSendNotification);
    rhythmButton_.setToggleState(options_.rhythm && !options_.notation, juce::dontSendNotification);
    rhythmButton_.setEnabled(!options_.notation);
    followButton_.setToggleState(following_, juce::dontSendNotification);
    zoomLabel_.setButtonText(juce::String(juce::roundToInt(zoom_ * 100.0f)) + "%");
}

juce::Rectangle<int> ViewerComponent::pageArea() const
{
    return getLocalBounds().withTrimmedTop(kToolbarHeight).withTrimmedRight(scrollBar_.getWidth());
}

float ViewerComponent::scale() const
{
    // A measure too dense for the window shrinks the page rather than running off it.
    const auto room = static_cast<float>(pageArea().getWidth()) - kSideMargin * 2.0f;
    return layout_.width > 0.0f ? juce::jmin(kSpacePixels * zoom_, room / layout_.width) : kSpacePixels * zoom_;
}

juce::Point<float> ViewerComponent::pageOrigin() const
{
    return { kSideMargin, static_cast<float>(pageArea().getY()) + kHeaderHeight - static_cast<float>(scroll_) };
}

juce::Rectangle<float> ViewerComponent::toScreen(juce::Rectangle<float> area) const
{
    return (area * scale()).translated(pageOrigin().x, pageOrigin().y);
}

void ViewerComponent::invalidateLayout()
{
    layoutValid_ = false;
    repaint();
}

void ViewerComponent::updateLayout()
{
    if (layoutValid_ || pageArea().getWidth() < 100)
        return;

    // Keep whatever is at the top of the page there.
    auto anchor = -1;
    auto offset = 0.0;
    if (!layout_.systems.empty() && scroll_ > kHeaderHeight * 0.5)
        for (const auto& system : layout_.systems)
        {
            const auto top = toScreen({ 0.0f, system.y, 1.0f, system.height });
            if (top.getBottom() > static_cast<float>(pageArea().getY()))
            {
                anchor = system.measures.front().index;
                offset = top.getY() - static_cast<float>(pageArea().getY());
                break;
            }
        }

    layoutValid_ = true;
    options_.width = (static_cast<float>(pageArea().getWidth()) - kSideMargin * 2.0f) / (kSpacePixels * zoom_);
    layout_ = layoutScore(*document_.score(), document_.activeTrackIndex(), options_);
    images_.clear();
    onset_ = { -1 };
    followedSystem_ = -1;

    if (anchor >= 0 && layout_.measureSlot(anchor) != nullptr)
        scroll_ = kHeaderHeight + layout_.measureArea(anchor).getY() * scale() - offset;
    scrollTarget_ = scroll_ = juce::jlimit(0.0, maximumScroll(), scroll_);
    scrollBar_.setRangeLimits(0.0, maximumScroll() + pageArea().getHeight(), juce::dontSendNotification);
    scrollBar_.setCurrentRange(scroll_, pageArea().getHeight(), juce::dontSendNotification);
}

double ViewerComponent::maximumScroll() const
{
    const auto content = kHeaderHeight + layout_.height * scale() + kFooterHeight;
    return juce::jmax(0.0, static_cast<double>(content) - pageArea().getHeight());
}

void ViewerComponent::setScroll(double position)
{
    position = juce::jlimit(0.0, maximumScroll(), position);
    if (juce::approximatelyEqual(position, scroll_))
        return;
    scroll_ = position;
    scrollBar_.setCurrentRange(scroll_, pageArea().getHeight(), juce::dontSendNotification);
    repaint(pageArea());
}

void ViewerComponent::userScrolled()
{
    followAgainSec_ = lastFrameSec_ + kHandsOffSec;
    followedSystem_ = -1;
}

void ViewerComponent::revealMeasure(int measure, bool immediately)
{
    const auto system = layout_.systemOfMeasure(measure);
    if (system < 0 || system == followedSystem_)
        return;
    followedSystem_ = system;
    // Leave the line being played near the top, with what comes next in sight.
    const auto y = kHeaderHeight + layout_.systems[static_cast<std::size_t>(system)].y * scale();
    scrollTarget_ = system == 0 ? 0.0 : juce::jlimit(0.0, maximumScroll(), y - pageArea().getHeight() * 0.22);
    if (immediately)
        setScroll(scrollTarget_);
}

void ViewerComponent::updateFrame(double nowSec)
{
    const auto elapsed = juce::jlimit(0.0, 0.1, nowSec - lastFrameSec_);
    lastFrameSec_ = nowSec;
    if (!isVisible() || getWidth() == 0)
        return;
    updateLayout();
    if (layout_.systems.empty())
        return;

    const auto position = scorePositionAt(*document_.score(), document_.timeline(), transport_.getPositionSec());
    if (const auto* slot = layout_.measureSlot(position.measureIndex))
    {
        TickRange onset { position.measureIndex };
        for (const auto& column : slot->columns)
            if (column.tick <= position.tick + 2)
                onset.from = column.tick;
        if (!(onset == onset_))
        {
            const auto jumped = onset_.measure >= 0 && std::abs(onset.measure - onset_.measure) > 1;
            repaintMarks({ onset_, onset });
            onset_ = onset;
            // A seek brings its target into view even while paused.
            if (following_ && nowSec >= followAgainSec_ && (transport_.isPlaying() || jumped))
                revealMeasure(onset.measure, false);
        }
    }

    const auto loop = transport_.getLoopRegion();
    auto ranges = loop.enabled ? ticksBetween(document_, loop.startSec, loop.endSec) : std::vector<TickRange>();
    if (ranges != loop_)
    {
        loop_ = std::move(ranges);
        repaint(pageArea());
    }

    if (std::abs(scrollTarget_ - scroll_) > 0.5)
        setScroll(scroll_ + (scrollTarget_ - scroll_) * (1.0 - std::exp(-elapsed * kEase)));
    else if (!juce::approximatelyEqual(scroll_, scrollTarget_))
        setScroll(scrollTarget_);

    // Draw the next systems while nothing is happening, so scrolling never waits for them.
    if (const auto top = layout_.hitTest({ 0.0f, static_cast<float>(scroll_ - kHeaderHeight) / scale() }, 0))
    {
        const auto first = layout_.systemOfMeasure(top->measure);
        const auto visible = 2 + static_cast<int>(static_cast<float>(pageArea().getHeight()) / scale() / 12.0f);
        images_.prepareOne(layout_, first - 1, first + visible + 2);
        images_.keepOnly(first - visible, first + visible * 3);
    }
}

std::optional<MusicSpan> ViewerComponent::visibleMusic() const
{
    const auto page = pageArea().toFloat();
    std::optional<MusicSpan> visible;
    for (const auto& system : layout_.systems)
    {
        const auto middle = toScreen({ 0.0f, system.y, 1.0f, system.height }).getCentreY();
        if (middle < page.getY() || middle > page.getBottom() || system.measures.empty())
            continue;
        if (!visible)
            visible = MusicSpan { { system.measures.front().index, 0 }, {} };
        const auto last = system.measures.back().index;
        visible->to = { last, document_.score()->measures[static_cast<std::size_t>(last)].ticks() };
    }
    return visible;
}

void ViewerComponent::repaintMarks(const std::vector<TickRange>& ranges)
{
    for (const auto& range : ranges)
        if (range.measure >= 0)
            repaint(toScreen(layout_.columnArea({ range.measure, range.from }).expanded(1.0f, 1.5f)).getSmallestIntegerContainer());
}

void ViewerComponent::paintHeader(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto score = document_.score();
    const auto& track = score->tracks[document_.activeTrackIndex()];
    auto area = juce::Rectangle<float>(kSideMargin, static_cast<float>(pageArea().getY()) - static_cast<float>(scroll_),
                                       static_cast<float>(pageArea().getWidth()) - kSideMargin * 2.0f, kHeaderHeight - 24.0f)
                    .withTrimmedTop(14.0f);
    if (area.getBottom() < static_cast<float>(pageArea().getY()))
        return;

    g.setColour(palette.text);
    g.setFont(Theme::uiFont(20.0f, true));
    g.drawText(juce::String::fromUTF8(score->title.c_str()), area.removeFromTop(28.0f), juce::Justification::centredLeft);
    g.setFont(Theme::uiFont(13.0f));
    g.setColour(palette.muted);
    const auto line = area.removeFromTop(20.0f);
    g.drawText(juce::String::fromUTF8(score->artist.c_str()), line, juce::Justification::centredLeft);
    g.drawText(juce::String::fromUTF8(track.name.c_str()) + "    " + tuningText(track), line, juce::Justification::centredRight);
}

void ViewerComponent::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    updateLayout();
    if (document_.score()->tracks.empty())
        return;

    const auto page = pageArea();
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(page);
        g.fillAll(palette.background);
        if (page.getY() + kHeaderHeight > static_cast<float>(scroll_))
            paintHeader(g);

        const auto device = g.getInternalContext().getPhysicalPixelScaleFactor();
        images_.setLook(scale(), device, ScoreColours::forTheme(palette));
        const auto clip = g.getClipBounds().toFloat();
        for (std::size_t i = 0; i < layout_.systems.size(); ++i)
        {
            const auto& system = layout_.systems[i];
            const auto area = toScreen({ 0.0f, system.y, system.width, system.height });
            if (area.getBottom() + scale() * 2.0f < clip.getY() || area.getY() - scale() * 2.0f > clip.getBottom())
                continue;
            images_.draw(g, layout_, static_cast<int>(i), area.getPosition());
        }

        const auto band = [&](juce::Rectangle<float> area) { return toScreen(area).expanded(0.0f, scale() * 0.8f); };
        auto regions = loop_;
        if (dragged_)
        {
            regions.clear();
            const auto& [start, end] = *dragged_;
            for (int m = start.measureIndex; m <= end.measureIndex; ++m)
                regions.push_back({ m, m == start.measureIndex ? start.tick : 0, m == end.measureIndex ? end.tick : 1 << 20 });
        }
        g.setColour(palette.accent.withAlpha(0.13f));
        for (const auto& region : regions)
            g.fillRect(band(layout_.tickArea(region.measure, region.from, region.to)));

        if (onset_.measure >= 0)
        {
            const auto beat = band(layout_.columnArea({ onset_.measure, onset_.from }));
            g.setColour(palette.accent.withAlpha(0.28f));
            g.fillRoundedRectangle(beat, 3.0f);
            g.setColour(palette.accent);
            g.fillRect(beat.withWidth(2.0f));
        }
    }

    g.setColour(palette.line);
    g.fillRect(0, kToolbarHeight - 1, getWidth(), 1);
}

void ViewerComponent::resized()
{
    auto bar = getLocalBounds().removeFromTop(kToolbarHeight).reduced(12, 6);
    trackBox_.setBounds(bar.removeFromLeft(juce::jmin(220, bar.getWidth() / 4)));
    bar.removeFromLeft(12);
    notationButton_.setBounds(bar.removeFromLeft(72));
    tabButton_.setBounds(bar.removeFromLeft(52));
    rhythmButton_.setBounds(bar.removeFromLeft(66));
    zoomIn_.setBounds(bar.removeFromRight(30));
    zoomLabel_.setBounds(bar.removeFromRight(56));
    zoomOut_.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(12);
    followButton_.setBounds(bar.removeFromRight(64));
    scrollBar_.setBounds(getLocalBounds().withTrimmedTop(kToolbarHeight).removeFromRight(10));
    invalidateLayout();
}

void ViewerComponent::lookAndFeelChanged()
{
    images_.clear();
    repaint();
}

void ViewerComponent::visibilityChanged()
{
    if (isVisible())
        repaint();
}

std::optional<ViewerComponent::ScoreRegion> ViewerComponent::beatAt(juce::Point<float> point) const
{
    const auto page = (point - pageOrigin()) / scale();
    const auto hit = layout_.hitTest(page, 0);
    if (!hit)
        return {};
    const auto& columns = layout_.measureSlot(hit->measure)->columns;
    std::size_t index = 0;
    while (index + 1 < columns.size() && page.x >= columns[index].right)
        ++index;
    const auto length = document_.score()->measures[static_cast<std::size_t>(hit->measure)].ticks();
    return ScoreRegion { { hit->measure, columns[index].tick },
                         { hit->measure, index + 1 < columns.size() ? columns[index + 1].tick : length } };
}

void ViewerComponent::mouseDown(const juce::MouseEvent& e)
{
    dragged_.reset();
    dragAnchor_.reset();
    if (pageArea().contains(e.getPosition()) && e.mods.isLeftButtonDown())
        dragAnchor_ = beatAt(e.position);
}

void ViewerComponent::mouseDrag(const juce::MouseEvent& e)
{
    const auto here = beatAt(e.position);
    if (!dragAnchor_ || !here || (!dragged_ && e.getDistanceFromDragStart() < 5))
        return;

    const auto backwards = here->start.measureIndex != dragAnchor_->start.measureIndex
                               ? here->start.measureIndex < dragAnchor_->start.measureIndex
                               : here->start.tick < dragAnchor_->start.tick;
    dragged_ = backwards ? ScoreRegion { here->start, dragAnchor_->end } : ScoreRegion { dragAnchor_->start, here->end };
    if (e.mods.isShiftDown()) // whole measures
    {
        dragged_->start.tick = 0;
        dragged_->end.tick = document_.score()->measures[static_cast<std::size_t>(dragged_->end.measureIndex)].ticks();
    }

    // Dragging past the edge brings more music in.
    const auto page = pageArea();
    if (e.y > page.getBottom() - 20)
        scrollTarget_ = juce::jmin(maximumScroll(), scroll_ + 60.0);
    else if (e.y < page.getY() + 20)
        scrollTarget_ = juce::jmax(0.0, scroll_ - 60.0);
    repaint(page);
}

void ViewerComponent::mouseUp(const juce::MouseEvent&)
{
    if (!dragAnchor_)
        return;
    const auto start = nearestTimeOf(document_, dragged_ ? dragged_->start : dragAnchor_->start, transport_.getPositionSec());
    if (dragged_)
        transport_.setLoopRegion(start, timeAtScorePosition(*document_.score(), document_.timeline(), dragged_->end, start), true);
    transport_.seek(start);
    followAgainSec_ = 0.0;
    dragAnchor_.reset();
    dragged_.reset();
    repaint(pageArea());
}

void ViewerComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        setZoom(zoom_ * std::pow(1.4f, wheel.deltaY));
        return;
    }
    const auto delta = static_cast<double>(wheel.deltaY) * -420.0;
    userScrolled();
    scrollTarget_ = juce::jlimit(0.0, maximumScroll(), scrollTarget_ + delta);
    if (wheel.isSmooth)
        setScroll(scrollTarget_);
}

void ViewerComponent::mouseMagnify(const juce::MouseEvent&, float scaleFactor)
{
    setZoom(zoom_ * scaleFactor);
}

void ViewerComponent::scrollBarMoved(juce::ScrollBar*, double newRangeStart)
{
    userScrolled();
    scrollTarget_ = newRangeStart;
    setScroll(newRangeStart);
}

void ViewerComponent::songReplaced()
{
    layout_ = {};
    scroll_ = scrollTarget_ = 0.0;
    refreshToolbar();
    invalidateLayout();
}

void ViewerComponent::songEdited()
{
    refreshToolbar();
    invalidateLayout();
}

void ViewerComponent::activeTrackChanged()
{
    refreshToolbar();
    invalidateLayout();
}

} // namespace toanjam
