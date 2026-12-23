#include "modules/FretboardPanel.h"

#include "app/Theme.h"

namespace toanjam
{

FretboardPanel::FretboardPanel(SongDocument& document, TransportEngine& transport)
    : ModulePanel(document, transport), toolbar_(document)
{
    addAndMakeVisible(toolbar_);
    addAndMakeVisible(neck_);
    toolbar_.addTool(intervals_);
    toolbar_.addTool(leftHanded_);
    intervals_.setTooltip("Show the distance from the scale root instead of note names");
    intervals_.onClick = leftHanded_.onClick = [this]
    {
        auto values = settings_->values();
        values.labels = intervals_.getToggleState() ? NoteLabels::intervals : NoteLabels::names;
        values.leftHanded = leftHanded_.getToggleState();
        settings_->set(values);
    };
    neck_.onClick = [this](StringFret position) { toggle(position); };
}

void FretboardPanel::toggle(StringFret position)
{
    if (isPlaying())
        return;
    editNotes(document_, "Toggle note", [&](Score& score)
    { return toggleNote(score, document_.cursor(), position, settings_->values().entryDuration); });
}

void FretboardPanel::contentChanged()
{
    const auto& values = settings_->values();
    intervals_.setToggleState(values.labels == NoteLabels::intervals, juce::dontSendNotification);
    leftHanded_.setToggleState(values.leftHanded, juce::dontSendNotification);

    const auto* track = activeTrack();
    neck_.setVisible(track != nullptr && !track->percussion);
    repaint();
    if (!neck_.isVisible())
        return;

    const auto neck = neckOf(*track);
    neck_.setNeck(neck);
    neck_.setLeftHanded(values.leftHanded);
    neck_.setMiddleCOctave(values.middleCOctave);

    std::vector<NeckView::Mark> marks;
    if (const auto scale = values.scale())
    {
        const auto accent = Theme::of(*this).accent;
        for (int s = 0; s < neck.strings(); ++s)
            for (int fret = 0; fret <= neck.lastFret(); ++fret)
                if (const auto pitch = neck.pitch(s, fret); const auto interval = scale->intervalOf(pitch))
                {
                    const auto root = interval->semitones == 0;
                    marks.push_back({ { s, fret }, labelFor(pitch, {}), root ? accent : juce::Colour(0xff4b4038),
                                      root ? Theme::of(*this).onAccent : juce::Colour(0xffe9e2d6), true });
                }
    }
    neck_.setScaleMarks(std::move(marks));
}

void FretboardPanel::playbackMoved(double, bool)
{
    const auto* track = activeTrack();
    if (track == nullptr)
        return;

    const auto positions = currentNotes();
    if (track->percussion)
    {
        juce::StringArray names;
        for (const auto position : positions)
            names.addIfNotAlreadyThere(theory::drumName(position.fret));
        const auto text = names.isEmpty() ? juce::String("Drums have no frets. Use the piano or matrix to edit them.")
                                          : names.joinIntoString(", ");
        if (std::exchange(drumText_, text) != text)
            repaint();
        return;
    }

    std::vector<int> pitches;
    for (const auto position : positions)
        pitches.push_back(soundingPitch(*track, position));
    std::vector<NeckView::Mark> marks;
    const auto fill = trackColour();
    for (std::size_t i = 0; i < positions.size(); ++i)
        marks.push_back({ positions[i], labelFor(pitches[i], pitches), fill, fill.contrasting(0.9f) });
    neck_.setNotes(std::move(marks));
}

void FretboardPanel::paintOverChildren(juce::Graphics& g)
{
    if (neck_.isVisible())
        return;
    g.setColour(Theme::of(*this).muted);
    g.setFont(Theme::uiFont(15.0f));
    g.drawText(drumText_, getLocalBounds().withTrimmedTop(PanelToolbar::kHeight), juce::Justification::centred);
}

void FretboardPanel::resized()
{
    auto area = getLocalBounds();
    toolbar_.setBounds(area.removeFromTop(PanelToolbar::kHeight));
    neck_.setBounds(area);
}

} // namespace toanjam
