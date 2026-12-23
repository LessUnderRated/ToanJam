#include "modules/OverviewBar.h"

#include <algorithm>
#include <cmath>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr float kColumnWidth = 3.0f;
constexpr float kInset = 6.0f;
constexpr float kLabelHeight = 14.0f;
} // namespace

OverviewBar::OverviewBar(SongDocument& document, TransportEngine& transport) : ModulePanel(document, transport)
{
    setTitle("Song overview");
}

double OverviewBar::duration() const
{
    const auto& timeline = document_.timeline();
    return juce::jmax(1.0, transport_.getDurationSec(), timeline.empty() ? 0.0 : timeline.back().endSec);
}

float OverviewBar::xAt(double timeSec) const
{
    return kInset + static_cast<float>(timeSec / duration()) * (static_cast<float>(getWidth()) - 2.0f * kInset);
}

double OverviewBar::timeAt(float x) const
{
    return juce::jlimit(0.0, 1.0, static_cast<double>((x - kInset) / juce::jmax(1.0f, static_cast<float>(getWidth()) - 2.0f * kInset)))
           * duration();
}

void OverviewBar::contentChanged()
{
    sections_.clear();
    const auto song = document_.song();
    for (const auto& section : song->sections)
        sections_.push_back({ section.startSec, juce::String::fromUTF8(section.name.c_str()) });
    if (sections_.empty())
        for (const auto& played : document_.timeline())
            if (const auto& label = document_.score()->measures[static_cast<std::size_t>(played.measureIndex)].label; !label.empty())
                sections_.push_back({ played.startSec, juce::String::fromUTF8(label.c_str()) });
    measureDensity();
    repaint();
}

void OverviewBar::resized()
{
    measureDensity();
}

void OverviewBar::measureDensity()
{
    const auto columns = static_cast<int>((static_cast<float>(getWidth()) - 2.0f * kInset) / kColumnWidth);
    density_.assign(static_cast<std::size_t>(juce::jmax(0, columns)), 0.0f);
    const auto song = document_.song();
    const auto* track = song->trackAt(document_.activeTrackIndex());
    if (track == nullptr || density_.empty())
        return;

    const auto perColumn = duration() / static_cast<double>(density_.size());
    for (const auto& note : track->notes)
    {
        const auto column = static_cast<std::size_t>(juce::jlimit(0.0, static_cast<double>(density_.size() - 1), note.timeSec / perColumn));
        density_[column] += 1.0f;
    }
    // Neighbouring columns share their notes, or the beat would show up as stripes.
    auto smooth = density_;
    const auto reach = juce::jlimit(1, 12, juce::roundToInt(0.4 / perColumn));
    for (int i = 0; i < columns; ++i)
    {
        auto sum = 0.0f;
        for (int j = juce::jmax(0, i - reach); j <= juce::jmin(columns - 1, i + reach); ++j)
            sum += density_[static_cast<std::size_t>(j)];
        smooth[static_cast<std::size_t>(i)] = sum;
    }
    const auto highest = juce::jmax(1.0f, *std::max_element(smooth.begin(), smooth.end()));
    for (auto& value : smooth)
        value = std::sqrt(value / highest);
    density_ = std::move(smooth);
}

void OverviewBar::setPageRange(std::optional<juce::Range<double>> seconds)
{
    if (seconds == page_)
        return;
    page_ = seconds;
    repaint();
}

void OverviewBar::playbackMoved(double positionSec, bool)
{
    const auto loop = transport_.getLoopRegion();
    if (loop.startSec != shownLoop_.startSec || loop.endSec != shownLoop_.endSec || loop.enabled != shownLoop_.enabled)
    {
        shownLoop_ = loop;
        repaint();
    }
    const auto x = xAt(positionSec);
    if (std::abs(x - playheadX_) < 0.25f)
        return;
    // Everything between the two positions changes between played and unplayed.
    const auto from = juce::jmin(x, playheadX_);
    const auto to = juce::jmax(x, playheadX_);
    playheadX_ = x;
    repaint(juce::Rectangle<float>(from - 4.0f, 0.0f, to - from + 8.0f, static_cast<float>(getHeight())).toNearestIntEdges());
}

void OverviewBar::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    auto area = getLocalBounds().toFloat().reduced(kInset, 3.0f);
    const auto labels = area.removeFromTop(kLabelHeight);

    g.setFont(Theme::uiFont(11.0f));
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        const auto left = xAt(sections_[i].startSec);
        const auto right = i + 1 < sections_.size() ? xAt(sections_[i + 1].startSec) : labels.getRight();
        g.setColour(palette.line);
        g.fillRect(left, labels.getY(), 1.0f, area.getBottom() - labels.getY());
        g.setColour(palette.muted);
        if (right - left > 22.0f)
            g.drawText(sections_[i].name, juce::Rectangle<float>(left + 4.0f, labels.getY(), right - left - 6.0f, kLabelHeight - 1.0f),
                       juce::Justification::centredLeft, true);
    }

    if (shownLoop_.isActive())
    {
        const auto loop = juce::Rectangle<float>::leftTopRightBottom(xAt(shownLoop_.startSec), labels.getY(),
                                                                     xAt(shownLoop_.endSec), area.getBottom());
        g.setColour(palette.accent.withAlpha(0.22f));
        g.fillRect(loop);
        g.setColour(palette.accent);
        g.fillRect(loop.withWidth(1.5f));
        g.fillRect(loop.withLeft(loop.getRight() - 1.5f));
    }

    const auto played = trackColour();
    const auto ahead = palette.muted.withAlpha(0.45f);
    for (std::size_t i = 0; i < density_.size(); ++i)
    {
        const auto x = kInset + static_cast<float>(i) * kColumnWidth;
        const auto height = juce::jmax(1.0f, density_[i] * area.getHeight());
        g.setColour(x < playheadX_ ? played : ahead);
        g.fillRect(x, area.getBottom() - height, kColumnWidth - 1.0f, height);
    }

    if (page_)
    {
        const auto left = xAt(page_->getStart());
        const auto box = juce::Rectangle<float>(left, 1.5f, juce::jmax(8.0f, xAt(page_->getEnd()) - left), static_cast<float>(getHeight()) - 3.0f);
        g.setColour(palette.text.withAlpha(0.10f));
        g.fillRoundedRectangle(box, 4.0f);
        g.setColour(palette.text.withAlpha(0.75f));
        g.drawRoundedRectangle(box, 4.0f, 1.5f);
    }

    g.setColour(palette.text);
    g.fillRoundedRectangle(playheadX_ - 1.25f, 2.0f, 2.5f, static_cast<float>(getHeight()) - 4.0f, 1.25f);
}

void OverviewBar::mouseDown(const juce::MouseEvent& event)
{
    looping_ = event.mods.isShiftDown();
    anchorSec_ = timeAt(event.position.x);
    mouseDrag(event);
}

void OverviewBar::mouseDrag(const juce::MouseEvent& event)
{
    const auto time = timeAt(event.position.x);
    if (looping_)
    {
        if (event.mouseWasDraggedSinceMouseDown())
            transport_.setLoopRegion(juce::jmin(anchorSec_, time), juce::jmax(anchorSec_, time), true);
    }
    else
    {
        transport_.seek(time);
    }
    playbackMoved(transport_.getPositionSec(), isPlaying());
}

void OverviewBar::mouseUp(const juce::MouseEvent& event)
{
    if (!looping_ && !isPlaying())
        document_.setCursor(cursorAt(document_, timeAt(event.position.x)));
}

} // namespace toanjam
