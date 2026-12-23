#pragma once

#include "app/Commands.h"
#include "editor/EditorController.h"

namespace toanjam
{

// Stable ids: key mappings the user saves refer to them. Add new ones at the end.
enum EditorCommandId : juce::CommandID
{
    editCut = kFirstEditorCommand, editCopy, editPaste, editPasteInsert, editDelete, editSelectBeat, editSelectMeasure,
    editSelectAll,

    goLeft, goRight, goUp, goDown, goMeasureLeft, goMeasureRight, goMeasureStart, goMeasureEnd, goSongStart, goSongEnd,
    extendLeft, extendRight, extendMeasureLeft, extendMeasureRight, extendMeasureStart, extendMeasureEnd,

    trackAdd, trackClone, trackDelete, trackMoveUp, trackMoveDown, trackMute, trackSolo, trackProperties,

    measureAppend, measureInsertBefore, measureInsertAfter, measureClear, measureDelete,
    measureClefTreble, measureClefBass, measureClefAlto, measureClefTenor,
    measureKey, measureTime, measureTempo,
    measureFeelNone, measureFeelEighth, measureFeelSixteenth,
    measureRepeatOpen, measureRepeatCloseOff, measureRepeatClose2, measureRepeatClose3, measureRepeatClose4,
    measureRepeatClose5, measureRepeatClose6, measureRepeatClose7, measureRepeatClose8,
    measureEnding1, measureEnding2, measureEnding3, measureEnding4, measureEnding5, measureEnding6, measureEnding7,
    measureEnding8,

    beatInsert, beatClear, beatDelete, beatText, beatChord,
    beatLength1, beatLength2, beatLength4, beatLength8, beatLength16, beatLength32, beatLength64,
    beatLonger, beatShorter, beatDotted, beatDoubleDotted, beatTie,
    beatTupletOff, beatTriplet, beatTuplet5, beatTuplet6, beatTuplet7, beatTuplet9, beatTuplet10, beatTuplet11,
    beatTuplet12, beatTuplet13,
    beatPPP, beatPP, beatP, beatMP, beatMF, beatF, beatFF, beatFFF,
    beatStrokeDown, beatStrokeUp, beatPickDown, beatPickUp, beatAccent, beatHeavyAccent, beatVoice1, beatVoice2,

    noteStringUp, noteStringDown, noteSemitoneUp, noteSemitoneDown,
    noteGhost, noteAccent, noteHeavyAccent, noteStaccato, noteLegato, noteVibrato, noteDead, noteHammer, noteLetRing,
    notePalmMute, noteTap, noteSlap, notePop, noteBend, noteTremoloBar,
    noteHarmonicOff, noteHarmonicNatural, noteHarmonicArtificial, noteHarmonicTapped, noteHarmonicPinch, noteHarmonicSemi,
    noteGrace, noteTrill,
    noteTremoloOff, noteTremolo8, noteTremolo16, noteTremolo32,
    noteSlideOff, noteSlideShift, noteSlideLegato, noteSlideInBelow, noteSlideInAbove, noteSlideOutDown, noteSlideOutUp,
    noteFadeIn, noteFadeOut,

    labelEdit, labelDelete, labelFirst, labelPrevious, labelNext, labelLast,

    editLoopSelection
};

enum class CommandMenu { edit, navigate, track, measure, beat, note, label };

struct EditorCommand
{
    juce::CommandID id = 0;
    CommandMenu menu = CommandMenu::edit;
    juce::String submenu; // empty = in the menu itself
    juce::String name;
    std::vector<juce::KeyPress> keys;
    bool separatorBefore = false;
    std::function<void()> perform;
    std::function<bool()> enabled = [] { return true; };
    std::function<bool()> ticked = [] { return false; };
};

// The one list of editor commands. It feeds the application menus, the shortcut settings, the
// palette and the keyboard: register it with an ApplicationCommandManager as a target, or use
// run() and keyPressed() directly.
class EditorCommands final : public juce::ApplicationCommandTarget
{
public:
    explicit EditorCommands(EditorController& controller);

    // Commands do nothing while this is false, so single-letter keys stay out of other views.
    std::function<bool()> available = [] { return true; };

    const std::vector<EditorCommand>& all() const { return commands_; }
    const EditorCommand* find(juce::CommandID id) const;
    bool run(juce::CommandID id) const; // false if unknown or disabled
    bool keyPressed(const juce::KeyPress& key) const;

    // A menu of one group with its submenus. With a manager, items show the user's own keys.
    juce::PopupMenu menu(CommandMenu which, juce::ApplicationCommandManager* manager = nullptr) const;
    juce::PopupMenu submenu(CommandMenu which, const juce::String& name, juce::ApplicationCommandManager* manager = nullptr) const;

    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>& ids) override;
    void getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info) override;
    bool perform(const InvocationInfo& info) override;

private:
    using Keys = std::vector<juce::KeyPress>;

    EditorCommand& add(CommandMenu menu, juce::CommandID id, const juce::String& name, Keys keys, std::function<void()> perform);
    void addEditing();
    void addNavigation();
    void addTracks();
    void addMeasures();
    void addBeats();
    void addNotes();
    void addLabels();
    void addItem(juce::PopupMenu& menu, const EditorCommand& command, juce::ApplicationCommandManager* manager) const;

    EditorController& controller_;
    std::vector<EditorCommand> commands_;
    juce::String submenu_;   // filled in for commands added while set
    bool separator_ = false; // before the next command added
};

} // namespace toanjam
