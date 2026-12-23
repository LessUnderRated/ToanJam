#include "sheet/SheetComponent.h"

#include <algorithm>
#include <cmath>

#include "scoreview/Pitch.h"
#include "tools/FretDiagram.h"

namespace toanjam
{

namespace
{
constexpr int kToolbarHeight = 40;
constexpr float kSideMargin = 28.0f;
constexpr float kPageHeader = 84.0f;
constexpr float kPageFooter = 80.0f;
constexpr float kTabScale = 9.0f; // pixels per staff space at 100 %
constexpr float kBlockGap = 34.0f;
constexpr double kHandsOff = 4.0; // seconds, after scrolling by hand
constexpr double kEasing = 10.0;  // per second

// Of a chord chart, at 100 %
constexpr float kLabelRow = 30.0f;
constexpr float kDiagramWidth = 78.0f;
constexpr float kDiagramHeight = 104.0f;
constexpr float kDiagramName = 20.0f;
constexpr float kBarHeight = 104.0f;
constexpr float kNameRow = 30.0f;
constexpr float kArrowHeight = 34.0f;
constexpr float kLeastBarWidth = 190.0f;
constexpr float kBarInset = 16.0f;

// The measures of one part as a score of their own, so that the engraver can set them.
std::shared_ptr<const Score> excerptOf(const Score& score, std::size_t track, int first, int last)
{
    auto excerpt = std::make_shared<Score>();
    excerpt->initialTempoBpm = score.tempoAt(first);
    excerpt->measures.assign(score.measures.begin() + first, score.measures.begin() + last + 1);
    const auto& source = score.tracks[track];
    ScoreTrack part;
    part.name = source.name;
    part.role = source.role;
    part.tuningMidi = source.tuningMidi;
    part.capo = source.capo;
    part.percussion = source.percussion;
    part.measures.assign(source.measures.begin() + first, source.measures.begin() + last + 1);
    excerpt->tracks.push_back(std::move(part));
    return excerpt;
}

FretDiagram diagramOf(const SheetChord& chord, bool leftHanded)
{
    FretDiagram diagram;
    diagram.strings = static_cast<int>(chord.frets.size());
    diagram.leftHanded = leftHanded;
    auto lowest = 99, highest = 0;
    for (const auto fret : chord.frets)
        if (fret > 0)
        {
            lowest = juce::jmin(lowest, fret);
            highest = juce::jmax(highest, fret);
        }
    diagram.firstFret = highest <= 4 ? 1 : lowest;
    diagram.frets = juce::jmax(4, highest - diagram.firstFret + 1);
    for (std::size_t s = 0; s < chord.frets.size(); ++s)
    {
        const auto fret = chord.frets[s];
        diagram.open.push_back(fret == 0);
        diagram.muted.push_back(fret < 0);
        if (fret > 0)
            diagram.dots.push_back({ static_cast<int>(s), fret,
                                     s < chord.fingers.size() && chord.fingers[s] > 0 ? juce::String(chord.fingers[s]) : juce::String(), false });
    }
    return diagram;
}

float xOfTick(juce::Rectangle<float> bar, float inset, int tick, int ticks)
{
    return bar.getX() + inset + (bar.getWidth() - 2.0f * inset) * (static_cast<float>(tick) + 1.0f) / static_cast<float>(juce::jmax(1, ticks))
         + inset * 0.3f;
}
} // namespace

SheetComponent::SheetComponent(SongDocument& document, TransportEngine& transport)
    : document_(document), transport_(transport), vblank_(this, [this](double now) { updateFrame(now); })
{
    setOpaque(true);
    auto_.onClick = [this] { setMode(SheetMode::automatic); };
    auto_.setTooltip("Tab for riffs and solos, chords for strumming");
    tab_.onClick = [this] { setMode(SheetMode::tab); };
    tab_.setTooltip("Everything as tab");
    chords_.onClick = [this] { setMode(SheetMode::chords); };
    chords_.setTooltip("Everything as chords and strumming");
    follow_.onClick = [this] { setFollowing(!following_); };
    follow_.setTooltip("Scroll with playback");
    zoomOut_.onClick = [this] { setZoom(zoom_ / 1.15f); };
    zoomIn_.onClick = [this] { setZoom(zoom_ * 1.15f); };
    zoomLabel_.onClick = [this] { setZoom(1.0f); };
    zoomLabel_.setTooltip("Back to 100%");

    using Edge = juce::Button;
    auto_.setConnectedEdges(Edge::ConnectedOnRight);
    tab_.setConnectedEdges(Edge::ConnectedOnLeft | Edge::ConnectedOnRight);
    chords_.setConnectedEdges(Edge::ConnectedOnLeft);
    zoomOut_.setConnectedEdges(Edge::ConnectedOnRight);
    zoomLabel_.setConnectedEdges(Edge::ConnectedOnLeft | Edge::ConnectedOnRight);
    zoomIn_.setConnectedEdges(Edge::ConnectedOnLeft);
    for (auto* button : { &auto_, &tab_, &chords_, &follow_, &zoomOut_, &zoomLabel_, &zoomIn_ })
    {
        button->setWantsKeyboardFocus(false);
        addAndMakeVisible(*button);
    }
    scrollBar_.setAutoHide(false);
    scrollBar_.addListener(this);
    addAndMakeVisible(scrollBar_);
    document_.addListener(this);
    refreshToolbar();
}

SheetComponent::~SheetComponent()
{
    document_.removeListener(this);
}

void SheetComponent::setMode(SheetMode mode)
{
    if (mode == mode_)
        return;
    mode_ = mode;
    refreshToolbar();
    invalidateLayout();
    if (onModeChanged)
        onModeChanged();
}

void SheetComponent::setZoom(float zoom)
{
    zoom_ = juce::jlimit(0.6f, 2.5f, zoom);
    refreshToolbar();
    invalidateLayout();
}

void SheetComponent::setFollowing(bool follow)
{
    following_ = follow;
    followedY_ = -1.0f;
    followAgainSec_ = 0.0;
    refreshToolbar();
}

void SheetComponent::refreshToolbar()
{
    auto_.setToggleState(mode_ == SheetMode::automatic, juce::dontSendNotification);
    tab_.setToggleState(mode_ == SheetMode::tab, juce::dontSendNotification);
    chords_.setToggleState(mode_ == SheetMode::chords, juce::dontSendNotification);
    follow_.setToggleState(following_, juce::dontSendNotification);
    zoomLabel_.setButtonText(juce::String(juce::roundToInt(zoom_ * 100.0f)) + "%");
}

// ---------------------------------------------------------------- Layout

juce::Rectangle<int> SheetComponent::pageArea() const
{
    return getLocalBounds().withTrimmedTop(kToolbarHeight).withTrimmedRight(scrollBar_.getWidth());
}

juce::Point<float> SheetComponent::pageOrigin() const
{
    return { kSideMargin, static_cast<float>(pageArea().getY()) - static_cast<float>(scroll_) };
}

void SheetComponent::invalidateLayout()
{
    layoutValid_ = false;
    repaint();
}

void SheetComponent::placeTab(Block& block, float width) const
{
    const auto score = document_.score();
    block.excerpt = excerptOf(*score, document_.activeTrackIndex(), block.part.first, block.part.last);
    LayoutOptions options;
    options.notation = false;
    options.drumTab = true;
    options.firstMeasure = block.part.first;
    options.width = width / (kTabScale * zoom_);
    block.layout = layoutScore(*block.excerpt, 0, options);
    // Bars too dense for the window shrink rather than run off it.
    block.scale = juce::jmin(kTabScale * zoom_, width / juce::jmax(1.0f, block.layout.width));
    block.height = block.layout.height * block.scale;
}

void SheetComponent::placeChart(Block& block, float width) const
{
    const auto& part = block.part;
    auto y = part.label.empty() ? 0.0f : kLabelRow * zoom_;
    const auto cardWidth = kDiagramWidth * zoom_;
    const auto cardHeight = kDiagramHeight * zoom_;
    const auto cardsPerRow = juce::jmax(1, static_cast<int>(width / cardWidth));
    for (int i = 0; i < static_cast<int>(part.chords.size()); ++i)
        block.diagrams.push_back({ static_cast<float>(i % cardsPerRow) * cardWidth, y + static_cast<float>(i / cardsPerRow) * cardHeight,
                                   cardWidth, cardHeight });
    if (!block.diagrams.empty())
        y = block.diagrams.back().getBottom() + 10.0f * zoom_;

    // Music comes in fours, so lines do too.
    const auto fitting = static_cast<int>(width / (kLeastBarWidth * zoom_));
    const auto perRow = fitting >= 4 ? 4 : juce::jmax(1, fitting == 3 ? 2 : fitting);
    const auto barWidth = width / static_cast<float>(perRow);
    for (int i = 0; i < static_cast<int>(part.bars.size()); ++i)
    {
        block.bars.push_back({ static_cast<float>(i % perRow) * barWidth, y + static_cast<float>(i / perRow) * kBarHeight * zoom_, barWidth,
                               kBarHeight * zoom_ });
        block.showsName.push_back(i % perRow == 0);
    }
    block.height = block.bars.empty() ? y : block.bars.back().getBottom();
}

void SheetComponent::updateLayout()
{
    if (layoutValid_ || pageArea().getWidth() < 200)
        return;

    // Keep whatever is at the top of the page there.
    const auto anchor = scroll_ > kPageHeader * 0.5 ? visibleMusic() : std::nullopt;
    const auto offset = anchor ? measureOnPage(anchor->from.measureIndex).getY() - scroll_ : 0.0;

    layoutValid_ = true;
    now_ = { -1, 0 };
    followedY_ = -1.0f;
    sheet_ = makePlaySheet(*document_.score(), document_.activeTrackIndex(), mode_);
    blocks_.clear();
    const auto width = static_cast<float>(pageArea().getWidth()) - 2.0f * kSideMargin;
    auto y = kPageHeader;
    for (const auto& part : sheet_.parts)
    {
        Block block;
        block.part = part;
        block.y = y;
        if (part.strummed)
            placeChart(block, width);
        else
            placeTab(block, width);
        y += block.height + kBlockGap * zoom_;
        blocks_.push_back(std::move(block));
    }
    pageHeight_ = y + kPageFooter;

    if (anchor)
        scroll_ = measureOnPage(anchor->from.measureIndex).getY() - offset;
    scrollTarget_ = scroll_ = juce::jlimit(0.0, maximumScroll(), scroll_);
    scrollBar_.setRangeLimits(0.0, juce::jmax(pageHeight_, static_cast<float>(pageArea().getHeight())), juce::dontSendNotification);
    scrollBar_.setCurrentRange(scroll_, pageArea().getHeight(), juce::dontSendNotification);
}

double SheetComponent::maximumScroll() const
{
    return juce::jmax(0.0, static_cast<double>(pageHeight_) - pageArea().getHeight());
}

void SheetComponent::setScroll(double position)
{
    position = juce::jlimit(0.0, maximumScroll(), position);
    if (juce::approximatelyEqual(position, scroll_))
        return;
    scroll_ = position;
    scrollBar_.setCurrentRange(scroll_, pageArea().getHeight(), juce::dontSendNotification);
    repaint(pageArea());
}

void SheetComponent::userScrolled()
{
    followAgainSec_ = lastFrameSec_ + kHandsOff;
    followedY_ = -1.0f;
}

juce::Rectangle<float> SheetComponent::measureOnPage(int measure) const
{
    for (const auto& block : blocks_)
    {
        if (measure < block.part.first || measure > block.part.last)
            continue;
        const auto index = measure - block.part.first;
        const auto area = block.part.strummed ? block.bars[static_cast<std::size_t>(index)] : block.layout.measureArea(index) * block.scale;
        return area.translated(0.0f, block.y);
    }
    return {};
}

std::optional<MusicSpan> SheetComponent::visibleMusic() const
{
    const auto top = static_cast<float>(scroll_);
    const auto bottom = top + static_cast<float>(pageArea().getHeight());
    std::optional<MusicSpan> visible;
    for (const auto& block : blocks_)
        if (block.y < bottom && block.y + block.height > top)
            for (int measure = block.part.first; measure <= block.part.last; ++measure)
                if (const auto middle = measureOnPage(measure).getCentreY(); middle >= top && middle <= bottom)
                {
                    const auto ticks = document_.score()->measures[static_cast<std::size_t>(measure)].ticks();
                    if (!visible)
                        visible = MusicSpan { { measure, 0 }, {} };
                    visible->to = { measure, ticks };
                }
    return visible;
}

// ---------------------------------------------------------------- Following playback

void SheetComponent::updateFrame(double nowSec)
{
    const auto elapsed = juce::jlimit(0.0, 0.1, nowSec - lastFrameSec_);
    lastFrameSec_ = nowSec;
    if (!isVisible() || getWidth() == 0)
        return;
    updateLayout();
    if (blocks_.empty())
        return;

    const auto position = scorePositionAt(*document_.score(), document_.timeline(), transport_.getPositionSec());
    ScorePosition onset { position.measureIndex, 0 };
    for (const auto& block : blocks_)
    {
        if (position.measureIndex < block.part.first || position.measureIndex > block.part.last)
            continue;
        const auto index = position.measureIndex - block.part.first;
        if (block.part.strummed)
        {
            for (const auto& strum : block.part.bars[static_cast<std::size_t>(index)].strums)
                if (strum.tick <= position.tick + 2)
                    onset.tick = strum.tick;
        }
        else if (const auto* slot = block.layout.measureSlot(index))
        {
            for (const auto& column : slot->columns)
                if (column.tick <= position.tick + 2)
                    onset.tick = column.tick;
        }
    }
    if (onset.measureIndex != now_.measureIndex || onset.tick != now_.tick)
    {
        const auto jumped = now_.measureIndex >= 0 && std::abs(onset.measureIndex - now_.measureIndex) > 1;
        now_ = onset;
        repaint(pageArea());
        const auto line = measureOnPage(onset.measureIndex);
        // A seek brings its target into view even while paused.
        if (following_ && nowSec >= followAgainSec_ && (transport_.isPlaying() || jumped)
            && !juce::approximatelyEqual(line.getY(), followedY_))
        {
            followedY_ = line.getY();
            scrollTarget_ = juce::jlimit(0.0, maximumScroll(), static_cast<double>(line.getY()) - pageArea().getHeight() * 0.3);
            if (scrollTarget_ < kPageHeader)
                scrollTarget_ = 0.0;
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
        setScroll(scroll_ + (scrollTarget_ - scroll_) * (1.0 - std::exp(-elapsed * kEasing)));
    else
        setScroll(scrollTarget_);

    // Pictures of tab lines that are far away are not worth their memory.
    for (auto& block : blocks_)
        if (block.y > scroll_ + 3.0 * getHeight() || block.y + block.height < scroll_ - 2.0 * getHeight())
            block.images.clear();
}

// ---------------------------------------------------------------- Painting

void SheetComponent::paintHeader(juce::Graphics& g) const
{
    const auto& palette = Theme::of(*this);
    const auto score = document_.score();
    const auto& track = score->tracks[document_.activeTrackIndex()];
    auto area = juce::Rectangle<float>(0.0f, 14.0f, static_cast<float>(pageArea().getWidth()) - 2.0f * kSideMargin, 48.0f);
    g.setColour(palette.text);
    g.setFont(Theme::uiFont(20.0f, true));
    g.drawText(juce::String::fromUTF8(score->title.c_str()), area.removeFromTop(28.0f), juce::Justification::centredLeft);
    g.setFont(Theme::uiFont(13.0f));
    g.setColour(palette.muted);
    g.drawText(juce::String::fromUTF8(score->artist.c_str()), area, juce::Justification::centredLeft);
    g.drawText(juce::String::fromUTF8(track.name.c_str()) + "    " + tuningText(track), area, juce::Justification::centredRight);
}

void SheetComponent::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    updateLayout();
    g.setColour(palette.line);
    g.fillRect(0, kToolbarHeight - 1, getWidth(), 1);
    if (document_.score()->tracks.empty())
        return;

    g.reduceClipRegion(pageArea());
    g.fillAll(palette.background);
    g.addTransform(juce::AffineTransform::translation(pageOrigin()));
    const auto clip = g.getClipBounds().toFloat();
    if (clip.getY() < kPageHeader)
        paintHeader(g);

    // The bars of a loop, and the bars under the mouse while one is drawn.
    auto regions = loop_;
    if (dragged_)
    {
        regions.clear();
        for (int m = dragged_->from.measureIndex; m <= dragged_->to.measureIndex; ++m)
            regions.push_back({ m, 0, 0 });
    }
    g.setColour(palette.accent.withAlpha(0.10f));
    for (const auto& region : regions)
        g.fillRect(measureOnPage(region.measure).expanded(0.0f, 4.0f));

    for (auto& block : blocks_)
    {
        if (block.y > clip.getBottom() + 20.0f || block.y + block.height < clip.getY() - 20.0f)
            continue;
        const juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::translation(0.0f, block.y));
        if (block.part.strummed)
            paintChart(g, block);
        else
            paintTab(g, block);
    }
}

void SheetComponent::paintTab(juce::Graphics& g, Block& block)
{
    const auto& palette = Theme::of(*this);
    // The regions are under opaque pictures of the lines, so tab gets its marks on top.
    block.images.setLook(block.scale, g.getInternalContext().getPhysicalPixelScaleFactor(), ScoreColours::forTheme(palette));
    g.setOpacity(1.0f);
    const auto clip = g.getClipBounds().toFloat();
    for (std::size_t i = 0; i < block.layout.systems.size(); ++i)
    {
        const auto& system = block.layout.systems[i];
        const auto top = system.y * block.scale;
        if (top < clip.getBottom() + block.scale * 2.0f && top + system.height * block.scale > clip.getY() - block.scale * 2.0f)
            block.images.draw(g, block.layout, static_cast<int>(i), { 0.0f, top });
    }

    const auto band = [&](juce::Rectangle<float> area) { return (area * block.scale).expanded(0.0f, block.scale * 0.6f); };
    g.setColour(palette.accent.withAlpha(0.13f));
    for (const auto& range : loop_)
        if (!dragged_ && range.measure >= block.part.first && range.measure <= block.part.last)
            g.fillRect(band(block.layout.tickArea(range.measure - block.part.first, range.from, range.to)));
    if (dragged_)
        for (int m = juce::jmax(block.part.first, dragged_->from.measureIndex); m <= juce::jmin(block.part.last, dragged_->to.measureIndex); ++m)
            g.fillRect(band(block.layout.measureArea(m - block.part.first)));

    if (now_.measureIndex >= block.part.first && now_.measureIndex <= block.part.last)
    {
        const auto beat = band(block.layout.columnArea({ now_.measureIndex - block.part.first, now_.tick }));
        g.setColour(palette.accent.withAlpha(0.28f));
        g.fillRoundedRectangle(beat, 3.0f);
        g.setColour(palette.accent);
        g.fillRect(beat.withWidth(2.0f));
    }
}

int SheetComponent::chordNow(const Block& block) const
{
    if (now_.measureIndex < block.part.first || now_.measureIndex > block.part.last)
        return -1;
    auto chord = -1;
    for (const auto& bar : block.part.bars)
        for (const auto& strum : bar.strums)
            if (bar.measure < now_.measureIndex || (bar.measure == now_.measureIndex && strum.tick <= now_.tick))
                chord = strum.chord;
    return chord;
}

void SheetComponent::paintChart(juce::Graphics& g, const Block& block) const
{
    const auto& palette = Theme::of(*this);
    if (!block.part.label.empty())
    {
        g.setColour(palette.text);
        g.setFont(Theme::uiFont(17.0f * zoom_, true));
        g.drawText(juce::String::fromUTF8(block.part.label.c_str()), juce::Rectangle<float>(600.0f, 22.0f * zoom_), juce::Justification::centredLeft);
    }

    const auto held = chordNow(block);
    const DiagramColours colours { palette.text, palette.muted.withAlpha(0.6f), palette.text, palette.background, palette.accent, palette.onAccent };
    for (std::size_t i = 0; i < block.diagrams.size(); ++i)
    {
        const auto& chord = sheet_.chords[static_cast<std::size_t>(block.part.chords[i])];
        const auto playing = held >= 0 && sheet_.chords[static_cast<std::size_t>(held)].name == chord.name;
        auto card = block.diagrams[i].reduced(2.0f * zoom_);
        if (playing)
        {
            g.setColour(palette.accent.withAlpha(0.16f));
            g.fillRoundedRectangle(card, 6.0f);
        }
        g.setColour(playing ? palette.accent : palette.text);
        g.setFont(Theme::uiFont(14.0f * zoom_, true));
        g.drawFittedText(juce::String::fromUTF8(chord.name.c_str()), card.removeFromTop(kDiagramName * zoom_).toNearestInt(),
                         juce::Justification::centred, 1, 0.6f);
        drawFretDiagram(g, card.reduced(1.0f, 2.0f), diagramOf(chord, settings_->values().leftHanded), colours);
    }
    for (std::size_t i = 0; i < block.bars.size(); ++i)
        paintBar(g, block, i);
}

void SheetComponent::paintBar(juce::Graphics& g, const Block& block, std::size_t index) const
{
    const auto& palette = Theme::of(*this);
    const auto& bar = block.part.bars[index];
    const auto area = block.bars[index];
    const auto& header = document_.score()->measures[static_cast<std::size_t>(bar.measure)];
    const auto isNow = bar.measure == now_.measureIndex;
    const auto body = area.withTrimmedBottom(16.0f * zoom_);
    const auto inset = kBarInset * zoom_;
    if (isNow)
    {
        g.setColour(palette.accent.withAlpha(0.09f));
        g.fillRoundedRectangle(body.reduced(2.0f, 0.0f), 5.0f);
    }

    g.setColour(palette.background.interpolatedWith(palette.text, 0.45f));
    g.fillRect(body.getX(), body.getY() + kNameRow * zoom_, 1.0f, body.getHeight() - kNameRow * zoom_);
    if (index + 1 == block.bars.size() || block.showsName[index + 1])
        g.fillRect(body.getRight() - 1.0f, body.getY() + kNameRow * zoom_, 1.0f, body.getHeight() - kNameRow * zoom_);
    g.setColour(palette.muted);
    g.setFont(Theme::uiFont(10.0f * zoom_));
    if (block.showsName[index])
        g.drawText(juce::String(bar.measure + 1), body.withHeight(11.0f * zoom_), juce::Justification::topLeft);

    // Chord names where the hand moves.
    const auto nameOf = [&](int chord) { return chord >= 0 ? sheet_.chords[static_cast<std::size_t>(chord)].name : std::string(); };
    std::string shown;
    if (!block.showsName[index])
        for (std::size_t i = index; i > 0 && shown.empty(); --i)
            if (!block.part.bars[i - 1].strums.empty())
                shown = nameOf(block.part.bars[i - 1].strums.back().chord);
    struct Name
    {
        float x;
        std::string text;
    };
    std::vector<Name> names;
    for (const auto& strum : bar.strums)
        if (const auto name = nameOf(strum.chord); !name.empty() && name != shown)
        {
            names.push_back({ xOfTick(area, inset, strum.tick, header.ticks()), name });
            shown = name;
        }
    g.setColour(palette.text);
    g.setFont(Theme::uiFont(19.0f * zoom_, true));
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const auto left = names[i].x - 7.0f * zoom_;
        const auto right = i + 1 < names.size() ? names[i + 1].x - 10.0f * zoom_ : area.getRight() + 6.0f * zoom_;
        g.drawFittedText(juce::String::fromUTF8(names[i].text.c_str()),
                         juce::Rectangle<float>(left, area.getY() + 6.0f * zoom_, juce::jmax(12.0f, right - left), 22.0f * zoom_).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.55f);
    }

    const auto arrowTop = area.getY() + (kNameRow + 6.0f) * zoom_;
    if (bar.strums.empty())
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(12.0f * zoom_));
        g.drawText(bar.ringsOn ? "let ring" : "rest", area.withY(arrowTop).withHeight(kArrowHeight * zoom_), juce::Justification::centred);
    }

    // The count, wherever there is a stroke and on every beat.
    const auto beat = juce::jmax(1, kTicksPerQuarter * 4 / header.denominator);
    const auto countAt = [&](int tick, bool struck)
    {
        const auto nearest = juce::roundToInt(static_cast<double>(tick) / beat);
        const auto part = static_cast<double>(tick - tick / beat * beat) / beat;
        // The late stroke of a shuffle counts as the "and", unless it ends a full triplet.
        const auto late = std::abs(part - 2.0 / 3.0) < 0.01
            && std::none_of(bar.strums.begin(), bar.strums.end(), [&](const auto& other) { return std::abs(other.tick - (tick - beat / 3)) <= 2; });
        const auto text = std::abs(tick - nearest * beat) <= 2 ? juce::String(nearest + 1)
                        : std::abs(part - 0.5) < 0.01 || late  ? juce::String("&")
                        : std::abs(part - 0.25) < 0.01         ? juce::String("e")
                        : std::abs(part - 0.75) < 0.01         ? juce::String("a") : juce::String(juce::CharPointer_UTF8("\xc2\xb7"));
        g.setColour(palette.muted.withMultipliedAlpha(struck ? 1.0f : 0.5f));
        g.drawText(text, juce::Rectangle<float>(20.0f * zoom_, 13.0f * zoom_)
                             .withCentre({ xOfTick(area, inset, tick, header.ticks()), arrowTop + (kArrowHeight + 9.0f) * zoom_ }),
                   juce::Justification::centred, false);
    };
    g.setFont(Theme::uiFont(10.5f * zoom_));
    for (int tick = 0; tick < header.ticks(); tick += beat)
        if (std::none_of(bar.strums.begin(), bar.strums.end(), [tick](const auto& strum) { return std::abs(strum.tick - tick) <= 2; }))
            countAt(tick, false);
    for (std::size_t i = 0; i < bar.strums.size(); ++i)
    {
        const auto& strum = bar.strums[i];
        g.setFont(Theme::uiFont(10.5f * zoom_));
        countAt(strum.tick, true);
        const auto x = xOfTick(area, inset, strum.tick, header.ticks());
        paintStrum(g, strum, { x, arrowTop }, isNow && strum.tick == now_.tick);
        const auto startsMute = strum.palmMuted && (i == 0 ? index == 0 || block.part.bars[index - 1].strums.empty()
                                                                 || !block.part.bars[index - 1].strums.back().palmMuted || block.showsName[index]
                                                           : !bar.strums[i - 1].palmMuted);
        if (startsMute)
        {
            g.setColour(palette.muted);
            g.setFont(Theme::uiFont(9.0f * zoom_, true));
            g.drawText("PM", juce::Rectangle<float>(20.0f * zoom_, 10.0f * zoom_).withCentre({ x, arrowTop + 3.0f * zoom_ }),
                       juce::Justification::centred, false);
        }
    }
}

void SheetComponent::paintStrum(juce::Graphics& g, const SheetStrum& strum, juce::Point<float> top, bool playing) const
{
    const auto& palette = Theme::of(*this);
    g.setColour(playing ? palette.accent : strum.palmMuted || strum.dead ? palette.background.interpolatedWith(palette.text, 0.6f) : palette.text);
    const auto thickness = (strum.accented ? 3.2f : 2.0f) * zoom_;
    // Muted strokes are shorter.
    const auto from = top.y + (strum.palmMuted || strum.dead ? 10.0f : 0.0f) * zoom_;
    const auto to = top.y + kArrowHeight * zoom_;
    const auto tip = strum.up ? from : to;
    const auto back = (strum.up ? 7.0f : -7.0f) * zoom_;
    const auto wing = 4.5f * zoom_;
    juce::Path head;
    head.addTriangle(top.x, tip, top.x - wing, tip + back, top.x + wing, tip + back);
    if (strum.dead)
    {
        const auto middle = strum.up ? to - 5.0f * zoom_ : from + 5.0f * zoom_;
        const auto cross = juce::Rectangle<float>(8.0f * zoom_, 8.0f * zoom_).withCentre({ top.x, middle });
        g.drawLine({ cross.getTopLeft(), cross.getBottomRight() }, thickness);
        g.drawLine({ cross.getTopRight(), cross.getBottomLeft() }, thickness);
        g.drawLine(top.x, strum.up ? to - 10.0f * zoom_ : from + 10.0f * zoom_, top.x, tip + back * 0.8f, thickness);
    }
    else
    {
        g.drawLine(top.x, strum.up ? to : from, top.x, tip + back * 0.8f, thickness);
    }
    g.fillPath(head);
}

void SheetComponent::resized()
{
    auto bar = getLocalBounds().removeFromTop(kToolbarHeight).reduced(12, 6);
    auto_.setBounds(bar.removeFromLeft(56));
    tab_.setBounds(bar.removeFromLeft(52));
    chords_.setBounds(bar.removeFromLeft(68));
    zoomIn_.setBounds(bar.removeFromRight(30));
    zoomLabel_.setBounds(bar.removeFromRight(56));
    zoomOut_.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(12);
    follow_.setBounds(bar.removeFromRight(64));
    scrollBar_.setBounds(getLocalBounds().withTrimmedTop(kToolbarHeight).removeFromRight(10));
    invalidateLayout();
}

void SheetComponent::lookAndFeelChanged()
{
    for (auto& block : blocks_)
        block.images.clear();
    repaint();
}

// ---------------------------------------------------------------- Mouse

std::optional<MusicSpan> SheetComponent::beatAt(juce::Point<float> point) const
{
    const auto page = point - pageOrigin();
    const auto score = document_.score();
    for (const auto& block : blocks_)
    {
        if (page.y < block.y || page.y > block.y + block.height)
            continue;
        const auto at = page.translated(0.0f, -block.y);
        if (block.part.strummed)
        {
            for (std::size_t i = 0; i < block.bars.size(); ++i)
                if (block.bars[i].contains(at))
                {
                    const auto& bar = block.part.bars[i];
                    const auto ticks = score->measures[static_cast<std::size_t>(bar.measure)].ticks();
                    const auto share = (at.x - block.bars[i].getX()) / block.bars[i].getWidth();
                    const auto beat = juce::jmax(1, kTicksPerQuarter * 4 / score->measures[static_cast<std::size_t>(bar.measure)].denominator);
                    return MusicSpan { { bar.measure, juce::jlimit(0, ticks - beat, static_cast<int>(share * static_cast<float>(ticks)) / beat * beat) },
                                       { bar.measure, ticks } };
                }
            return {};
        }
        const auto hit = block.layout.hitTest(at / block.scale, 0);
        if (!hit)
            return {};
        const auto measure = block.part.first + hit->measure;
        auto tick = 0;
        for (const auto& column : block.layout.measureSlot(hit->measure)->columns)
            if (at.x / block.scale >= column.left)
                tick = column.tick;
        return MusicSpan { { measure, tick }, { measure, score->measures[static_cast<std::size_t>(measure)].ticks() } };
    }
    return {};
}

void SheetComponent::mouseDown(const juce::MouseEvent& e)
{
    dragged_.reset();
    dragAnchor_ = pageArea().contains(e.getPosition()) && e.mods.isLeftButtonDown() ? beatAt(e.position) : std::nullopt;
}

void SheetComponent::mouseDrag(const juce::MouseEvent& e)
{
    const auto here = beatAt(e.position);
    if (!dragAnchor_ || !here || (!dragged_ && e.getDistanceFromDragStart() < 5))
        return;
    const auto backwards = here->from.measureIndex < dragAnchor_->from.measureIndex;
    dragged_ = backwards ? MusicSpan { here->from, dragAnchor_->to } : MusicSpan { dragAnchor_->from, here->to };
    dragged_->from.tick = 0; // whole bars
    repaint(pageArea());
}

void SheetComponent::mouseUp(const juce::MouseEvent&)
{
    if (!dragAnchor_)
        return;
    const auto start = nearestTimeOf(document_, dragged_ ? dragged_->from : dragAnchor_->from, transport_.getPositionSec());
    if (dragged_)
        transport_.setLoopRegion(start, timeAtScorePosition(*document_.score(), document_.timeline(), dragged_->to, start), true);
    transport_.seek(start);
    followAgainSec_ = 0.0;
    dragAnchor_.reset();
    dragged_.reset();
    repaint(pageArea());
}

void SheetComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        setZoom(zoom_ * std::pow(1.4f, wheel.deltaY));
        return;
    }
    userScrolled();
    scrollTarget_ = juce::jlimit(0.0, maximumScroll(), scrollTarget_ + static_cast<double>(wheel.deltaY) * -420.0);
    if (wheel.isSmooth)
        setScroll(scrollTarget_);
}

void SheetComponent::mouseMagnify(const juce::MouseEvent&, float scaleFactor)
{
    setZoom(zoom_ * scaleFactor);
}

void SheetComponent::scrollBarMoved(juce::ScrollBar*, double newRangeStart)
{
    userScrolled();
    scrollTarget_ = newRangeStart;
    setScroll(newRangeStart);
}

void SheetComponent::songReplaced()
{
    blocks_.clear();
    scroll_ = scrollTarget_ = 0.0;
    invalidateLayout();
}

} // namespace toanjam
