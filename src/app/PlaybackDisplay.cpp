#include "app/PlaybackDisplay.h"

#include "app/Theme.h"

namespace toanjam
{

PlaybackDisplay::PlaybackDisplay(const SongDocument& document, const TransportEngine& transport)
    : document_(document)
    , transport_(transport)
{
    setTooltip("Click to switch between bars and time");
    update();
}

void PlaybackDisplay::update()
{
    const auto song = document_.song();
    const auto time = transport_.getPositionSec();
    juce::String position;

    if (const auto count = transport_.getCountInBeatsRemaining(); count > 0)
    {
        position = "-" + juce::String(count);
    }
    else if (showBars_ && !song->beats.empty())
    {
        const auto next = std::upper_bound(song->beats.begin(), song->beats.end(), time,
                                           [](double t, const BeatMarker& beat) { return t < beat.timeSec; });
        const auto beat = next == song->beats.begin() ? next : next - 1;
        const auto after = beat + 1;
        const auto length = after != song->beats.end() ? after->timeSec - beat->timeSec : 0.5;
        const auto hundredths = juce::jlimit(0, 99, static_cast<int>(100.0 * (time - beat->timeSec) / juce::jmax(0.001, length)));
        position = juce::String(beat->measureIndex + 1) + "." + juce::String(beat->beatInMeasure + 1) + "."
            + juce::String(hundredths).paddedLeft('0', 2);
    }
    else
    {
        const auto tenths = static_cast<int>(time * 10.0);
        position = juce::String(tenths / 600) + ":" + juce::String(tenths / 10 % 60).paddedLeft('0', 2) + "."
            + juce::String(tenths % 10);
    }

    const auto signature = song->timeSignatureAt(time);
    const auto meter = juce::String(signature.numerator) + "/" + juce::String(signature.denominator);
    const auto tempo = juce::String(juce::roundToInt(song->bpmAt(time) * transport_.getPlaybackRate())) + " bpm";
    if (position != position_ || meter != meter_ || tempo != tempo_)
    {
        position_ = position;
        meter_ = meter;
        tempo_ = tempo;
        repaint();
    }
}

void PlaybackDisplay::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    auto area = getLocalBounds();
    g.setColour(palette.background);
    g.fillRoundedRectangle(area.toFloat(), 5.0f);

    auto left = area.reduced(10, 4).removeFromLeft(62);
    g.setFont(Theme::uiFont(12.0f));
    g.setColour(palette.muted);
    g.drawText(meter_, left.removeFromTop(left.getHeight() / 2), juce::Justification::centredLeft);
    g.drawText(tempo_, left, juce::Justification::centredLeft);

    g.setColour(palette.text);
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 22.0f, juce::Font::bold)));
    g.drawText(position_, area.withTrimmedRight(12), juce::Justification::centredRight, false);
}

void PlaybackDisplay::mouseUp(const juce::MouseEvent& event)
{
    if (event.mouseWasClicked())
    {
        showBars_ = !showBars_;
        update();
    }
}

} // namespace toanjam
