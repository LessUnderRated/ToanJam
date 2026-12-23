#include "editor/ScoreCanvas.h"

#include "scoreview/Rhythm.h"

namespace toanjam
{

namespace
{
constexpr float kSpacePixels = 8.5f; // staff space at 100 %
constexpr float kLeftMargin = 18.0f;
constexpr float kRowPadding = 16.0f; // above and below the active track
constexpr int kTileWidth = 640;
constexpr double kEase = 12.0;

juce::Colour trackColour(const ScoreTrack& track)
{
    return juce::Colour(track.colourArgb).withAlpha(1.0f);
}
} // namespace

ScoreCanvas::ScoreCanvas(EditorController& controller)
    : controller_(controller)
{
    setOpaque(true);
    options_.drumTab = true;
    options_.markIrregular = true;
    options_.numbersAndLabels = false; // the ruler and the label lane have them
    scoreChanged();
}

float ScoreCanvas::scale() const
{
    return kSpacePixels * zoom_;
}

float ScoreCanvas::toX(float layoutX) const
{
    return kLeftMargin + layoutX * scale() - static_cast<float>(scroll_);
}

float ScoreCanvas::toLayoutX(float x) const
{
    return (x - kLeftMargin + static_cast<float>(scroll_)) / scale();
}

double ScoreCanvas::contentWidth() const
{
    return layout_.width * scale() + kLeftMargin * 2.0f + 120.0f;
}

double ScoreCanvas::maximumScroll() const
{
    return juce::jmax(0.0, contentWidth() - getWidth());
}

std::optional<MusicSpan> ScoreCanvas::visibleMusic() const
{
    if (layout_.systems.empty() || getWidth() == 0)
        return {};
    const auto score = controller_.document().score();
    const auto positionAt = [&](float x)
    {
        const auto measure = measureAt(x);
        const auto* slot = layout_.measureSlot(measure);
        const auto share = slot != nullptr ? (toLayoutX(x) - slot->x) / juce::jmax(0.1f, slot->width) : 0.0f;
        return ScorePosition { measure, juce::roundToInt(juce::jlimit(0.0f, 1.0f, share)
                                                         * static_cast<float>(score->measures[static_cast<std::size_t>(measure)].ticks())) };
    };
    return MusicSpan { positionAt(0.0f), positionAt(static_cast<float>(getWidth())) };
}

juce::Range<double> ScoreCanvas::visibleRange() const
{
    return { scroll_, scroll_ + getWidth() };
}

juce::Range<int> ScoreCanvas::rowOf(std::size_t track) const
{
    auto y = kHeaderHeight - verticalScroll_;
    const auto active = controller_.cursor().track;
    const auto activeHeight = juce::jmax(150, juce::roundToInt(layout_.height * scale() + kRowPadding * 2.0f));
    for (std::size_t t = 0; t < track; ++t)
        y += t == active ? activeHeight : kStripHeight;
    return juce::Range<int>::withStartAndLength(y, track == active ? activeHeight : kStripHeight);
}

int ScoreCanvas::contentHeight() const
{
    const auto count = controller_.score().tracks.size();
    return count == 0 ? 0 : rowOf(count - 1).getEnd() + verticalScroll_ - kHeaderHeight;
}

void ScoreCanvas::scrollVerticallyTo(int top)
{
    verticalScroll_ = juce::jlimit(0, juce::jmax(0, contentHeight() - (getHeight() - kHeaderHeight)), top);
    repaint();
    if (onScrolled)
        onScrolled();
}

juce::Rectangle<float> ScoreCanvas::activeArea(juce::Rectangle<float> area) const
{
    const auto top = static_cast<float>(rowOf(controller_.cursor().track).getStart()) + kRowPadding;
    return { toX(area.getX()), top + area.getY() * scale(), area.getWidth() * scale(), area.getHeight() * scale() };
}

void ScoreCanvas::scoreChanged()
{
    options_.activeVoice = controller_.cursor().voice;
    layout_ = layoutScore(controller_.score(), controller_.cursor().track, options_);
    tiles_.clear();
    playheadX_ = -1.0f;
    scrollTo(scroll_);
    selectionChanged();
}

void ScoreCanvas::selectionChanged()
{
    if (options_.activeVoice != controller_.cursor().voice)
    {
        scoreChanged();
        return;
    }
    if (!controller_.transport().isPlaying())
    {
        const auto& at = controller_.cursor();
        const auto area = layout_.beatArea(at.measure, at.voice, at.beat);
        reveal(area.getX(), area.getRight(), false);
    }
    repaint();
}

void ScoreCanvas::reveal(float left, float right, bool centre)
{
    if (getWidth() <= 0)
        return;
    const auto from = kLeftMargin + left * scale(), to = kLeftMargin + right * scale();
    const auto width = static_cast<float>(getWidth());
    if (centre)
        scrollTarget_ = from - width * 0.35f;
    else if (from < scrollTarget_ + 40.0 || to > scrollTarget_ + width - 60.0)
        scrollTarget_ = from - width * 0.3f;
    scrollTarget_ = juce::jlimit(0.0, maximumScroll(), scrollTarget_);
}

void ScoreCanvas::scrollTo(double left)
{
    scroll_ = scrollTarget_ = juce::jlimit(0.0, maximumScroll(), left);
    scrollVerticallyTo(verticalScroll_);
}

void ScoreCanvas::setZoom(float zoom)
{
    zoom = juce::jlimit(0.5f, 2.5f, zoom);
    if (juce::approximatelyEqual(zoom, zoom_))
        return;
    const auto left = toLayoutX(0.0f);
    zoom_ = zoom;
    tiles_.clear();
    scrollTo(kLeftMargin + left * scale());
    if (onZoom)
        onZoom(zoom_);
}

void ScoreCanvas::setNotationVisible(bool visible)
{
    options_.notation = visible;
    options_.tablature = options_.tablature || !visible;
    scoreChanged();
}

void ScoreCanvas::setTablatureVisible(bool visible)
{
    options_.tablature = visible;
    options_.notation = options_.notation || !visible;
    scoreChanged();
}

void ScoreCanvas::updateFrame(double nowSec)
{
    const auto elapsed = juce::jlimit(0.0, 0.1, nowSec - lastFrameSec_);
    lastFrameSec_ = nowSec;
    auto& document = controller_.document();
    auto& transport = controller_.transport();

    const auto position = scorePositionAt(controller_.score(), document.timeline(), transport.getPositionSec());
    const auto x = layout_.tickX(position);
    const auto playing = transport.isPlaying();
    if (std::abs(x - playheadX_) * scale() > 0.4f || playing != wasPlaying_)
    {
        const auto strip = [this](float at) { return juce::Rectangle<int>(juce::roundToInt(toX(at)) - 7, 0, 14, getHeight()); };
        repaint(strip(playheadX_));
        repaint(strip(x));
        playheadX_ = x;
        if (position.measureIndex != playingMeasure_)
        {
            playingMeasure_ = position.measureIndex;
            repaint(0, 0, getWidth(), kRulerHeight);
        }
    }
    wasPlaying_ = playing;
    if (playing && toX(x) > static_cast<float>(getWidth()) * 0.35f)
        reveal(x, x, true);
    else if (playing && toX(x) < 0.0f)
        reveal(x, x, true);

    const auto region = transport.getLoopRegion();
    auto loop = region.enabled ? ticksBetween(document, region.startSec, region.endSec) : std::vector<TickRange>();
    if (loop != loop_)
    {
        loop_ = std::move(loop);
        repaint();
    }

    if (std::abs(scrollTarget_ - scroll_) > 0.4)
    {
        const auto target = scrollTarget_;
        scrollTo(scroll_ + (target - scroll_) * (1.0 - std::exp(-elapsed * kEase)));
        scrollTarget_ = target;
    }
}

int ScoreCanvas::measureAt(float x) const
{
    const auto hit = layout_.hitTest({ toLayoutX(x), 0.0f }, 0);
    return hit ? hit->measure : 0;
}

juce::Range<int> ScoreCanvas::visibleMeasures() const
{
    if (layout_.systems.empty())
        return {};
    return { measureAt(0.0f), measureAt(static_cast<float>(getWidth())) + 1 };
}

ScoreCanvas::Place ScoreCanvas::placeAt(juce::Point<int> point) const
{
    Place place;
    place.measure = measureAt(static_cast<float>(point.x));
    if (point.y < kRulerHeight)
        place.zone = Zone::ruler;
    else if (point.y < kHeaderHeight)
        place.zone = Zone::labels;
    else
        for (std::size_t t = 0; t < controller_.score().tracks.size(); ++t)
            if (rowOf(t).contains(point.y))
            {
                place.zone = t == controller_.cursor().track ? Zone::score : Zone::strip;
                place.track = t;
            }
    return place;
}

SongDocument::Cursor ScoreCanvas::cursorAt(const juce::MouseEvent& e) const
{
    auto at = controller_.cursor();
    const auto top = static_cast<float>(rowOf(at.track).getStart()) + kRowPadding;
    const auto hit = layout_.hitTest({ toLayoutX(e.position.x), (e.position.y - top) / scale() }, at.voice);
    if (!hit)
        return at;
    at.measure = hit->measure;
    at.beat = hit->beat;
    at.stringIndex = hit->stringIndex.value_or(at.stringIndex);
    return at;
}

void ScoreCanvas::mouseDown(const juce::MouseEvent& e)
{
    const auto place = placeAt(e.getPosition());
    dragZone_ = place.zone;
    dragMeasure_ = place.measure;
    if (e.mods.isPopupMenu())
    {
        dragZone_ = Zone::none;
        // Keep a selection that was clicked into; otherwise the click picks what the menu is about.
        const auto measures = controller_.measures();
        if (place.zone == Zone::score && !(controller_.hasRange() && measures.contains(place.measure)))
            controller_.moveCursor(cursorAt(e), false);
        else if (place.zone == Zone::strip)
            controller_.document().setActiveTrackIndex(place.track);
        else if ((place.zone == Zone::ruler || place.zone == Zone::labels) && !measures.contains(place.measure))
            controller_.goToMeasure(place.measure);
        if (onContextMenu)
            onContextMenu(e.getScreenPosition());
        return;
    }

    switch (place.zone)
    {
        case Zone::ruler:
            if (e.mods.isShiftDown())
                controller_.selectMeasures(controller_.measures().getStart(), place.measure);
            else
                controller_.goToMeasure(place.measure);
            break;
        case Zone::labels:
            controller_.goToMeasure(place.measure);
            break;
        case Zone::score:
            controller_.moveCursor(cursorAt(e), e.mods.isShiftDown());
            break;
        case Zone::strip:
        {
            auto to = controller_.cursor();
            to.track = place.track;
            to.measure = place.measure;
            to.beat = 0;
            controller_.moveCursor(to, false);
            break;
        }
        case Zone::none:
            break;
    }
}

void ScoreCanvas::mouseDrag(const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() < 5)
        return;
    if (dragZone_ == Zone::ruler)
    {
        controller_.selectMeasures(dragMeasure_, measureAt(e.position.x));
    }
    else if (dragZone_ == Zone::score)
    {
        auto to = cursorAt(e);
        to.stringIndex = controller_.cursor().stringIndex;
        const auto& at = controller_.cursor();
        if (to.measure != at.measure || to.beat != at.beat || !controller_.hasRange())
            controller_.moveCursor(to, true);
    }

    if (e.x > getWidth() - 30)
        scrollTarget_ = juce::jmin(maximumScroll(), scroll_ + 80.0);
    else if (e.x < 30)
        scrollTarget_ = juce::jmax(0.0, scroll_ - 80.0);
}

void ScoreCanvas::mouseUp(const juce::MouseEvent&)
{
    dragZone_ = Zone::none;
}

void ScoreCanvas::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto place = placeAt(e.getPosition());
    if (place.zone == Zone::score)
        controller_.selectBeat();
    else if (place.zone == Zone::ruler)
        controller_.selectMeasures(place.measure, place.measure);
    else if (place.zone == Zone::labels && onEditLabel)
        onEditLabel(place.measure);
}

void ScoreCanvas::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        setZoom(zoom_ * std::pow(1.4f, wheel.deltaY));
        return;
    }
    if (e.mods.isAltDown())
    {
        scrollVerticallyTo(verticalScroll_ - juce::roundToInt(wheel.deltaY * 200.0f));
        return;
    }
    const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    const auto target = juce::jlimit(0.0, maximumScroll(), scrollTarget_ - static_cast<double>(delta) * 520.0);
    if (wheel.isSmooth)
        scrollTo(target);
    scrollTarget_ = target;
}

void ScoreCanvas::mouseMagnify(const juce::MouseEvent&, float scaleFactor)
{
    setZoom(zoom_ * scaleFactor);
}

juce::Rectangle<int> ScoreCanvas::cursorArea() const
{
    const auto& at = controller_.cursor();
    return activeArea(layout_.stringArea(at.measure, at.voice, at.beat, at.stringIndex)).getSmallestIntegerContainer();
}

const juce::Image& ScoreCanvas::tile(int index, float deviceScale)
{
    const auto pixels = scale() * deviceScale;
    if (!juce::approximatelyEqual(pixels, tileScale_))
    {
        tiles_.clear();
        tileScale_ = pixels;
    }
    auto& image = tiles_[index];
    if (!image.isValid())
    {
        const auto colours = ScoreColours::forTheme(Theme::of(*this));
        const auto width = juce::roundToInt(static_cast<float>(kTileWidth) * deviceScale);
        image = juce::Image(juce::Image::RGB, width, juce::jmax(1, juce::roundToInt(std::ceil((layout_.height * scale() + kRowPadding * 2.0f) * deviceScale))), false);
        juce::Graphics g(image);
        g.fillAll(colours.paper);
        for (const auto& system : layout_.systems)
            paintSystem(g, system, { (kLeftMargin - static_cast<float>(index * kTileWidth)) * deviceScale, kRowPadding * deviceScale },
                        pixels, colours);
    }
    return image;
}

void ScoreCanvas::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.background);
    if (controller_.score().tracks.empty())
        return;

    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(getLocalBounds().withTrimmedTop(kHeaderHeight));
        for (std::size_t t = 0; t < controller_.score().tracks.size(); ++t)
        {
            const auto row = rowOf(t);
            if (row.getEnd() < kHeaderHeight || row.getStart() > getHeight())
                continue;
            if (t == controller_.cursor().track)
                paintActiveTrack(g);
            else
                paintStrip(g, t, { 0, row.getStart(), getWidth(), row.getLength() });
            g.setColour(palette.line);
            g.fillRect(0, row.getEnd() - 1, getWidth(), 1);
        }
    }
    paintLabels(g);
    paintRuler(g);
    paintPlayhead(g);
}

void ScoreCanvas::paintActiveTrack(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto row = rowOf(controller_.cursor().track);
    const auto device = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto left = std::round(scroll_ * device) / device;
    const auto first = static_cast<int>(left) / kTileWidth, last = static_cast<int>(left + getWidth()) / kTileWidth;
    for (int i = first; i <= last; ++i)
        g.drawImageTransformed(tile(i, device), juce::AffineTransform::scale(1.0f / device)
                                                    .translated(static_cast<float>(i * kTileWidth - left), static_cast<float>(row.getStart())));
    std::erase_if(tiles_, [&](const auto& entry) { return entry.first < first - 2 || entry.first > last + 2; });

    const auto band = [&](juce::Rectangle<float> area)
    {
        const auto placed = activeArea(area);
        return juce::Rectangle<float>(placed.getX(), static_cast<float>(row.getStart()), placed.getWidth(), static_cast<float>(row.getLength() - 1));
    };

    const auto measures = visibleMeasures();
    g.setColour(palette.record.withAlpha(0.07f));
    for (int m = measures.getStart(); m < measures.getEnd(); ++m)
        if (layout_.measureSlot(m)->irregular)
            g.fillRect(band(layout_.measureArea(m)));
    g.setColour(palette.accent.withAlpha(0.07f));
    for (const auto& range : loop_)
        g.fillRect(band(layout_.tickArea(range.measure, range.from, range.to)));

    const auto& at = controller_.cursor();
    if (controller_.hasRange())
    {
        g.setColour(palette.accent.withAlpha(0.22f));
        const auto range = controller_.beats();
        for (int m = range.first.measure; m <= range.last.measure; ++m)
        {
            auto area = layout_.measureArea(m);
            if (!controller_.wholeMeasures())
            {
                if (m == range.first.measure)
                    area = area.withLeft(layout_.beatArea(m, range.voice, range.first.beat).getX());
                if (m == range.last.measure)
                    area = area.withRight(layout_.beatArea(m, range.voice, range.last.beat).getRight());
            }
            g.fillRect(band(area));
        }
    }
    else
    {
        g.setColour(palette.accent.withAlpha(0.09f));
        g.fillRect(band(layout_.beatArea(at.measure, at.voice, at.beat)));
    }
    if (!controller_.wholeMeasures() && (layout_.hasTab || !controller_.onEmptyPlace()))
    {
        const auto box = activeArea(layout_.stringArea(at.measure, at.voice, at.beat, at.stringIndex));
        g.setColour(palette.accent.withAlpha(0.18f));
        g.fillRoundedRectangle(box, 3.0f);
        g.setColour(palette.accent);
        g.drawRoundedRectangle(box, 3.0f, 1.5f);
    }
}

void ScoreCanvas::paintStrip(juce::Graphics& g, std::size_t index, juce::Rectangle<int> row)
{
    const auto& palette = Theme::of(*this);
    const auto& track = controller_.score().tracks[index];
    const auto colour = trackColour(track);
    const auto area = row.toFloat().reduced(0.0f, 4.0f).withTrimmedBottom(1.0f);
    const auto strings = juce::jmax(1, static_cast<int>(track.tuningMidi.size()));
    const auto lane = (area.getHeight() - 6.0f) / static_cast<float>(strings);
    const auto measures = visibleMeasures();
    for (int m = measures.getStart(); m < juce::jmin(measures.getEnd(), static_cast<int>(track.measures.size())); ++m)
    {
        const auto* slot = layout_.measureSlot(m);
        if (slot == nullptr)
            continue;
        const auto left = toX(slot->x), right = toX(slot->x + slot->width);
        const auto& voices = track.measures[static_cast<std::size_t>(m)].voices;
        const auto empty = voices[0].beats.empty() && voices[1].beats.empty();
        const auto selected = controller_.wholeMeasures() && controller_.measures().contains(m);
        const juce::Rectangle<float> block(left + 1.0f, area.getY(), right - left - 2.0f, area.getHeight());
        g.setColour(empty ? palette.surface : palette.background.interpolatedWith(colour, 0.2f));
        g.fillRoundedRectangle(block, 3.0f);
        if (selected)
        {
            g.setColour(palette.accent.withAlpha(0.25f));
            g.fillRoundedRectangle(block, 3.0f);
        }

        g.setColour(colour.interpolatedWith(palette.text, 0.15f));
        for (const auto& voice : voices)
        {
            const auto spans = beatSpans(voice);
            for (std::size_t b = 0; b < voice.beats.size(); ++b)
            {
                if (voice.beats[b].isRest() || spans[b].start >= slot->ticks)
                    continue;
                // The same time axis as the score above, so notes line up with it.
                const auto x = toX(layout_.tickX({ m, spans[b].start })) + 2.0f;
                const auto end = juce::jmin(right - 2.0f, toX(layout_.tickX({ m, spans[b].end() })) + 0.5f);
                for (const auto& note : voice.beats[b].notes)
                {
                    const auto line = strings - 1 - juce::jlimit(0, strings - 1, note.stringIndex);
                    g.fillRect(x, area.getY() + 3.5f + lane * static_cast<float>(line), juce::jmax(2.0f, end - x), juce::jmax(1.5f, lane - 1.0f));
                }
            }
        }
    }
}

void ScoreCanvas::paintRuler(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.setColour(palette.surface);
    g.fillRect(0, 0, getWidth(), kRulerHeight);

    g.setColour(palette.accent.withAlpha(0.35f));
    for (const auto& range : loop_)
    {
        const auto area = layout_.tickArea(range.measure, range.from, range.to);
        g.fillRect(juce::Rectangle<float>(toX(area.getX()), kRulerHeight - 4.0f, area.getWidth() * scale(), 3.0f));
    }

    const auto selected = controller_.measures();
    const auto measures = visibleMeasures();
    for (int m = measures.getStart(); m < measures.getEnd(); ++m)
    {
        const auto* slot = layout_.measureSlot(m);
        const auto left = toX(slot->x), right = toX(slot->x + slot->width);
        const auto current = selected.contains(m);
        if (current)
        {
            g.setColour(controller_.hasRange() ? palette.accent.withAlpha(0.3f) : palette.hover);
            g.fillRect(left, 0.0f, right - left, kRulerHeight - 1.0f);
        }
        g.setColour(palette.line);
        g.fillRect(std::round(left), 0.0f, 1.0f, static_cast<float>(kRulerHeight));
        g.setColour(slot->irregular ? palette.record : current || m == playingMeasure_ ? palette.text : palette.muted);
        g.setFont(Theme::uiFont(11.5f, current));
        g.drawText(juce::String(m + 1), juce::Rectangle<float>(left + 6.0f, 0.0f, right - left - 8.0f, kRulerHeight - 1.0f),
                   juce::Justification::centredLeft);
    }
    g.setColour(palette.line);
    g.fillRect(0, kRulerHeight - 1, getWidth(), 1);
}

void ScoreCanvas::paintLabels(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.setColour(palette.background);
    g.fillRect(0, kRulerHeight, getWidth(), kLabelHeight);

    // A label covers its section, up to the next one, and stays readable while scrolling.
    const auto labels = controller_.labelledMeasures();
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const auto left = toX(layout_.measureArea(labels[i]).getX());
        const auto right = i + 1 < labels.size() ? toX(layout_.measureArea(labels[i + 1]).getX())
                                                 : toX(layout_.width);
        if (right < 0.0f || left > static_cast<float>(getWidth()))
            continue;
        const juce::Rectangle<float> band(left + 1.0f, kRulerHeight + 2.0f, right - left - 3.0f, kLabelHeight - 5.0f);
        g.setColour(palette.raised);
        g.fillRoundedRectangle(band, 3.0f);
        g.setColour(palette.accent);
        g.fillRoundedRectangle(band.withWidth(3.0f), 1.5f);
        const auto textLeft = juce::jmax(band.getX() + 9.0f, 8.0f);
        g.setColour(palette.text);
        g.setFont(Theme::uiFont(11.5f, true));
        g.drawText(juce::String::fromUTF8(controller_.score().measures[static_cast<std::size_t>(labels[i])].label.c_str()),
                   band.withLeft(textLeft).withTrimmedRight(4.0f), juce::Justification::centredLeft);
    }
    g.setColour(palette.line);
    g.fillRect(0, kHeaderHeight - 1, getWidth(), 1);
}

void ScoreCanvas::paintPlayhead(juce::Graphics& g)
{
    const auto x = std::round(toX(playheadX_));
    if (playheadX_ < 0.0f || x < -8.0f || x > static_cast<float>(getWidth()) + 8.0f)
        return;
    // At rest the line would only get in the way of the note being edited.
    const auto playing = controller_.transport().isPlaying();
    g.setColour(Theme::of(*this).text.withAlpha(playing ? 0.95f : 0.6f));
    if (playing)
        g.fillRect(x - 0.75f, static_cast<float>(kRulerHeight) - 5.0f, 1.5f, static_cast<float>(getHeight()));
    juce::Path marker;
    marker.addTriangle(x - 5.0f, kRulerHeight - 11.0f, x + 5.0f, kRulerHeight - 11.0f, x, kRulerHeight - 3.0f);
    g.fillPath(marker);
}

void ScoreCanvas::resized()
{
    scrollTo(scroll_);
}

void ScoreCanvas::lookAndFeelChanged()
{
    tiles_.clear();
    repaint();
}

} // namespace toanjam
