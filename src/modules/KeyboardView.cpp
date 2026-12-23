#include "modules/KeyboardView.h"

#include "app/Theme.h"
#include "theory/Notes.h"

namespace toanjam
{

namespace
{
constexpr float kBlackWidth = 0.6f;  // of a white key
constexpr float kBlackHeight = 0.62f;

// White keys below a key, counted from C-1.
int whitesBelow(int key)
{
    static constexpr int inOctave[] { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
    return key / 12 * 7 + inOctave[key % 12];
}
} // namespace

bool KeyboardGeometry::isBlack(int key)
{
    const auto place = key % 12;
    return place == 1 || place == 3 || place == 6 || place == 8 || place == 10;
}

float KeyboardGeometry::totalWidth() const
{
    return whiteWidth * static_cast<float>(whitesBelow(kLastKey) + 1 - whitesBelow(kFirstKey));
}

juce::Rectangle<float> KeyboardGeometry::keyArea(int key) const
{
    const auto left = whiteWidth * static_cast<float>(whitesBelow(key) - whitesBelow(kFirstKey));
    if (!isBlack(key))
        return { left, 0.0f, whiteWidth, height };
    const auto width = whiteWidth * kBlackWidth;
    return { left - width * 0.5f, 0.0f, width, height * kBlackHeight };
}

std::optional<int> KeyboardGeometry::hit(juce::Point<float> point) const
{
    std::optional<int> white;
    for (int key = kFirstKey; key <= kLastKey; ++key)
        if (keyArea(key).contains(point))
        {
            if (isBlack(key))
                return key;
            white = key;
        }
    return white;
}

void KeyboardView::setGeometry(const KeyboardGeometry& geometry)
{
    geometry_ = geometry;
    setSize(juce::roundToInt(geometry.totalWidth()), juce::roundToInt(geometry.height));
    repaint();
}

void KeyboardView::repaintKey(int key)
{
    repaint(geometry_.keyArea(key).expanded(1.0f).toNearestIntEdges());
}

void KeyboardView::setNotes(std::map<int, Mark> notes)
{
    const auto repaintMissing = [this](const std::map<int, Mark>& from, const std::map<int, Mark>& in)
    {
        for (const auto& [key, mark] : from)
            if (const auto it = in.find(key); it == in.end() || !(it->second == mark))
                repaintKey(key);
    };
    repaintMissing(notes_, notes);
    repaintMissing(notes, notes_);
    notes_ = std::move(notes);
}

void KeyboardView::setScaleMarks(std::map<int, Mark> marks)
{
    if (marks == scale_)
        return;
    scale_ = std::move(marks);
    repaint();
}

void KeyboardView::setPlayableRange(int lowest, int highest)
{
    if (lowest == lowestPlayable_ && highest == highestPlayable_)
        return;
    lowestPlayable_ = lowest;
    highestPlayable_ = highest;
    repaint();
}

void KeyboardView::setMiddleCOctave(int octave)
{
    if (std::exchange(middleCOctave_, octave) != octave)
        repaint();
}

void KeyboardView::drawKey(juce::Graphics& g, int key) const
{
    const auto area = geometry_.keyArea(key);
    if (!g.clipRegionIntersects(area.expanded(1.0f).toNearestIntEdges()))
        return;

    const auto black = KeyboardGeometry::isBlack(key);
    const auto playable = key >= lowestPlayable_ && key <= highestPlayable_;
    const auto note = notes_.find(key);
    const auto inScale = scale_.find(key);
    const auto face = black ? area : area.withTrimmedRight(1.0f);

    auto base = black ? juce::Colour(0xff1c1e23) : juce::Colour(0xffe9e8e4);
    if (!playable)
        base = black ? juce::Colour(0xff34373d) : juce::Colour(0xffa9aaad);
    if (note != notes_.end())
        base = note->second.fill;
    else if (hover_ == key && playable)
        base = base.interpolatedWith(black ? juce::Colours::white : juce::Colours::black, 0.12f);

    juce::Path shape;
    shape.addRoundedRectangle(face.getX(), face.getY(), face.getWidth(), face.getHeight(), 3.0f, 3.0f, false, false, true, true);
    g.setColour(base);
    g.fillPath(shape);
    if (black)
    {
        // A lit front edge gives the key its height.
        g.setColour(juce::Colours::white.withAlpha(note != notes_.end() ? 0.25f : 0.10f));
        g.fillRect(face.withTrimmedTop(face.getHeight() - 5.0f).reduced(2.0f, 0.0f).withHeight(1.0f));
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.strokePath(shape, juce::PathStrokeType(1.0f));
    }

    const auto dotSize = juce::jmin(18.0f, face.getWidth() - (black ? 1.0f : 5.0f));
    auto labelArea = face.withTrimmedBottom(black ? 6.0f : 4.0f);
    const auto octaveArea = labelArea.removeFromBottom(black ? 0.0f : 13.0f);
    const auto dot = labelArea.removeFromBottom(dotSize).withSizeKeepingCentre(dotSize, dotSize);
    if (note != notes_.end())
    {
        g.setColour(note->second.fill.contrasting(0.9f));
        g.setFont(Theme::uiFont(juce::jmin(13.0f, dotSize * 0.85f), true));
        g.drawText(note->second.text, dot.expanded(4.0f, 0.0f), juce::Justification::centred, false);
    }
    else if (inScale != scale_.end())
    {
        g.setColour(inScale->second.fill);
        g.fillEllipse(dot);
        g.setColour(inScale->second.fill.contrasting(0.9f));
        g.setFont(Theme::uiFont(dotSize * 0.66f, true));
        g.drawText(inScale->second.text, dot.expanded(3.0f, 0.0f), juce::Justification::centred, false);
    }

    if (key % 12 == 0)
    {
        const auto middle = key == 60;
        g.setColour(juce::Colours::black.withAlpha(middle ? 0.9f : 0.55f));
        g.setFont(Theme::uiFont(11.0f, middle));
        g.drawText(theory::pitchName(key, 0, middleCOctave_), octaveArea, juce::Justification::centred, false);
    }
}

void KeyboardView::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff3a3c41)); // shows between the white keys
    for (const auto black : { false, true })
        for (int key = KeyboardGeometry::kFirstKey; key <= KeyboardGeometry::kLastKey; ++key)
            if (KeyboardGeometry::isBlack(key) == black)
                drawKey(g, key);

    // The shadow of the case along the top.
    g.setGradientFill({ juce::Colours::black.withAlpha(0.45f), 0.0f, 0.0f, juce::Colours::transparentBlack, 0.0f, 6.0f, false });
    g.fillRect(getLocalBounds().removeFromTop(6));
}

void KeyboardView::mouseMove(const juce::MouseEvent& event)
{
    const auto key = geometry_.hit(event.position);
    if (key == hover_)
        return;
    for (const auto& changed : { std::exchange(hover_, key), key })
        if (changed)
            repaintKey(*changed);
}

void KeyboardView::mouseExit(const juce::MouseEvent&)
{
    if (const auto left = std::exchange(hover_, std::nullopt))
        repaintKey(*left);
}

void KeyboardView::mouseDown(const juce::MouseEvent& event)
{
    if (const auto key = geometry_.hit(event.position); key && onClick)
        onClick(*key);
}

} // namespace toanjam
