#include "tools/SpeedTrainerPanel.h"

#include <algorithm>
#include <cmath>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kFieldHeight = 26;

void setUpNumber(juce::Slider& slider, const juce::String& title, double low, double high, double value, const juce::String& suffix)
{
    slider.setSliderStyle(juce::Slider::IncDecButtons);
    slider.setIncDecButtonsMode(juce::Slider::incDecButtonsDraggable_Vertical);
    slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 58, kFieldHeight);
    slider.setRange(low, high, 1.0);
    slider.setTextValueSuffix(suffix);
    slider.setValue(value, juce::dontSendNotification);
    slider.setTitle(title);
}
} // namespace

std::vector<double> trainerRates(const SpeedTrainer& trainer)
{
    std::vector<double> rates;
    const auto step = std::max(0.01, trainer.step);
    for (int i = 0; trainer.startRate + step * i < trainer.targetRate - 1.0e-6; ++i)
        rates.push_back(trainer.startRate + step * i);
    rates.push_back(std::max(trainer.startRate, trainer.targetRate));
    return rates;
}

SpeedTrainerPanel::SpeedTrainerPanel(SongDocument& document, TransportEngine& transport) : ModulePanel(document, transport)
{
    const auto initial = transport_.getSpeedTrainer();
    setUpNumber(fromBar_, "First bar", 1, 1, 1, {});
    setUpNumber(toBar_, "Last bar", 1, 1, 1, {});
    setUpNumber(startRate_, "Start speed", 25, 150, initial.startRate * 100.0, "%");
    setUpNumber(step_, "Speed step", 1, 50, initial.step * 100.0, "%");
    setUpNumber(repeats_, "Loops per step", 1, 20, initial.repeatsPerStep, {});
    setUpNumber(targetRate_, "Target speed", 25, 200, initial.targetRate * 100.0, "%");

    for (auto* label : { &fromLabel_, &toLabel_, &startLabel_, &stepLabel_, &repeatsLabel_, &targetLabel_ })
    {
        label->setFont(Theme::uiFont(13.0f));
        label->setBorderSize({});
        addAndMakeVisible(*label);
    }
    for (auto* slider : { &fromBar_, &toBar_, &startRate_, &step_, &repeats_, &targetRate_ })
        addAndMakeVisible(*slider);
    addAndMakeVisible(hereButton_);
    addAndMakeVisible(startButton_);

    fromBar_.onValueChange = [this]
    {
        if (toBar_.getValue() < fromBar_.getValue())
            toBar_.setValue(fromBar_.getValue(), juce::dontSendNotification);
        loopBars();
    };
    toBar_.onValueChange = [this]
    {
        if (fromBar_.getValue() > toBar_.getValue())
            fromBar_.setValue(toBar_.getValue(), juce::dontSendNotification);
        loopBars();
    };
    hereButton_.setTooltip("Start the loop at the bar being played, keeping its length");
    hereButton_.onClick = [this]
    {
        const auto length = toBar_.getValue() - fromBar_.getValue();
        const auto bar = scorePositionAt(*document_.score(), document_.timeline(), transport_.getPositionSec()).measureIndex + 1;
        fromBar_.setValue(bar, juce::dontSendNotification);
        toBar_.setValue(bar + length, juce::dontSendNotification);
        loopBars();
    };
    startRate_.onValueChange = [this]
    {
        if (targetRate_.getValue() < startRate_.getValue())
            targetRate_.setValue(startRate_.getValue(), juce::dontSendNotification);
        repaint();
    };
    targetRate_.onValueChange = [this]
    {
        if (startRate_.getValue() > targetRate_.getValue())
            startRate_.setValue(targetRate_.getValue(), juce::dontSendNotification);
        repaint();
    };
    step_.onValueChange = repeats_.onValueChange = [this] { repaint(); };
    startButton_.onClick = [this] { start(); };
}

SpeedTrainer SpeedTrainerPanel::trainer() const
{
    SpeedTrainer trainer;
    trainer.startRate = startRate_.getValue() / 100.0;
    trainer.targetRate = targetRate_.getValue() / 100.0;
    trainer.step = step_.getValue() / 100.0;
    trainer.repeatsPerStep = juce::roundToInt(repeats_.getValue());
    return trainer;
}

void SpeedTrainerPanel::apply(bool enabled)
{
    auto settings = trainer();
    settings.enabled = enabled;
    if (enabled)
    {
        if (!transport_.getLoopRegion().isActive())
            loopBars();
        transport_.setPlaybackRate(settings.startRate);
    }
    transport_.setSpeedTrainer(settings);
    startButton_.setButtonText(enabled ? "Stop" : "Start");
    startButton_.setToggleState(enabled, juce::dontSendNotification);
    for (auto* slider : { &startRate_, &step_, &repeats_, &targetRate_ })
        slider->setEnabled(!enabled);
    repaint();
}

void SpeedTrainerPanel::start()
{
    if (transport_.getSpeedTrainer().enabled)
    {
        transport_.pause();
        apply(false);
        return;
    }
    apply(true);
    transport_.seek(transport_.getLoopRegion().startSec);
    transport_.play();
}

void SpeedTrainerPanel::loopBars()
{
    const auto startOf = [this](int bar, bool end)
    {
        for (const auto& played : document_.timeline())
            if (played.measureIndex == bar)
                return end ? played.endSec : played.startSec;
        return 0.0;
    };
    transport_.setLoopRegion(startOf(juce::roundToInt(fromBar_.getValue()) - 1, false),
                             startOf(juce::roundToInt(toBar_.getValue()) - 1, true), true);
    shownLoop_ = transport_.getLoopRegion();
    repaint();
}

void SpeedTrainerPanel::readLoop()
{
    shownLoop_ = transport_.getLoopRegion();
    if (!shownLoop_.isActive())
        return;
    const auto& score = *document_.score();
    const auto& timeline = document_.timeline();
    // A hair inside the edges, so a loop that ends on a barline does not claim the next bar.
    const auto from = scorePositionAt(score, timeline, shownLoop_.startSec + 0.02).measureIndex + 1;
    const auto to = scorePositionAt(score, timeline, shownLoop_.endSec - 0.02).measureIndex + 1;
    fromBar_.setValue(from, juce::dontSendNotification);
    toBar_.setValue(juce::jmax(from, to), juce::dontSendNotification);
    repaint();
}

void SpeedTrainerPanel::contentChanged()
{
    const auto bars = juce::jmax(1, static_cast<int>(document_.score()->measures.size()));
    if (juce::roundToInt(toBar_.getMaximum()) != bars)
    {
        // JUCE sliders need a range wider than nothing even for a one-bar song.
        for (auto* slider : { &fromBar_, &toBar_ })
            slider->setRange(1.0, juce::jmax(2, bars), 1.0);
        fromBar_.setValue(1, juce::dontSendNotification);
        toBar_.setValue(juce::jmin(4, bars), juce::dontSendNotification);
    }
    readLoop();
    repaint();
}

void SpeedTrainerPanel::playbackMoved(double positionSec, bool)
{
    const auto loop = shownLoop_;
    const auto progress = loop.isActive() ? juce::jlimit(0.0, 1.0, (positionSec - loop.startSec) / (loop.endSec - loop.startSec)) : 0.0;
    if (std::abs(progress - loopProgress_) * chartArea_.getWidth() < 0.5)
        return;
    loopProgress_ = progress;
    repaint(chartArea_);
}

void SpeedTrainerPanel::frame()
{
    const auto loop = transport_.getLoopRegion();
    if (loop.startSec != shownLoop_.startSec || loop.endSec != shownLoop_.endSec || loop.enabled != shownLoop_.enabled)
        readLoop();
    if (const auto rate = transport_.getPlaybackRate(); std::abs(rate - shownRate_) > 1.0e-4)
    {
        shownRate_ = rate;
        repaint();
    }
}

int SpeedTrainerPanel::currentStep() const
{
    if (!transport_.getSpeedTrainer().enabled)
        return -1;
    const auto rates = trainerRates(trainer());
    const auto closest = std::min_element(rates.begin(), rates.end(), [this](double a, double b)
    { return std::abs(a - shownRate_) < std::abs(b - shownRate_); });
    return static_cast<int>(closest - rates.begin());
}

juce::String SpeedTrainerPanel::clock(double seconds) const
{
    const auto total = juce::roundToInt(seconds);
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}

void SpeedTrainerPanel::resized()
{
    auto area = getLocalBounds().reduced(18, 14);
    constexpr int fieldWidth = 112;
    auto row = area.removeFromTop(kFieldHeight);
    const auto place = [&row](juce::Component& component, int width, int gap)
    {
        component.setBounds(row.removeFromLeft(width));
        row.removeFromLeft(gap);
    };
    startButton_.setBounds(row.removeFromRight(92));
    place(fromLabel_, 56, 6);
    place(fromBar_, fieldWidth, 10);
    place(toLabel_, 38, 6);
    place(toBar_, fieldWidth, 12);
    hereButton_.setBounds(row.removeFromLeft(juce::jmin(106, row.getWidth() - 12)));

    area.removeFromTop(16);
    auto labels = area.removeFromTop(18);
    row = area.removeFromTop(kFieldHeight);
    const auto column = labels.getWidth() / 4;
    for (const auto& [label, slider] : { std::pair { &startLabel_, &startRate_ }, std::pair { &stepLabel_, &step_ },
                                         std::pair { &repeatsLabel_, &repeats_ }, std::pair { &targetLabel_, &targetRate_ } })
    {
        label->setBounds(labels.removeFromLeft(column));
        slider->setBounds(row.removeFromLeft(column).withWidth(juce::jmin(fieldWidth, column - 8)));
    }
    area.removeFromTop(14);
    summaryArea_ = area.removeFromBottom(22);
    area.removeFromBottom(6);
    chartArea_ = area;
}

void SpeedTrainerPanel::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);

    const auto settings = trainer();
    const auto rates = trainerRates(settings);
    const auto current = currentStep();
    const auto area = chartArea_.toFloat();
    const auto count = static_cast<float>(rates.size());
    const auto width = juce::jmin(area.getWidth() / count, 120.0f);
    const auto labelHeight = 16.0f;
    const auto tallest = area.getHeight() - labelHeight;
    for (std::size_t i = 0; i < rates.size(); ++i)
    {
        // Heights start above zero, so small steps still read as a climb.
        const auto climb = rates.back() > rates.front() ? (rates[i] - rates.front()) / (rates.back() - rates.front()) : 1.0;
        const auto height = tallest * static_cast<float>(0.25 + 0.75 * climb);
        const auto bar = juce::Rectangle<float>(area.getX() + width * static_cast<float>(i), area.getBottom() - height, width - 4.0f, height);
        const auto done = static_cast<int>(i) < current;
        const auto now = static_cast<int>(i) == current;
        g.setColour(done ? palette.accent.withAlpha(0.45f) : palette.raised);
        g.fillRoundedRectangle(bar, 3.0f);
        if (now)
        {
            const juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(bar.withWidth(bar.getWidth() * static_cast<float>(loopProgress_)).toNearestIntEdges());
            g.setColour(palette.accent);
            g.fillRoundedRectangle(bar, 3.0f);
        }
        if (now)
        {
            g.setColour(palette.accent);
            g.drawRoundedRectangle(bar.reduced(0.5f), 3.0f, 1.0f);
        }
        const auto every = juce::jmax(1, juce::roundToInt(std::ceil(38.0f / width)));
        if (static_cast<int>(i) % every == 0 || now)
        {
            g.setColour(now ? palette.text : palette.muted);
            g.setFont(Theme::uiFont(12.0f, now));
            g.drawText(juce::String(juce::roundToInt(rates[i] * 100.0)) + "%",
                       bar.withHeight(labelHeight).translated(0.0f, -labelHeight).expanded(12.0f, 0.0f), juce::Justification::centred, false);
        }
    }

    auto total = 0.0;
    const auto length = shownLoop_.isActive() ? shownLoop_.endSec - shownLoop_.startSec : 0.0;
    for (const auto rate : rates)
        total += length / rate * settings.repeatsPerStep;
    g.setFont(Theme::uiFont(13.0f));
    g.setColour(palette.muted);
    const auto loops = static_cast<int>(rates.size()) * settings.repeatsPerStep;
    const auto plan = juce::String(static_cast<int>(rates.size())) + (rates.size() == 1 ? " step, " : " steps, ") + juce::String(loops)
                      + (loops == 1 ? " loop" : " loops") + (total > 0.0 ? ", " + clock(total) + " in all" : juce::String());
    g.drawText(plan, summaryArea_, juce::Justification::centredLeft, false);
    g.setColour(palette.text);
    if (current >= 0)
        g.drawText("Now at " + juce::String(juce::roundToInt(shownRate_ * 100.0)) + "%, step " + juce::String(current + 1) + " of "
                       + juce::String(static_cast<int>(rates.size())), summaryArea_, juce::Justification::centredRight, false);
}

} // namespace toanjam
