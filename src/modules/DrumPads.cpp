#include "modules/DrumPads.h"

#include <algorithm>
#include <array>

#include "app/Theme.h"
#include "theory/Notes.h"

namespace toanjam
{

namespace
{
// Kit first, in the order hands and feet find it, then the percussion.
constexpr std::array kKit { 36, 35, 38, 40, 37, 39, 42, 44, 46, 49, 57, 55, 52, 51, 59, 53, 50, 48, 47, 45, 43, 41, 56, 54 };
constexpr std::array kPercussion { 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 58 };
constexpr int kMinPadWidth = 74;
constexpr int kMinPadHeight = 24;
constexpr int kGap = 4;
} // namespace

DrumPads::DrumPads()
{
    setKeysInUse({});
}

void DrumPads::setKeysInUse(const std::set<int>& keys)
{
    std::vector<int> pads(kKit.begin(), kKit.end());
    pads.insert(pads.end(), kPercussion.begin(), kPercussion.end());
    std::stable_partition(pads.begin() + kKit.size(), pads.end(), [&](int key) { return keys.contains(key); });
    if (pads == pads_)
        return;
    pads_ = std::move(pads);
    resized();
    repaint();
}

void DrumPads::setNotes(std::set<int> keys, juce::Colour colour)
{
    colour_ = colour;
    for (const auto key : notes_)
        if (!keys.contains(key))
            repaintKey(key);
    for (const auto key : keys)
        if (!notes_.contains(key))
            repaintKey(key);
    notes_ = std::move(keys);
}

void DrumPads::repaintKey(int key)
{
    if (const auto it = std::find(pads_.begin(), pads_.end(), key); it != pads_.end())
        repaint(padArea(static_cast<int>(it - pads_.begin())));
}

void DrumPads::resized()
{
    columns_ = juce::jmax(1, getWidth() / kMinPadWidth);
    const auto fitting = columns_ * juce::jmax(1, getHeight() / kMinPadHeight);
    shown_ = juce::jmin(static_cast<int>(pads_.size()), fitting);
    rows_ = juce::jmax(1, (shown_ + columns_ - 1) / columns_);
}

juce::Rectangle<int> DrumPads::padArea(int index) const
{
    const auto column = index % columns_;
    const auto row = index / columns_;
    const auto height = juce::jmin(getHeight() / rows_, 58);
    const auto top = (getHeight() - height * rows_) / 2;
    const auto left = getWidth() * column / columns_;
    const auto right = getWidth() * (column + 1) / columns_;
    return { left, top + row * height, right - left - kGap, height - kGap };
}

int DrumPads::padAt(juce::Point<int> point) const
{
    for (int i = 0; i < shown_; ++i)
        if (padArea(i).contains(point))
            return i;
    return -1;
}

void DrumPads::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    for (int i = 0; i < shown_; ++i)
    {
        const auto area = padArea(i);
        if (!g.clipRegionIntersects(area))
            continue;
        const auto key = pads_[static_cast<std::size_t>(i)];
        const auto on = notes_.contains(key);
        const auto kit = i < static_cast<int>(kKit.size());
        g.setColour(on ? colour_ : (i == hover_ ? palette.hover : (kit ? palette.raised : palette.surface)));
        g.fillRoundedRectangle(area.toFloat(), 4.0f);
        g.setColour(on ? colour_.contrasting(0.9f) : (kit ? palette.text : palette.muted));
        g.setFont(Theme::uiFont(12.0f, on));
        g.drawFittedText(theory::drumName(key), area.reduced(4, 0), juce::Justification::centred, area.getHeight() > 30 ? 2 : 1, 0.85f);
    }
}

void DrumPads::mouseMove(const juce::MouseEvent& event)
{
    const auto pad = padAt(event.getPosition());
    if (pad == hover_)
        return;
    for (const auto changed : { std::exchange(hover_, pad), pad })
        if (changed >= 0)
            repaint(padArea(changed));
}

void DrumPads::mouseExit(const juce::MouseEvent&)
{
    if (const auto left = std::exchange(hover_, -1); left >= 0)
        repaint(padArea(left));
}

void DrumPads::mouseDown(const juce::MouseEvent& event)
{
    if (const auto pad = padAt(event.getPosition()); pad >= 0 && onClick)
        onClick(pads_[static_cast<std::size_t>(pad)]);
}

} // namespace toanjam
