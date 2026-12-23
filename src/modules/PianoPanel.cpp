#include "modules/PianoPanel.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kNoMidiId = 1;
}

PianoPanel::PianoPanel(SongDocument& document, TransportEngine& transport)
    : ModulePanel(document, transport), toolbar_(document)
{
    addAndMakeVisible(toolbar_);
    toolbar_.addTool(midiBox_, 150);
    midiBox_.setTitle("MIDI input");
    midiBox_.setTooltip("MIDI keyboard for entering notes at the cursor");
    midiBox_.onChange = [this]
    {
        const auto index = midiBox_.getSelectedId() - kNoMidiId - 1;
        midiDevice_ = index >= 0 && index < midiDevices_.size() ? midiDevices_[index].identifier : juce::String();
        openMidi();
    };
    midiChanges_ = juce::MidiDeviceListConnection::make([this] { fillMidiBox(); });
    fillMidiBox();
    midi_.onKeyDown = [this](int key) { enterFromMidi(key); };
    midi_.onAllKeysUp = [this]
    { document_.setCursor(steppedCursor(*document_.score(), document_.cursor(), 1)); };

    viewport_.setViewedComponent(&keyboard_, false);
    viewport_.setScrollBarsShown(false, true);
    addAndMakeVisible(viewport_);
    addChildComponent(pads_);
    keyboard_.onClick = pads_.onClick = [this](int key) { toggle(key); };
}

void PianoPanel::fillMidiBox()
{
    midiDevices_ = juce::MidiInput::getAvailableDevices();
    midiBox_.clear(juce::dontSendNotification);
    midiBox_.addItem("No MIDI input", kNoMidiId);
    auto selected = kNoMidiId;
    for (int i = 0; i < midiDevices_.size(); ++i)
    {
        midiBox_.addItem(midiDevices_[i].name, kNoMidiId + 1 + i);
        if (midiDevices_[i].identifier == midiDevice_)
            selected = kNoMidiId + 1 + i;
    }
    if (selected == kNoMidiId)
        midiDevice_.clear(); // unplugged
    midiBox_.setSelectedId(selected, juce::dontSendNotification);
}

void PianoPanel::openMidi()
{
    // Windows hands a MIDI port to one user at a time, so keep it only while on show.
    if (!isVisible())
        midi_.close();
    else if (!midi_.open(midiDevice_))
        midiBox_.setText(midiBox_.getText() + " (in use)", juce::dontSendNotification);
}

void PianoPanel::visibilityChanged()
{
    openMidi();
}

void PianoPanel::toggle(int pitch)
{
    if (isPlaying())
        return;
    editNotes(document_, "Toggle note", [&](Score& score)
    { return togglePitch(score, document_.cursor(), pitch, settings_->values().entryDuration); });
}

void PianoPanel::enterFromMidi(int pitch)
{
    const auto* track = activeTrack();
    if (track == nullptr || isPlaying())
        return;
    for (const auto position : currentNotes())
        if (soundingPitch(*track, position) == pitch)
            return; // already there, and a keyboard only adds
    toggle(pitch);
}

void PianoPanel::songReplaced()
{
    scrolledTrack_.reset();
    ModulePanel::songReplaced();
}

void PianoPanel::contentChanged()
{
    const auto* track = activeTrack();
    const auto drums = track != nullptr && track->percussion;
    pads_.setVisible(drums);
    viewport_.setVisible(!drums);
    if (track == nullptr)
        return;
    if (drums)
    {
        std::set<int> used;
        for (const auto& measure : track->measures)
            for (const auto& voice : measure.voices)
                for (const auto& beat : voice.beats)
                    for (const auto& note : beat.notes)
                        used.insert(note.fret);
        pads_.setKeysInUse(used);
        return;
    }

    const auto& values = settings_->values();
    const auto neck = neckOf(*track);
    keyboard_.setMiddleCOctave(values.middleCOctave);
    if (neck.strings() > 0)
    {
        const auto open = neck.openPitches();
        keyboard_.setPlayableRange(*std::min_element(open.begin(), open.end()),
                                   *std::max_element(open.begin(), open.end()) + neck.lastFret());
    }

    std::map<int, KeyboardView::Mark> marks;
    if (const auto scale = values.scale())
        for (int key = KeyboardGeometry::kFirstKey; key <= KeyboardGeometry::kLastKey; ++key)
            if (const auto interval = scale->intervalOf(key))
                marks[key] = { labelFor(key, {}), interval->semitones == 0 ? Theme::of(*this).accent
                                                                           : juce::Colour(0xff66707f) };
    keyboard_.setScaleMarks(std::move(marks));
    scrollToUsedRange();
}

void PianoPanel::playbackMoved(double, bool)
{
    const auto* track = activeTrack();
    if (track == nullptr)
        return;

    std::vector<int> pitches;
    for (const auto position : currentNotes())
        pitches.push_back(soundingPitch(*track, position));
    if (track->percussion)
    {
        pads_.setNotes({ pitches.begin(), pitches.end() }, trackColour());
        return;
    }
    std::map<int, KeyboardView::Mark> notes;
    for (const auto pitch : pitches)
        notes[pitch] = { labelFor(pitch, pitches), trackColour() };
    keyboard_.setNotes(std::move(notes));
}

// Only for a new song or track: scrolling by hand must hold while notes are entered.
void PianoPanel::scrollToUsedRange()
{
    const auto trackIndex = document_.activeTrackIndex();
    const auto* track = activeTrack();
    if (track == nullptr || keyboard_.getWidth() == 0 || trackIndex == scrolledTrack_)
        return;
    scrolledTrack_ = trackIndex;

    auto lowest = 127;
    auto highest = 0;
    for (const auto& measure : track->measures)
        for (const auto& voice : measure.voices)
            for (const auto& beat : voice.beats)
                for (const auto& note : beat.notes)
                {
                    const auto pitch = soundingPitch(*track, { note.stringIndex, note.fret });
                    lowest = juce::jmin(lowest, pitch);
                    highest = juce::jmax(highest, pitch);
                }
    if (highest < lowest)
    {
        lowest = neckOf(*track).openPitches().front();
        highest = lowest + 36;
    }
    const auto& geometry = keyboard_.geometry();
    const auto clampKey = [](int key) { return juce::jlimit(KeyboardGeometry::kFirstKey, KeyboardGeometry::kLastKey, key); };
    const auto from = geometry.keyArea(clampKey(lowest)).getX();
    const auto to = geometry.keyArea(clampKey(highest)).getRight();
    const auto view = static_cast<float>(viewport_.getWidth());
    // Centre the range, or keep its low end in sight when it does not fit.
    const auto left = to - from <= view ? (from + to - view) * 0.5f : from - geometry.whiteWidth;
    viewport_.setViewPosition(juce::roundToInt(left), 0);
}

void PianoPanel::resized()
{
    auto area = getLocalBounds();
    toolbar_.setBounds(area.removeFromTop(PanelToolbar::kHeight));
    pads_.setBounds(area.reduced(10, 6));

    // Taller panels get wider keys, never narrower than the whole keyboard needs.
    KeyboardGeometry geometry;
    geometry.whiteWidth = 1.0f;
    const auto whiteKeys = geometry.totalWidth();
    const auto fitting = static_cast<float>(area.getWidth()) / whiteKeys;
    const auto wanted = juce::jlimit(20.0f, 40.0f, static_cast<float>(area.getHeight()) / 5.6f);
    geometry.whiteWidth = juce::jmax(fitting, wanted);
    const auto scrolls = geometry.whiteWidth > fitting + 0.01f;
    geometry.height = static_cast<float>(area.getHeight() - (scrolls ? viewport_.getScrollBarThickness() : 0));

    const auto middle = keyboard_.getWidth() > 0
                            ? (static_cast<float>(viewport_.getViewPositionX()) + static_cast<float>(viewport_.getWidth()) * 0.5f)
                                  / static_cast<float>(keyboard_.getWidth())
                            : 0.0f;
    viewport_.setBounds(area);
    keyboard_.setGeometry(geometry);
    if (scrolledTrack_ == document_.activeTrackIndex())
        viewport_.setViewPosition(juce::roundToInt(middle * static_cast<float>(keyboard_.getWidth())
                                                   - static_cast<float>(area.getWidth()) * 0.5f), 0);
    else
        scrollToUsedRange();
}

} // namespace toanjam
