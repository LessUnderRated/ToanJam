#include "app/Icons.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
struct Shape
{
    juce::Path filled;
    juce::Path stroked;
};

void addLine(juce::Path& path, std::initializer_list<juce::Point<float>> points)
{
    auto first = true;
    for (const auto point : points)
    {
        if (first)
            path.startNewSubPath(point);
        else
            path.lineTo(point);
        first = false;
    }
}

Shape makeShape(Icon icon)
{
    Shape s;
    auto& f = s.filled;
    auto& l = s.stroked;
    constexpr auto pi = juce::MathConstants<float>::pi;

    switch (icon)
    {
        case Icon::toStart:
            f.addRectangle(5.0f, 5.0f, 2.2f, 14.0f);
            f.addTriangle(19.0f, 5.0f, 19.0f, 19.0f, 8.5f, 12.0f);
            break;
        case Icon::toEnd:
            f.addRectangle(16.8f, 5.0f, 2.2f, 14.0f);
            f.addTriangle(5.0f, 5.0f, 5.0f, 19.0f, 15.5f, 12.0f);
            break;
        case Icon::back:
            f.addTriangle(12.0f, 6.0f, 12.0f, 18.0f, 3.5f, 12.0f);
            f.addTriangle(20.5f, 6.0f, 20.5f, 18.0f, 12.0f, 12.0f);
            break;
        case Icon::forward:
            f.addTriangle(12.0f, 6.0f, 12.0f, 18.0f, 20.5f, 12.0f);
            f.addTriangle(3.5f, 6.0f, 3.5f, 18.0f, 12.0f, 12.0f);
            break;
        case Icon::stop:
            f.addRoundedRectangle(6.0f, 6.0f, 12.0f, 12.0f, 1.5f);
            break;
        case Icon::play:
            f.addTriangle(7.0f, 4.5f, 7.0f, 19.5f, 19.5f, 12.0f);
            break;
        case Icon::pause:
            f.addRoundedRectangle(6.5f, 5.0f, 3.8f, 14.0f, 1.0f);
            f.addRoundedRectangle(13.7f, 5.0f, 3.8f, 14.0f, 1.0f);
            break;
        case Icon::loop:
            addLine(l, { { 7.0f, 7.0f }, { 17.0f, 7.0f } });
            l.addCentredArc(17.0f, 12.0f, 5.0f, 5.0f, 0.0f, 0.0f, pi * 0.85f);
            addLine(l, { { 17.0f, 17.0f }, { 7.0f, 17.0f } });
            l.addCentredArc(7.0f, 12.0f, 5.0f, 5.0f, 0.0f, pi, pi * 1.85f, true);
            f.addTriangle(12.0f, 13.5f, 12.0f, 20.5f, 8.0f, 17.0f);
            break;
        case Icon::trainer:
            addLine(l, { { 4.0f, 19.0f }, { 9.0f, 19.0f }, { 9.0f, 14.5f }, { 14.0f, 14.5f }, { 14.0f, 10.0f }, { 19.0f, 10.0f } });
            addLine(l, { { 19.0f, 10.0f }, { 19.0f, 4.0f } });
            addLine(l, { { 16.2f, 6.6f }, { 19.0f, 3.8f }, { 21.8f, 6.6f } });
            break;
        case Icon::metronome:
            addLine(l, { { 9.5f, 4.0f }, { 14.5f, 4.0f }, { 18.0f, 20.0f }, { 6.0f, 20.0f } });
            l.closeSubPath();
            addLine(l, { { 12.0f, 16.0f }, { 18.5f, 6.0f } });
            break;
        case Icon::record:
            f.addEllipse(6.0f, 6.0f, 12.0f, 12.0f);
            break;
        case Icon::recordSettings:
            addLine(l, { { 5.0f, 8.0f }, { 19.0f, 8.0f } });
            addLine(l, { { 5.0f, 16.0f }, { 19.0f, 16.0f } });
            f.addEllipse(12.5f, 5.5f, 5.0f, 5.0f);
            f.addEllipse(6.5f, 13.5f, 5.0f, 5.0f);
            break;
        case Icon::library:
            addLine(l, { { 5.0f, 5.0f }, { 5.0f, 19.0f } });
            addLine(l, { { 9.5f, 5.0f }, { 9.5f, 19.0f } });
            addLine(l, { { 13.5f, 5.5f }, { 18.8f, 18.6f } });
            break;
        case Icon::open:
            addLine(l, { { 3.5f, 18.5f }, { 3.5f, 6.0f }, { 9.0f, 6.0f }, { 11.0f, 8.5f }, { 18.0f, 8.5f }, { 18.0f, 11.0f } });
            addLine(l, { { 3.5f, 18.5f }, { 6.8f, 11.0f }, { 21.0f, 11.0f }, { 17.8f, 18.5f } });
            l.closeSubPath();
            break;
        case Icon::save:
            addLine(l, { { 4.5f, 4.5f }, { 16.0f, 4.5f }, { 19.5f, 8.0f }, { 19.5f, 19.5f }, { 4.5f, 19.5f } });
            l.closeSubPath();
            l.addRectangle(8.0f, 13.0f, 8.0f, 6.5f);
            addLine(l, { { 8.0f, 4.5f }, { 8.0f, 8.5f }, { 14.0f, 8.5f }, { 14.0f, 4.5f } });
            break;
        case Icon::undo:
        case Icon::redo:
        {
            addLine(l, { { 9.0f, 5.0f }, { 4.5f, 9.5f }, { 9.0f, 14.0f } });
            l.startNewSubPath(4.5f, 9.5f);
            l.lineTo(14.0f, 9.5f);
            l.cubicTo(21.5f, 9.5f, 21.5f, 19.0f, 14.0f, 19.0f);
            l.lineTo(9.5f, 19.0f);
            if (icon == Icon::redo)
                l.applyTransform(juce::AffineTransform::scale(-1.0f, 1.0f, 12.0f, 12.0f));
            break;
        }
        case Icon::tuner:
            l.startNewSubPath(7.5f, 3.0f);
            l.lineTo(7.5f, 9.5f);
            l.cubicTo(7.5f, 15.5f, 16.5f, 15.5f, 16.5f, 9.5f);
            l.lineTo(16.5f, 3.0f);
            addLine(l, { { 12.0f, 14.0f }, { 12.0f, 21.0f } });
            break;
        case Icon::edit:
            addLine(l, { { 4.5f, 19.5f }, { 5.5f, 15.0f }, { 16.0f, 4.5f }, { 19.5f, 8.0f }, { 9.0f, 18.5f } });
            l.closeSubPath();
            break;
        case Icon::view:
            for (int i = 0; i < 4; ++i)
                addLine(l, { { 4.0f, 6.0f + 4.0f * static_cast<float>(i) }, { 20.0f, 6.0f + 4.0f * static_cast<float>(i) } });
            break;
        case Icon::measure: // notes on a grid
            l.addRectangle(4.0f, 4.5f, 16.0f, 15.0f);
            f.addRoundedRectangle(6.0f, 7.0f, 5.5f, 2.6f, 0.8f);
            f.addRoundedRectangle(10.5f, 10.7f, 7.5f, 2.6f, 0.8f);
            f.addRoundedRectangle(7.0f, 14.4f, 6.0f, 2.6f, 0.8f);
            break;
        case Icon::sheet: // a chord diagram
            addLine(l, { { 5.0f, 4.5f }, { 19.0f, 4.5f }, { 19.0f, 19.5f }, { 5.0f, 19.5f } });
            l.closeSubPath();
            addLine(l, { { 12.0f, 4.5f }, { 12.0f, 19.5f } });
            addLine(l, { { 5.0f, 12.0f }, { 19.0f, 12.0f } });
            f.addEllipse(9.3f, 5.6f, 5.4f, 5.4f);
            f.addEllipse(2.3f, 13.1f, 5.4f, 5.4f);
            break;
        case Icon::highway:
            addLine(l, { { 10.0f, 5.0f }, { 3.5f, 19.0f } });
            addLine(l, { { 14.0f, 5.0f }, { 20.5f, 19.0f } });
            f.addRoundedRectangle(10.0f, 7.0f, 4.0f, 2.0f, 0.6f);
            f.addRoundedRectangle(9.0f, 14.0f, 6.0f, 3.0f, 0.8f);
            break;
        case Icon::chevronDown:
            addLine(l, { { 6.0f, 9.0f }, { 12.0f, 15.0f }, { 18.0f, 9.0f } });
            break;
        case Icon::chevronUp:
            addLine(l, { { 6.0f, 15.0f }, { 12.0f, 9.0f }, { 18.0f, 15.0f } });
            break;
        case Icon::settings:
            l.addEllipse(8.5f, 8.5f, 7.0f, 7.0f);
            for (int i = 0; i < 8; ++i)
            {
                const auto angle = pi * 0.25f * static_cast<float>(i);
                const juce::Point<float> centre(12.0f, 12.0f);
                addLine(l, { centre.getPointOnCircumference(6.0f, angle), centre.getPointOnCircumference(8.8f, angle) });
            }
            break;
        case Icon::countIn:
            break; // text, see drawIcon
    }
    return s;
}
} // namespace

void drawIcon(juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto scale = juce::jmin(area.getWidth(), area.getHeight()) / 24.0f;
    g.setColour(colour);

    if (icon == Icon::countIn)
    {
        g.setFont(Theme::uiFont(11.5f * scale, true));
        g.drawText("1234", area.expanded(4.0f), juce::Justification::centred, false);
        return;
    }

    const auto shape = makeShape(icon);
    const auto transform = juce::AffineTransform::translation(-12.0f, -12.0f).scaled(scale).translated(area.getCentre());
    g.fillPath(shape.filled, transform);
    g.strokePath(shape.stroked,
                 juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), transform);
}

IconButton::IconButton(Icon icon, const juce::String& tooltip)
    : juce::Button(tooltip)
    , icon_(icon)
{
    setTooltip(tooltip);
    setTitle(tooltip);
}

void IconButton::setIcon(Icon icon)
{
    if (icon_ != icon)
    {
        icon_ = icon;
        repaint();
    }
}

void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto& palette = Theme::of(*this);
    const auto on = getToggleState();
    const auto bounds = getLocalBounds().toFloat();
    if ((on && filledWhenOn_) || highlighted || down)
    {
        g.setColour(on && filledWhenOn_ ? palette.accent : (down ? palette.line.brighter(0.1f) : palette.hover));
        g.fillRoundedRectangle(bounds, 5.0f);
    }

    auto colour = palette.text;
    if (on)
        colour = filledWhenOn_ ? palette.onAccent : (onColour_.isTransparent() ? palette.accent : onColour_);
    const auto size = juce::jmin(22.0f, juce::jmin(bounds.getWidth(), bounds.getHeight()) - 6.0f);
    drawIcon(g, icon_, bounds.withSizeKeepingCentre(size, size), colour.withMultipliedAlpha(isEnabled() ? 1.0f : 0.35f));
}

} // namespace toanjam
