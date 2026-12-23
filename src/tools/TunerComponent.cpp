#include "tools/TunerComponent.h"

#include <cmath>

#include "app/Theme.h"
#include "modules/NoteEntry.h"

namespace toanjam
{

namespace
{
constexpr int kFrameHz = 40;
constexpr double kInTuneCents = 3.0;
constexpr double kNeedleSec = 0.07;   // time the needle takes to settle
constexpr double kHoldSec = 1.5;      // a reading stays readable after the note dies
constexpr float kGaugeSweep = 0.92f;  // radians each side of the middle for 50 cents
const juce::Colour kInTune(0xff43c47a);
const juce::Colour kNear(0xffe5b94b);

float angleFor(double cents)
{
    return static_cast<float>(juce::jlimit(-50.0, 50.0, cents) / 50.0) * kGaugeSweep;
}
} // namespace

TunerComponent::TunerComponent(SongDocument& document)
    : document_(document), timer_(*this, kFrameHz, [this] { tick(); })
{
    for (auto* button : { &chromaticButton_, &stringsButton_ })
    {
        addAndMakeVisible(*button);
        button->onClick = [this, button] { setPerString(button == &stringsButton_); };
    }
    chromaticButton_.setConnectedEdges(juce::Button::ConnectedOnRight);
    stringsButton_.setConnectedEdges(juce::Button::ConnectedOnLeft);

    referenceSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    referenceSlider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 92, 24);
    referenceSlider_.setRange(kMinReferenceHz, kMaxReferenceHz, 0.1);
    referenceSlider_.textFromValueFunction = [](double v) { return "A4 " + juce::String(v, v == std::round(v) ? 0 : 1) + " Hz"; };
    referenceSlider_.valueFromTextFunction = [](const juce::String& text)
    { return text.fromFirstOccurrenceOf("A4", false, true).retainCharacters("0123456789.").getDoubleValue(); };
    referenceSlider_.setDoubleClickReturnValue(true, 440.0);
    referenceSlider_.setValue(referenceHz_, juce::dontSendNotification);
    referenceSlider_.setTitle("Reference pitch");
    referenceSlider_.setTooltip("Reference pitch. Double-click for 440 Hz");
    referenceSlider_.onValueChange = [this]
    {
        referenceHz_ = referenceSlider_.getValue();
        std::fill(tuned_.begin(), tuned_.end(), false);
        repaint();
        if (onReferenceChanged)
            onReferenceChanged(referenceHz_);
    };
    addAndMakeVisible(referenceSlider_);

    document_.addListener(this);
    trackChanged();
    setPerString(true);
}

TunerComponent::~TunerComponent()
{
    document_.removeListener(this);
}

void TunerComponent::pushSamples(const float* samples, int numSamples, double sampleRate) noexcept
{
    sampleRate_.store(sampleRate, std::memory_order_relaxed);
    const auto scope = fifo_.write(juce::jmin(numSamples, fifo_.getFreeSpace()));
    std::copy_n(samples, scope.blockSize1, fifoData_.data() + scope.startIndex1);
    std::copy_n(samples + scope.blockSize1, scope.blockSize2, fifoData_.data() + scope.startIndex2);
}

void TunerComponent::setReferenceHz(double hertz)
{
    referenceSlider_.setValue(hertz, juce::sendNotificationSync);
}

void TunerComponent::setPerString(bool perString)
{
    perString_ = perString && !openPitches_.empty();
    chromaticButton_.setToggleState(!perString_, juce::dontSendNotification);
    stringsButton_.setToggleState(perString_, juce::dontSendNotification);
    reading_.reset();
    smoother_.reset();
    resized();
    repaint();
}

void TunerComponent::chooseString(std::optional<int> stringIndex)
{
    chosenString_ = stringIndex;
    repaint();
}

void TunerComponent::trackChanged()
{
    const auto score = document_.score();
    const auto index = document_.activeTrackIndex();
    std::vector<int> pitches;
    if (index < score->tracks.size() && !score->tracks[index].percussion)
        pitches = neckOf(score->tracks[index]).openPitches();
    stringsButton_.setEnabled(!pitches.empty());
    if (pitches == openPitches_)
        return;

    openPitches_ = std::move(pitches);
    tuned_.assign(openPitches_.size(), false);
    chosenString_.reset();
    setPerString(perString_);
}

void TunerComponent::tick()
{
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto elapsed = now - std::exchange(lastTickSec_, now);
    if (elapsed > 0.5)
    {
        // Back from being hidden: what waits in the queue is old.
        fifo_.read(fifo_.getNumReady());
        window_.clear();
        smoother_.reset();
    }

    const auto rate = sampleRate_.load(std::memory_order_relaxed);
    if (rate > 0.0 && (detector_ == nullptr || detector_->sampleRate() != rate))
        detector_ = std::make_unique<PitchDetector>(rate);

    {
        const auto scope = fifo_.read(fifo_.getNumReady());
        window_.insert(window_.end(), fifoData_.data() + scope.startIndex1, fifoData_.data() + scope.startIndex1 + scope.blockSize1);
        window_.insert(window_.end(), fifoData_.data() + scope.startIndex2, fifoData_.data() + scope.startIndex2 + scope.blockSize2);
    }
    PitchEstimate estimate;
    if (detector_ != nullptr)
    {
        const auto wanted = static_cast<std::size_t>(detector_->windowSize());
        if (window_.size() > wanted)
            window_.erase(window_.begin(), window_.end() - static_cast<std::ptrdiff_t>(wanted));
        if (window_.size() == wanted)
            estimate = detector_->detect(window_.data());
    }
    show(estimate, juce::jlimit(0.0, 0.1, elapsed));
}

void TunerComponent::show(const PitchEstimate& estimate, double elapsedSec)
{
    if (!estimate.isPitched())
    {
        silentSec_ += elapsedSec;
        if (silentSec_ > 0.25)
            smoother_.reset();
        if (reading_ && silentSec_ > kHoldSec)
        {
            reading_.reset();
            repaint();
        }
        return;
    }

    silentSec_ = 0.0;
    heardHz_ = smoother_.add(estimate.frequencyHz);
    const auto before = reading_;
    reading_ = perString_ ? readString(heardHz_, referenceHz_, openPitches_, chosenString_)
                          : readChromatic(heardHz_, referenceHz_);

    const auto sameNote = before && before->midi == reading_->midi;
    const auto settle = 1.0 - std::exp(-elapsedSec / kNeedleSec);
    needleCents_ = sameNote ? needleCents_ + (reading_->cents - needleCents_) * settle : reading_->cents;
    // Like a real strobe, the pattern drifts with the difference in frequency.
    strobePhase_ += (heardHz_ - reading_->targetHz) * elapsedSec;
    strobePhase_ -= std::floor(strobePhase_);
    if (reading_->stringIndex >= 0 && std::abs(needleCents_) < kInTuneCents)
        tuned_[static_cast<std::size_t>(reading_->stringIndex)] = true;

    repaint(gaugeArea_.getUnion(strobeArea_));
    if (!sameNote || (reading_->stringIndex >= 0 && std::abs(needleCents_) < kInTuneCents))
        repaint(stringsArea_);
}

juce::String TunerComponent::nameOf(int midi, bool withOctave) const
{
    const auto name = theory::spellInKey(theory::pitchClassOf(midi), 0);
    return withOctave ? juce::String(theory::pitchName(midi, name, settings_->values().middleCOctave)) : juce::String(name.text());
}

juce::Colour TunerComponent::stateColour() const
{
    const auto& palette = Theme::of(*this);
    const auto off = std::abs(needleCents_);
    const auto colour = off < kInTuneCents ? kInTune : (off < 15.0 ? kNear : palette.record);
    return palette.surface.getPerceivedBrightness() > 0.5f ? colour.darker(0.45f) : colour;
}

void TunerComponent::resized()
{
    auto area = getLocalBounds().reduced(16, 12);
    auto top = area.removeFromTop(26);
    chromaticButton_.setBounds(top.removeFromLeft(88));
    stringsButton_.setBounds(top.removeFromLeft(72));
    referenceSlider_.setBounds(top.removeFromRight(juce::jmin(220, top.getWidth() - 12)));

    area.removeFromTop(8);
    stringsArea_ = perString_ ? area.removeFromBottom(44) : juce::Rectangle<int>();
    if (perString_)
        area.removeFromBottom(10);
    strobeArea_ = area.removeFromBottom(juce::jlimit(14, 26, area.getHeight() / 10));
    area.removeFromBottom(10);
    gaugeArea_ = area;
}

void TunerComponent::paint(juce::Graphics& g)
{
    g.fillAll(Theme::of(*this).surface);
    drawGauge(g);
    drawStrobe(g);
    drawStrings(g);
}

void TunerComponent::drawGauge(juce::Graphics& g) const
{
    const auto& palette = Theme::of(*this);
    const auto area = gaugeArea_.toFloat();
    // The largest arc that leaves its sides and the text under the note inside the area.
    const auto radius = juce::jmin((area.getWidth() * 0.5f - 24.0f) / std::sin(kGaugeSweep), (area.getHeight() - 62.0f) / 0.82f);
    const juce::Point<float> pivot(area.getCentreX(), area.getY() + 16.0f + radius);
    const auto live = reading_ && silentSec_ < 0.3;
    const auto colour = reading_ ? stateColour().withMultipliedAlpha(live ? 1.0f : 0.55f) : palette.muted;

    juce::Path band;
    band.addCentredArc(pivot.x, pivot.y, radius - 5.0f, radius - 5.0f, 0.0f, angleFor(-kInTuneCents), angleFor(kInTuneCents), true);
    g.setColour(kInTune.withAlpha(reading_ && std::abs(needleCents_) < kInTuneCents ? 0.9f : 0.35f));
    g.strokePath(band, juce::PathStrokeType(10.0f));

    for (int cents = -50; cents <= 50; cents += 5)
    {
        const auto angle = angleFor(cents);
        const auto major = cents % 25 == 0;
        const auto length = major ? 16.0f : (cents % 10 == 0 ? 10.0f : 6.0f);
        g.setColour(major ? palette.text.withAlpha(0.8f) : palette.muted.withAlpha(0.7f));
        g.drawLine({ pivot.getPointOnCircumference(radius, angle), pivot.getPointOnCircumference(radius - length, angle) },
                   major ? 2.0f : 1.2f);
        if (major)
        {
            g.setColour(palette.muted);
            g.setFont(Theme::uiFont(12.0f));
            g.drawText(cents > 0 ? "+" + juce::String(cents) : juce::String(cents),
                       juce::Rectangle<float>(40.0f, 14.0f).withCentre(pivot.getPointOnCircumference(radius + 9.0f, angle)),
                       juce::Justification::centred, false);
        }
    }

    // The note and its numbers fill the space inside the arc.
    const auto noteSize = juce::jlimit(40.0f, 150.0f, radius * 0.42f);
    const auto noteArea = juce::Rectangle<float>(area.getWidth(), noteSize)
                              .withCentre({ pivot.x, pivot.y - radius * 0.40f });
    if (reading_)
    {
        const auto angle = angleFor(needleCents_);
        g.setColour(colour);
        g.drawLine({ pivot.getPointOnCircumference(radius * 0.70f, angle), pivot.getPointOnCircumference(radius - 2.0f, angle) }, 4.0f);

        g.setColour(live ? palette.text : palette.muted);
        g.setFont(Theme::uiFont(noteSize, true));
        const auto name = nameOf(reading_->midi, false);
        g.drawText(name, noteArea, juce::Justification::centred, false);
        const auto width = juce::GlyphArrangement::getStringWidth(Theme::uiFont(noteSize, true), name);
        g.setFont(Theme::uiFont(noteSize * 0.32f));
        g.setColour(palette.muted);
        g.drawText(nameOf(reading_->midi, true).substring(name.length()),
                   juce::Rectangle<float>(noteSize, noteSize * 0.4f).withPosition(pivot.x + width * 0.5f + 3.0f, noteArea.getBottom() - noteSize * 0.52f),
                   juce::Justification::centredLeft, false);

        g.setFont(Theme::uiFont(17.0f, true));
        g.setColour(colour);
        const auto off = juce::String(needleCents_, 1);
        const auto verdict = std::abs(needleCents_) < kInTuneCents ? juce::String("In tune")
                                                                   : juce::String(needleCents_ < 0.0 ? "Tune up" : "Tune down");
        auto line = juce::Rectangle<float>(area.getWidth(), 22.0f).withCentre({ pivot.x, noteArea.getBottom() + 14.0f });
        g.drawText(verdict, line, juce::Justification::centred, false);
        g.setFont(Theme::uiFont(13.0f));
        g.setColour(palette.muted);
        g.drawText((needleCents_ > 0.0 ? "+" : "") + off + " cents     " + juce::String(heardHz_, 1) + " Hz     target "
                       + juce::String(reading_->targetHz, 1) + " Hz",
                   line.translated(0.0f, 21.0f), juce::Justification::centred, false);
    }
    else
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(20.0f));
        g.drawText("Play a string", noteArea, juce::Justification::centred, false);
    }
}

void TunerComponent::drawStrobe(juce::Graphics& g) const
{
    const auto& palette = Theme::of(*this);
    const auto area = strobeArea_.toFloat();
    juce::Path frame;
    frame.addRoundedRectangle(area, 4.0f);
    g.setColour(palette.background);
    g.fillPath(frame);
    if (!reading_ || silentSec_ > 0.3)
        return;

    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(frame);
    constexpr auto period = 44.0f;
    g.setColour(stateColour().withAlpha(0.85f));
    for (auto x = area.getX() + static_cast<float>(strobePhase_ - 1.0) * period; x < area.getRight(); x += period)
        g.fillRect(x, area.getY(), period * 0.5f, area.getHeight());
}

juce::Rectangle<float> TunerComponent::stringArea(int stringIndex) const
{
    const auto count = static_cast<float>(juce::jmax<std::size_t>(1, openPitches_.size()));
    const auto width = juce::jmin(76.0f, static_cast<float>(stringsArea_.getWidth()) / count);
    const auto left = static_cast<float>(stringsArea_.getCentreX()) - width * count * 0.5f;
    return juce::Rectangle<float>(left + width * static_cast<float>(stringIndex), static_cast<float>(stringsArea_.getY()),
                                  width, static_cast<float>(stringsArea_.getHeight())).reduced(3.0f, 2.0f);
}

void TunerComponent::drawStrings(juce::Graphics& g) const
{
    if (!perString_)
        return;
    const auto& palette = Theme::of(*this);
    for (int s = 0; s < static_cast<int>(openPitches_.size()); ++s)
    {
        const auto area = stringArea(s);
        const auto active = reading_ && reading_->stringIndex == s;
        const auto chosen = chosenString_ == s;
        const auto tuned = tuned_[static_cast<std::size_t>(s)];
        g.setColour(active ? palette.hover : palette.raised);
        g.fillRoundedRectangle(area, 6.0f);
        if (chosen || active)
        {
            g.setColour(chosen ? palette.accent : palette.muted);
            g.drawRoundedRectangle(area.reduced(0.75f), 6.0f, 1.5f);
        }
        g.setColour(active ? palette.text : palette.muted.interpolatedWith(palette.text, 0.35f));
        g.setFont(Theme::uiFont(16.0f, true));
        g.drawText(nameOf(openPitches_[static_cast<std::size_t>(s)], true), area.withTrimmedBottom(6.0f), juce::Justification::centred, false);
        g.setColour(tuned ? kInTune : palette.line);
        g.fillRoundedRectangle(area.withTrimmedTop(area.getHeight() - 7.0f).reduced(area.getWidth() * 0.28f, 1.5f), 2.0f);
    }
}

void TunerComponent::mouseDown(const juce::MouseEvent& event)
{
    for (int s = 0; perString_ && s < static_cast<int>(openPitches_.size()); ++s)
        if (stringArea(s).contains(event.position))
            chooseString(chosenString_ == s ? std::nullopt : std::optional(s));
}

} // namespace toanjam
