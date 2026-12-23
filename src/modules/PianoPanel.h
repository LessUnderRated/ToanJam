#pragma once

#include "modules/DrumPads.h"
#include "modules/KeyboardView.h"
#include "modules/MidiStepInput.h"
#include "modules/ModulePanel.h"
#include "modules/PanelToolbar.h"

namespace toanjam
{

// The notes at the cursor or playhead on a piano, or on named pads for a drum track.
// Clicks and an attached MIDI keyboard enter notes at the cursor.
class PianoPanel final : public ModulePanel
{
public:
    PianoPanel(SongDocument& document, TransportEngine& transport);

    void resized() override;
    void visibilityChanged() override;

    // Step entry, as if the key was pressed on the MIDI keyboard.
    MidiStepInput& midiInput() { return midi_; }

private:
    void songReplaced() override;
    void contentChanged() override;
    void playbackMoved(double positionSec, bool playing) override;
    void toggle(int pitch);
    void enterFromMidi(int pitch);
    void fillMidiBox();
    void openMidi();
    void scrollToUsedRange();

    PanelToolbar toolbar_;
    juce::ComboBox midiBox_;
    juce::Array<juce::MidiDeviceInfo> midiDevices_;
    juce::String midiDevice_; // identifier; empty = none
    juce::MidiDeviceListConnection midiChanges_;
    MidiStepInput midi_;

    juce::Viewport viewport_;
    KeyboardView keyboard_;
    DrumPads pads_;
    std::optional<std::size_t> scrolledTrack_; // the track the view was last centred on
};

} // namespace toanjam
