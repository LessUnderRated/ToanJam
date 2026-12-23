#pragma once

#include "audio/TransportEngine.h"
#include "editor/ScoreClip.h"
#include "editor/SelectionState.h"
#include "song/SongDocument.h"

namespace toanjam
{

// Editing state on top of the document: the selection, the clipboard and the value new beats
// get. Everything the palette, the menus and the keyboard do goes through here.
class EditorController final : private SongDocument::Listener
{
public:
    // Things that need to ask the user something first.
    enum class Dialog
    {
        text, chord, bend, tremoloBar, grace, trill, tempo, timeSignature, keySignature, label, trackProperties, newTrack
    };

    EditorController(SongDocument& document, TransportEngine& transport);
    ~EditorController() override;

    std::function<void()> onChange; // the score, the selection or the entry value changed
    std::function<void(Dialog)> onDialog;
    // Set to the mixer channel of the track unless replaced.
    std::function<void(std::size_t track)> onToggleMute, onToggleSolo;

    SongDocument& document() { return document_; }
    TransportEngine& transport() { return transport_; }
    const Score& score() const { return *score_; }
    const ScoreTrack& track() const { return score_->tracks[cursor().track]; }
    const SongDocument::Cursor& cursor() const { return document_.cursor(); }

    // A range is selected, or else the beat under the cursor counts. Note commands take the
    // note at the cursor, or all notes of the beat when its string is empty there.
    bool hasRange() const { return anchor_.has_value(); }
    bool wholeMeasures() const { return allTracks_; } // picked in the ruler: every track
    edits::BeatRange beats() const;
    edits::NoteTarget notes() const;
    juce::Range<int> measures() const; // end is exclusive
    const SelectionState& state() const { return state_; }
    bool onEmptyPlace() const; // where typing appends a beat
    Duration entryDuration() const { return entry_; }

    void moveCursor(SongDocument::Cursor to, bool extend);
    void moveByBeat(int step, bool extend);
    void moveByString(int step);
    void moveByMeasure(int step, bool extend);
    void moveToEdge(bool end, bool wholeSong, bool extend);
    void selectBeat();
    void selectMeasures(int first, int last);
    void selectAll();
    void dropRange();
    void loopSelection(); // plays the selected beats, or the measure at the cursor, round and round

    // One digit of a fret number; a second one soon after makes it two digits long.
    void typeDigit(int digit, double nowMs);

    bool canPaste() const { return !clip_.isEmpty(); }
    void copy();
    void cut();
    void paste(bool insert);
    void remove(); // the note at the cursor, a rest, or the selected beats

    void insertRest();
    void clearBeats();
    void deleteBeats();
    void setDenominator(int denominator);
    void stepDuration(bool longer);
    void toggleDots(int dots);
    void setTuplet(int notes); // 1 = none
    void toggleTie();
    void setDynamic(int level);
    void toggleStroke(Stroke stroke);
    void setText(const juce::String& text);
    void setChordName(const juce::String& name);
    void setVoice(int voice);

    void toggleTechnique(Technique technique, const juce::String& name, bool wholeBeat = false);
    void toggleHammer();
    void setHarmonic(HarmonicType type);
    void setSlide(SlideType type);
    void setBend(const std::vector<CurvePoint>& curve);
    void setTremoloBar(const std::vector<CurvePoint>& curve);
    void setGrace(const std::optional<GraceNote>& grace);
    void setTrill(int fretsAbove, int denominator);
    void setTremoloPicking(int denominator);
    void transpose(int semitones);
    void moveNotes(int strings);

    void addMeasures(int at, int count);
    void clearMeasures();
    void deleteMeasures();
    void setClef(Clef clef);
    void setKeySignature(int fifths, bool minor);
    void setTimeSignature(int numerator, int denominator);
    void setTempo(std::optional<double> bpm);
    void setTripletFeel(TripletFeel feel);
    void toggleRepeatOpen();
    void setRepeatClose(int passes); // 0 = none
    void toggleEnding(int pass);     // 1-8

    void setLabel(int measure, const juce::String& text); // empty removes it
    std::vector<int> labelledMeasures() const;
    void goToMeasure(int measure);
    void goToLabel(int which); // -2 first, -1 previous, 1 next, 2 last
    bool canGoToLabel(int which) const;

    void addTrack(const edits::TrackProperties& properties);
    void cloneTrack();
    void deleteTrack();
    void moveTrack(std::size_t from, std::size_t to);
    void setTrackProperties(std::size_t index, const edits::TrackProperties& properties);
    void renameTrack(std::size_t index, const juce::String& name);

private:
    void songReplaced() override;
    void songEdited() override;
    void cursorChanged() override;
    void refresh();
    int beatCount(int measure) const;
    bool hasRoom(int measure) const; // for another beat in the current voice
    void edit(const juce::String& name, const std::function<void(Score&)>& change, const juce::String& mergeId = {});
    // One measure stands for all that follow with the same setting; a range is taken literally.
    juce::Range<int> runOrSelection(int endOfRun) const;
    int labelTarget(int which) const;

    SongDocument& document_;
    TransportEngine& transport_;
    std::shared_ptr<const Score> score_;
    std::optional<edits::BeatAddress> anchor_;
    bool allTracks_ = false;
    bool extending_ = false;
    SelectionState state_;
    Duration entry_ { 8 };
    edits::ScoreClip clip_;
    double lastDigitMs_ = 0.0;
    int typedFret_ = -1;
    int typingRun_ = 0;
};

} // namespace toanjam
