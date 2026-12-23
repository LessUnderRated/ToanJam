#include "modules/LevelMeter.h"

#include <cmath>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr float kFallDbPerSec = 26.0f;
constexpr double kHoldSec = 1.3;

// Even spacing in decibels wastes half the travel on near silence; this gives the top 20 dB
// about two thirds of it.
constexpr float kCurve = 2.2f;
} // namespace

float faderPosition(float decibels)
{
    const auto even = (decibels - MeterBallistics::kFloorDb) / (kFaderTopDb - MeterBallistics::kFloorDb);
    return std::pow(juce::jlimit(0.0f, 1.0f, even), kCurve);
}

float faderDecibels(float position)
{
    const auto even = std::pow(juce::jlimit(0.0f, 1.0f, position), 1.0f / kCurve);
    return MeterBallistics::kFloorDb + even * (kFaderTopDb - MeterBallistics::kFloorDb);
}

bool MeterBallistics::advance(float peak, double elapsedSec)
{
    const auto beforeLevel = levelDb_;
    const auto beforeHold = holdDb_;
    const auto fall = kFallDbPerSec * static_cast<float>(elapsedSec);
    const auto db = juce::Decibels::gainToDecibels(peak, kFloorDb);
    levelDb_ = juce::jmax(db, levelDb_ - fall, kFloorDb);
    if (db >= holdDb_)
    {
        holdDb_ = db;
        holdLeftSec_ = kHoldSec;
    }
    else if ((holdLeftSec_ -= elapsedSec) <= 0.0)
    {
        holdDb_ = juce::jmax(levelDb_, holdDb_ - fall);
    }
    return levelDb_ != beforeLevel || holdDb_ != beforeHold;
}

void LevelMeter::advance(float peak, double elapsedSec)
{
    if (ballistics_.advance(peak, elapsedSec))
        repaint();
}

void LevelMeter::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto area = getLocalBounds().toFloat();
    g.setColour(palette.background);
    g.fillRoundedRectangle(area, 2.0f);

    const auto yAt = [&](float db) { return area.getBottom() - faderPosition(db) * area.getHeight(); };
    const auto fill = area.reduced(1.0f, 0.0f).withTop(yAt(ballistics_.levelDb()));
    if (fill.getHeight() > 0.5f)
    {
        juce::ColourGradient gradient(juce::Colour(0xff3fae6a), 0.0f, area.getBottom(), palette.record, 0.0f, area.getY(), false);
        gradient.addColour(faderPosition(-12.0f), juce::Colour(0xff57c77f));
        gradient.addColour(faderPosition(-3.0f), juce::Colour(0xffe5b94b));
        g.setGradientFill(gradient);
        g.fillRect(fill);
    }
    if (const auto hold = ballistics_.holdDb(); hold > MeterBallistics::kFloorDb + 1.0f)
    {
        g.setColour(hold > -0.1f ? palette.record : palette.text.withAlpha(0.85f));
        g.fillRect(area.getX() + 1.0f, yAt(hold), area.getWidth() - 2.0f, 1.5f);
    }
}

} // namespace toanjam
