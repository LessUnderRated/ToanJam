#include "app/VolumeKnobComponent.h"

#include <cmath>

namespace toanjam
{

namespace
{
constexpr float kStartAngle = juce::MathConstants<float>::pi * 7.0f / 6.0f; // 7 o'clock
constexpr float kEndAngle = juce::MathConstants<float>::pi * 17.0f / 6.0f;   // 5 o'clock
constexpr int kTickCount = 10;
constexpr float kMeterFloorDb = -48.0f;
constexpr float kMeterDecay = 0.86f;

juce::Point<float> pointOnCircle(juce::Point<float> centre, float radius, float angle)
{
    return { centre.x + std::sin(angle) * radius, centre.y - std::cos(angle) * radius };
}
} // namespace

VolumeKnobComponent::VolumeKnobComponent(juce::String label, bool showMeter)
    : label_(std::move(label)), showMeter_(showMeter)
{
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setRepaintsOnMouseActivity(true);
}

void VolumeKnobComponent::setLabel(juce::String label)
{
    if (label_ == label)
        return;
    label_ = std::move(label);
    if (!labelBounds_.isEmpty())
        repaint(labelBounds_.expanded(2));
}

void VolumeKnobComponent::setValue(float newValue, juce::NotificationType notification)
{
    newValue = juce::jlimit(0.0f, 1.0f, newValue);
    if (std::abs(newValue - value_) < 0.0005f)
        return;

    value_ = newValue;
    repaint(knobBounds_.expanded(2));

    if (notification != juce::dontSendNotification && onValueChange)
        onValueChange();
}

void VolumeKnobComponent::pushPeak(float peak)
{
    if (!showMeter_)
        return;
    const auto db = juce::Decibels::gainToDecibels(juce::jmax(0.0f, peak), kMeterFloorDb);
    const auto normalized = juce::jlimit(0.0f, 1.0f, (db - kMeterFloorDb) / -kMeterFloorDb);
    auto next = juce::jmax(normalized, meterDisplay_ * kMeterDecay);
    if (next < 0.002f)
        next = 0.0f;

    if (std::abs(next - meterDisplay_) < 0.004f && next == 0.0f)
        return;

    meterDisplay_ = next;
    if (!meterBounds_.isEmpty())
        repaint(meterBounds_.expanded(1));
}

void VolumeKnobComponent::resized()
{
    auto area = getLocalBounds().reduced(showMeter_ ? 10 : 6, showMeter_ ? 8 : 3);
    if (showMeter_)
    {
        meterBounds_ = area.removeFromTop(32).withSizeKeepingCentre(8, 32);
        area.removeFromTop(4);
    }
    else
    {
        meterBounds_ = {};
    }

    labelBounds_ = area.removeFromTop(14);
    area.removeFromTop(showMeter_ ? 4 : 2);
    knobBounds_ = area;
}

void VolumeKnobComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
    if (showMeter_)
        drawMeter(g);
    drawLabel(g);
    drawKnob(g);
}

void VolumeKnobComponent::drawMeter(juce::Graphics& g) const
{
    auto meter = meterBounds_.toFloat();
    g.setColour(juce::Colour(0xff0a0a0a));
    g.fillRect(meter);
    g.setColour(juce::Colour(0xff2a2a2a));
    g.drawRect(meter, 1.0f);

    if (meterDisplay_ <= 0.001f)
        return;

    auto fill = meter.reduced(1.0f);
    fill = fill.removeFromBottom(fill.getHeight() * meterDisplay_);
    g.setColour(juce::Colour(0xff3ee05a));
    g.fillRect(fill);
}

void VolumeKnobComponent::drawLabel(juce::Graphics& g) const
{
    g.setColour(juce::Colour(0xff8a8a8a));
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.drawFittedText(label_, labelBounds_, juce::Justification::centred, 1);
}

void VolumeKnobComponent::drawKnob(juce::Graphics& g) const
{
    const auto bounds = knobBounds_.toFloat();
    const auto centre = bounds.getCentre();
    const auto outer = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f - 1.0f;
    const auto tickOuter = outer;
    const auto tickInner = outer - 5.0f;
    const auto knobRadius = juce::jmax(8.0f, outer - 8.0f);

    g.setColour(juce::Colour(0xff6a6a6a));
    for (int i = 0; i < kTickCount; ++i)
    {
        const auto t = static_cast<float>(i) / static_cast<float>(kTickCount - 1);
        const auto angle = kStartAngle + t * (kEndAngle - kStartAngle);
        const auto endpoint = (i == 0 || i == kTickCount - 1);
        const auto inner = endpoint ? tickInner - 1.5f : tickInner;
        g.drawLine({ pointOnCircle(centre, inner, angle), pointOnCircle(centre, tickOuter, angle) },
                   endpoint ? 1.6f : 1.1f);
    }

    const auto knob = juce::Rectangle<float>(knobRadius * 2.0f, knobRadius * 2.0f).withCentre(centre);
    g.setColour(juce::Colour(0xff0c0c0c));
    g.fillEllipse(knob);

    const auto outline = isMouseOverOrDragging() ? juce::Colour(0xff4a4a4a) : juce::Colour(0xff2e2e2e);
    g.setColour(outline);
    g.drawEllipse(knob, 1.0f);

    const auto angle = angleForValue(value_);
    const auto tickStart = pointOnCircle(centre, knobRadius * 0.18f, angle);
    const auto tickEnd = pointOnCircle(centre, knobRadius * 0.82f, angle);
    g.setColour(juce::Colours::white);
    g.drawLine({ tickStart, tickEnd }, 2.0f);
}

float VolumeKnobComponent::angleForValue(float v) const
{
    return kStartAngle + juce::jlimit(0.0f, 1.0f, v) * (kEndAngle - kStartAngle);
}

void VolumeKnobComponent::mouseDown(const juce::MouseEvent&)
{
    dragStartValue_ = value_;
}

void VolumeKnobComponent::mouseDrag(const juce::MouseEvent& e)
{
    const auto pixels = -static_cast<float>(e.getDistanceFromDragStartY());
    const auto sensitivity = e.mods.isShiftDown() ? 220.0f : 90.0f;
    setValue(dragStartValue_ + pixels / sensitivity);
}

void VolumeKnobComponent::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const auto delta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;
    setValue(value_ + juce::jlimit(-1.0f, 1.0f, delta) * 0.05f);
}

} // namespace toanjam
