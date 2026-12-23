#pragma once

#include <vector>

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "modules/NoteEntry.h"
#include "modules/PanelSettings.h"
#include "song/SongDocument.h"

namespace toanjam
{

// Base of the bottom panels. Follows the document, the shared settings and the transport, but
// only while the panel can be seen; a hidden panel catches up when it is shown again.
class ModulePanel : public juce::Component,
                    protected SongDocument::Listener,
                    private juce::ChangeListener,
                    private juce::Timer
{
public:
    ModulePanel(SongDocument& document, TransportEngine& transport);
    ~ModulePanel() override;

    // Brings the picture up to date. The panel does this itself while it is on screen.
    void update(double positionSec, bool playing);

    void paint(juce::Graphics& g) override;
    void colourChanged() override;
    void lookAndFeelChanged() override;

protected:
    void songReplaced() override { invalidate(); }
    virtual void contentChanged() {}                              // song, cursor, track or settings
    virtual void playbackMoved(double positionSec, bool playing) = 0; // every frame while playing
    virtual void frame() {}                                      // every frame while on screen
    void setIdleRate(int hz) { idleHz_ = hz; }                   // frames per second when stopped

    const ScoreTrack* activeTrack() const;
    int keySignature() const; // at the cursor or playhead

    // The beat at the cursor when stopped, what sounds at the playhead when playing.
    std::vector<StringFret> currentNotes() const;
    double positionSec() const { return positionSec_; }
    bool isPlaying() const { return playing_; }

    // Note name in the scale overlay's or the key's spelling, or the interval from the
    // scale's root (without an overlay, from the lowest note sounding).
    juce::String labelFor(int pitch, const std::vector<int>& sounding) const;
    juce::Colour trackColour() const;

    SongDocument& document_;
    TransportEngine& transport_;
    juce::SharedResourcePointer<PanelSettings> settings_;

private:
    class VisibilityWatcher;

    void songEdited() override { invalidate(); }
    void activeTrackChanged() override { invalidate(); }
    void cursorChanged() override { invalidate(); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { invalidate(); }
    void timerCallback() override;
    void invalidate();
    void showingChanged();

    std::unique_ptr<VisibilityWatcher> watcher_;
    double positionSec_ = 0.0;
    double longestNoteSec_ = 0.0;
    int idleHz_ = 15; // enough to notice playback starting
    bool playing_ = false;
    bool stale_ = true;
};

} // namespace toanjam
