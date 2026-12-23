#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "score/Score.h"
#include "song/SongTypes.h"

namespace toanjam
{

// The open song. Holds immutable snapshots, so the render and audio threads can keep
// a shared_ptr while the message thread swaps in a new version. All members are
// message-thread only; hand other threads a snapshot, never the document.
class SongDocument
{
public:
    struct Cursor
    {
        std::size_t track = 0;
        int measure = 0;
        int voice = 0;
        int beat = 0;
        int stringIndex = 0;

        bool operator==(const Cursor&) const = default;
    };

    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void songReplaced() {}      // a different song was opened
        virtual void songEdited() {}        // same song, new content (edit, undo, redo)
        virtual void activeTrackChanged() {}
        virtual void cursorChanged() {}
    };

    SongDocument();

    void addListener(Listener* listener) { listeners_.add(listener); }
    void removeListener(Listener* listener) { listeners_.remove(listener); }

    // Opening a timed song (Rocksmith) notates it; opening a score compiles it.
    void openSong(Song song, juce::File source = {});
    void openScore(Score score, juce::File source = {});

    std::shared_ptr<const Song> song() const { return state_.song; }
    std::shared_ptr<const Score> score() const { return state_.score; }
    const std::vector<PlayedMeasure>& timeline() const { return *state_.timeline; }

    std::size_t activeTrackIndex() const { return cursor_.track; }
    void setActiveTrackIndex(std::size_t index);
    const Cursor& cursor() const { return cursor_; }
    void setCursor(Cursor cursor); // clamps to the score

    // Applies one undoable change. Edits sharing a non-empty mergeId that arrive back to
    // back collapse into one undo step (dragging a slider, typing a two digit fret).
    void edit(const juce::String& name, const std::function<void(Score&)>& change, const juce::String& mergeId = {});
    bool undo();
    bool redo();
    juce::String undoName() const;
    juce::String redoName() const;

    juce::File file() const { return file_; }
    void markSaved(const juce::File& file);
    void markUnsaved() { savedRevision_ = 0; } // something outside the score changed that belongs to the project
    bool isModified() const { return state_.revision != savedRevision_; }

private:
    struct State
    {
        std::shared_ptr<const Song> song;
        std::shared_ptr<const Score> score;
        std::shared_ptr<const std::vector<PlayedMeasure>> timeline;
        Cursor cursor;
        juce::String editName; // the edit that produced this state
        int revision = 0;
    };

    void replace(State state, juce::File source);
    void restore(std::vector<State>& from, std::vector<State>& to);
    Cursor clamped(Cursor cursor) const;

    State state_;
    Cursor cursor_;
    std::vector<State> undo_;
    std::vector<State> redo_;
    juce::String lastMergeId_;
    juce::File file_;
    int nextRevision_ = 1;
    int savedRevision_ = 0;
    juce::ListenerList<Listener> listeners_;
};

} // namespace toanjam
