#include "editor/EditorCommands.h"

#include <algorithm>

namespace toanjam
{

namespace
{
using Key = juce::KeyPress;
constexpr auto kCtrl = juce::ModifierKeys::commandModifier;
constexpr auto kShift = juce::ModifierKeys::shiftModifier;
constexpr auto kAlt = juce::ModifierKeys::altModifier;

juce::KeyPress key(int code, int modifiers = 0)
{
    return juce::KeyPress(code, juce::ModifierKeys(modifiers), 0);
}

juce::String categoryName(CommandMenu menu)
{
    switch (menu)
    {
        case CommandMenu::edit: return "Edit";
        case CommandMenu::navigate: return "Move in the score";
        case CommandMenu::track: return "Track";
        case CommandMenu::measure: return "Measure";
        case CommandMenu::beat: return "Beat";
        case CommandMenu::note: return "Note";
        case CommandMenu::label: return "Label";
    }
    return {};
}
} // namespace

EditorCommands::EditorCommands(EditorController& controller)
    : controller_(controller)
{
    addEditing();
    addNavigation();
    addTracks();
    addMeasures();
    addBeats();
    addNotes();
    addLabels();
}

EditorCommand& EditorCommands::add(CommandMenu menu, juce::CommandID id, const juce::String& name, Keys keys,
                                   std::function<void()> perform)
{
    EditorCommand command;
    command.id = id;
    command.menu = menu;
    command.submenu = submenu_;
    command.name = name;
    command.keys = std::move(keys);
    command.separatorBefore = std::exchange(separator_, false);
    command.perform = std::move(perform);
    commands_.push_back(std::move(command));
    return commands_.back();
}

void EditorCommands::addEditing()
{
    auto& c = controller_;
    const auto edit = CommandMenu::edit;
    const auto something = [&c] { return c.wholeMeasures() || c.state().beats > 0; };
    add(edit, editCut, "Cut", { key('x', kCtrl) }, [&c] { c.cut(); }).enabled = something;
    add(edit, editCopy, "Copy", { key('c', kCtrl) }, [&c] { c.copy(); }).enabled = something;
    add(edit, editPaste, "Paste", { key('v', kCtrl) }, [&c] { c.paste(false); }).enabled = [&c] { return c.canPaste(); };
    add(edit, editPasteInsert, "Paste and make room", { key('v', kCtrl | kShift) }, [&c] { c.paste(true); }).enabled
        = [&c] { return c.canPaste(); };
    add(edit, editDelete, "Delete", { key(Key::deleteKey), key(Key::backspaceKey) }, [&c] { c.remove(); }).enabled = something;
    separator_ = true;
    add(edit, editSelectBeat, "Select beat", { key(Key::returnKey) }, [&c] { c.selectBeat(); }).enabled
        = [&c] { return !c.onEmptyPlace(); };
    add(edit, editSelectMeasure, "Select measure", { key('a', kCtrl | kShift) }, [&c]
        { c.selectMeasures(c.measures().getStart(), c.measures().getEnd() - 1); });
    add(edit, editSelectAll, "Select all", { key('a', kCtrl) }, [&c] { c.selectAll(); });
    add(edit, editLoopSelection, "Loop the selection", { key('l', kCtrl | kShift) }, [&c] { c.loopSelection(); });
}

void EditorCommands::addNavigation()
{
    auto& c = controller_;
    const auto go = CommandMenu::navigate;
    add(go, goLeft, "Previous beat", { key(Key::leftKey) }, [&c] { c.moveByBeat(-1, false); });
    add(go, goRight, "Next beat", { key(Key::rightKey) }, [&c] { c.moveByBeat(1, false); });
    add(go, goUp, "String above", { key(Key::upKey) }, [&c] { c.moveByString(1); });
    add(go, goDown, "String below", { key(Key::downKey) }, [&c] { c.moveByString(-1); });
    separator_ = true;
    add(go, goMeasureLeft, "Previous measure", { key(Key::leftKey, kCtrl) }, [&c] { c.moveByMeasure(-1, false); });
    add(go, goMeasureRight, "Next measure", { key(Key::rightKey, kCtrl) }, [&c] { c.moveByMeasure(1, false); });
    add(go, goMeasureStart, "Start of measure", { key(Key::homeKey) }, [&c] { c.moveToEdge(false, false, false); });
    add(go, goMeasureEnd, "End of measure", { key(Key::endKey) }, [&c] { c.moveToEdge(true, false, false); });
    add(go, goSongStart, "First measure", { key(Key::homeKey, kAlt) }, [&c] { c.moveToEdge(false, true, false); });
    add(go, goSongEnd, "Last measure", { key(Key::endKey, kAlt) }, [&c] { c.moveToEdge(true, true, false); });
    separator_ = true;
    add(go, extendLeft, "Select to previous beat", { key(Key::leftKey, kShift) }, [&c] { c.moveByBeat(-1, true); });
    add(go, extendRight, "Select to next beat", { key(Key::rightKey, kShift) }, [&c] { c.moveByBeat(1, true); });
    add(go, extendMeasureLeft, "Select to previous measure", { key(Key::leftKey, kCtrl | kShift) },
        [&c] { c.moveByMeasure(-1, true); });
    add(go, extendMeasureRight, "Select to next measure", { key(Key::rightKey, kCtrl | kShift) },
        [&c] { c.moveByMeasure(1, true); });
    add(go, extendMeasureStart, "Select to start of measure", { key(Key::homeKey, kShift) },
        [&c] { c.moveToEdge(false, false, true); });
    add(go, extendMeasureEnd, "Select to end of measure", { key(Key::endKey, kShift) }, [&c] { c.moveToEdge(true, false, true); });
}

void EditorCommands::addTracks()
{
    auto& c = controller_;
    const auto track = CommandMenu::track;
    const auto dialog = [&c](EditorController::Dialog d) { if (c.onDialog) c.onDialog(d); };
    add(track, trackAdd, "Add track...", { key(Key::insertKey, kCtrl | kShift) },
        [dialog] { dialog(EditorController::Dialog::newTrack); });
    add(track, trackClone, "Clone track", {}, [&c] { c.cloneTrack(); });
    add(track, trackDelete, "Delete track", {}, [&c] { c.deleteTrack(); }).enabled = [&c] { return c.score().tracks.size() > 1; };
    separator_ = true;
    add(track, trackMoveUp, "Move track up", {}, [&c] { c.moveTrack(c.cursor().track, c.cursor().track - 1); }).enabled
        = [&c] { return c.cursor().track > 0; };
    add(track, trackMoveDown, "Move track down", {}, [&c] { c.moveTrack(c.cursor().track, c.cursor().track + 1); }).enabled
        = [&c] { return c.cursor().track + 1 < c.score().tracks.size(); };
    separator_ = true;
    const auto channel = [&c] { return c.transport().getChannel(ChannelId::track(c.cursor().track)); };
    add(track, trackMute, "Mute track", {}, [&c] { c.onToggleMute(c.cursor().track); }).ticked = [channel] { return channel().muted; };
    add(track, trackSolo, "Solo track", {}, [&c] { c.onToggleSolo(c.cursor().track); }).ticked = [channel] { return channel().solo; };
    separator_ = true;
    add(track, trackProperties, "Track properties...", { key(Key::F6Key) },
        [dialog] { dialog(EditorController::Dialog::trackProperties); });
}

void EditorCommands::addMeasures()
{
    auto& c = controller_;
    const auto measure = CommandMenu::measure;
    const auto dialog = [&c](EditorController::Dialog d) { if (c.onDialog) c.onDialog(d); };
    const auto header = [&c]() -> const MeasureHeader& { return c.score().measures[static_cast<std::size_t>(c.beats().first.measure)]; };

    add(measure, measureAppend, "Add at the end", { key(Key::insertKey, kCtrl) },
        [&c] { c.addMeasures(static_cast<int>(c.score().measures.size()), 1); });
    add(measure, measureInsertBefore, "Insert before", { key(Key::insertKey, kShift) },
        [&c] { c.addMeasures(c.measures().getStart(), 1); });
    add(measure, measureInsertAfter, "Insert after", {}, [&c] { c.addMeasures(c.measures().getEnd(), 1); });
    add(measure, measureClear, "Clear", {}, [&c] { c.clearMeasures(); });
    add(measure, measureDelete, "Delete", { key(Key::deleteKey, kCtrl) }, [&c] { c.deleteMeasures(); });

    separator_ = true;
    submenu_ = "Clef";
    const auto clef = [&](juce::CommandID id, const char* name, Clef value)
    {
        add(measure, id, name, {}, [&c, value] { c.setClef(value); }).ticked = [&c, value]
        { return c.track().measures[static_cast<std::size_t>(c.cursor().measure)].clef == value; };
    };
    clef(measureClefTreble, "Treble", Clef::treble);
    clef(measureClefBass, "Bass", Clef::bass);
    clef(measureClefAlto, "Alto", Clef::alto);
    clef(measureClefTenor, "Tenor", Clef::tenor);
    submenu_ = {};
    add(measure, measureKey, "Key signature...", { key('k', kCtrl) }, [dialog] { dialog(EditorController::Dialog::keySignature); });
    add(measure, measureTime, "Time signature...", { key('t', kCtrl | kShift) },
        [dialog] { dialog(EditorController::Dialog::timeSignature); });
    add(measure, measureTempo, "Tempo...", { key('t', kCtrl) }, [dialog] { dialog(EditorController::Dialog::tempo); });
    submenu_ = "Triplet feel";
    const auto feel = [&](juce::CommandID id, const char* name, TripletFeel value)
    {
        add(measure, id, name, {}, [&c, value] { c.setTripletFeel(value); }).ticked
            = [header, value] { return header().tripletFeel == value; };
    };
    feel(measureFeelNone, "None", TripletFeel::none);
    feel(measureFeelEighth, "Eighths", TripletFeel::eighth);
    feel(measureFeelSixteenth, "Sixteenths", TripletFeel::sixteenth);

    submenu_ = {};
    separator_ = true;
    add(measure, measureRepeatOpen, "Repeat start", {}, [&c] { c.toggleRepeatOpen(); }).ticked
        = [header] { return header().repeatOpen; };
    submenu_ = "Repeat end";
    const auto passes = [&](int count)
    {
        const auto id = count == 0 ? measureRepeatCloseOff : measureRepeatClose2 + count - 2;
        add(measure, id, count == 0 ? juce::String("None") : "Play " + juce::String(count) + " times", {},
            [&c, count] { c.setRepeatClose(count); }).ticked = [&c, count]
        { return c.score().measures[static_cast<std::size_t>(c.beats().last.measure)].repeatCloseCount == count; };
    };
    passes(0);
    for (int count = 2; count <= 8; ++count)
        passes(count);
    submenu_ = "Alternate ending";
    for (int pass = 1; pass <= 8; ++pass)
        add(measure, measureEnding1 + pass - 1, "Pass " + juce::String(pass), {}, [&c, pass] { c.toggleEnding(pass); }).ticked
            = [header, pass] { return (header().alternateEndings >> (pass - 1) & 1u) != 0; };
    submenu_ = {};
}

void EditorCommands::addBeats()
{
    auto& c = controller_;
    const auto beat = CommandMenu::beat;
    const auto dialog = [&c](EditorController::Dialog d) { if (c.onDialog) c.onDialog(d); };
    const auto hasBeats = [&c] { return c.state().beats > 0; };
    const auto hasNotes = [&c] { return c.state().notes > 0; };

    add(beat, beatInsert, "Insert rest", { key(Key::insertKey) }, [&c] { c.insertRest(); });
    add(beat, beatClear, "Clear", { key('r') }, [&c] { c.clearBeats(); }).enabled = hasBeats;
    add(beat, beatDelete, "Delete", { key(Key::deleteKey, kShift) }, [&c] { c.deleteBeats(); }).enabled = hasBeats;
    separator_ = true;
    add(beat, beatText, "Text...", { key('t', kShift) }, [dialog] { dialog(EditorController::Dialog::text); }).enabled = hasBeats;
    add(beat, beatChord, "Chord...", { key('c') }, [dialog] { dialog(EditorController::Dialog::chord); }).enabled = hasBeats;

    separator_ = true;
    submenu_ = "Duration";
    static constexpr const char* names[] { "Whole", "Half", "Quarter", "Eighth", "16th", "32nd", "64th" };
    for (int i = 0; i < 7; ++i)
        add(beat, beatLength1 + i, names[i], { key('1' + i, kAlt) }, [&c, i] { c.setDenominator(1 << i); }).ticked = [&c, i]
        { return (c.state().beats > 0 ? c.state().denominator : c.entryDuration().denominator) == 1 << i; };
    separator_ = true;
    add(beat, beatLonger, "Longer", { key('='), key(Key::numberPadAdd) }, [&c] { c.stepDuration(true); });
    add(beat, beatShorter, "Shorter", { key('-'), key(Key::numberPadSubtract) }, [&c] { c.stepDuration(false); });
    submenu_ = {};
    const auto dots = [&c] { return c.state().beats > 0 ? c.state().dots.value_or(0) : c.entryDuration().dots; };
    add(beat, beatDotted, "Dotted", { key('d') }, [&c] { c.toggleDots(1); }).ticked = [dots] { return dots() == 1; };
    add(beat, beatDoubleDotted, "Double dotted", { key('d', kShift) }, [&c] { c.toggleDots(2); }).ticked
        = [dots] { return dots() == 2; };
    add(beat, beatTie, "Tie to previous", { key('l') }, [&c] { c.toggleTie(); }).ticked = [&c] { return c.state().tied; };
    submenu_ = "Tuplet";
    const auto tuplet = [&](juce::CommandID id, int notes, const char* name, Keys keys = {})
    {
        const auto current = [&c] { return c.state().beats > 0 ? c.state().tupletNotes.value_or(0) : c.entryDuration().tupletNotes; };
        add(beat, id, name, std::move(keys), [&c, notes, current] { c.setTuplet(current() == notes ? 1 : notes); }).ticked
            = [current, notes] { return current() == notes; };
    };
    tuplet(beatTupletOff, 1, "None");
    tuplet(beatTriplet, 3, "Triplet", { key('/') });
    tuplet(beatTuplet5, 5, "5 in 4");
    tuplet(beatTuplet6, 6, "6 in 4");
    tuplet(beatTuplet7, 7, "7 in 4");
    tuplet(beatTuplet9, 9, "9 in 8");
    tuplet(beatTuplet10, 10, "10 in 8");
    tuplet(beatTuplet11, 11, "11 in 8");
    tuplet(beatTuplet12, 12, "12 in 8");
    tuplet(beatTuplet13, 13, "13 in 8");

    submenu_ = {};
    separator_ = true;
    submenu_ = "Dynamics";
    static constexpr const char* marks[] { "ppp", "pp", "p", "mp", "mf", "f", "ff", "fff" };
    for (int i = 0; i < 8; ++i)
    {
        auto& command = add(beat, beatPPP + i, marks[i], {}, [&c, i] { c.setDynamic(i); });
        command.enabled = hasBeats;
        command.ticked = [&c, i] { return c.state().dynamic == i; };
    }
    submenu_ = "Stroke";
    const auto stroke = [&](juce::CommandID id, const char* name, Stroke value, Keys keys)
    {
        auto& command = add(beat, id, name, std::move(keys), [&c, value] { c.toggleStroke(value); });
        command.enabled = hasNotes;
        command.ticked = [&c, value] { return c.state().stroke == value; };
    };
    stroke(beatStrokeDown, "Brush down", Stroke::down, { key('j', kShift) });
    stroke(beatStrokeUp, "Brush up", Stroke::up, { key('u', kShift) });
    stroke(beatPickDown, "Pick down", Stroke::pickDown, { key('j') });
    stroke(beatPickUp, "Pick up", Stroke::pickUp, { key('u') });
    submenu_ = {};
    const auto accent = [&](juce::CommandID id, const char* name, Technique technique)
    {
        auto& command = add(beat, id, name, {}, [&c, technique, name] { c.toggleTechnique(technique, name, true); });
        command.enabled = hasNotes;
        command.ticked = [&c, technique] { return c.state().has(technique); };
    };
    accent(beatAccent, "Accented", Technique::accent);
    accent(beatHeavyAccent, "Heavily accented", Technique::heavyAccent);

    separator_ = true;
    for (int voice = 0; voice < 2; ++voice)
        add(beat, beatVoice1 + voice, "Voice " + juce::String(voice + 1), { key('1' + voice, kCtrl) },
            [&c, voice] { c.setVoice(voice); }).ticked = [&c, voice] { return c.cursor().voice == voice; };
}

void EditorCommands::addNotes()
{
    auto& c = controller_;
    const auto note = CommandMenu::note;
    const auto dialog = [&c](EditorController::Dialog d) { if (c.onDialog) c.onDialog(d); };
    const auto hasNotes = [&c] { return c.state().notes > 0; };
    const auto command = [&](juce::CommandID id, const char* name, Keys keys, std::function<void()> perform,
                             std::function<bool()> ticked = [] { return false; })
    {
        auto& entry = add(note, id, name, std::move(keys), std::move(perform));
        entry.enabled = hasNotes;
        entry.ticked = [hasNotes, ticked] { return hasNotes() && ticked(); };
    };
    const auto toggle = [&](juce::CommandID id, const char* name, Technique technique, Keys keys = {})
    {
        command(id, name, std::move(keys), [&c, technique, name] { c.toggleTechnique(technique, name); },
                [&c, technique] { return c.state().has(technique); });
    };

    command(noteStringUp, "Move up a string", { key(Key::upKey, kAlt) }, [&c] { c.moveNotes(1); });
    command(noteStringDown, "Move down a string", { key(Key::downKey, kAlt) }, [&c] { c.moveNotes(-1); });
    command(noteSemitoneUp, "Semitone up", { key(Key::upKey, kShift) }, [&c] { c.transpose(1); });
    command(noteSemitoneDown, "Semitone down", { key(Key::downKey, kShift) }, [&c] { c.transpose(-1); });
    separator_ = true;
    toggle(noteGhost, "Ghost note", Technique::ghostNote, { key('o') });
    toggle(noteAccent, "Accented", Technique::accent, { key('a') });
    toggle(noteHeavyAccent, "Heavily accented", Technique::heavyAccent, { key('a', kShift) });
    toggle(noteStaccato, "Staccato", Technique::staccato, { key('q') });
    toggle(noteLegato, "Legato", Technique::legato, { key('e') });
    toggle(noteVibrato, "Vibrato", Technique::vibrato, { key('v') });
    separator_ = true;
    toggle(noteDead, "Dead note", Technique::mute, { key('x') });
    command(noteHammer, "Hammer-on / pull-off", { key('h') }, [&c] { c.toggleHammer(); },
            [&c] { return c.state().has(Technique::hammerOn) || c.state().has(Technique::pullOff); });
    toggle(noteLetRing, "Let ring", Technique::letRing, { key('i') });
    toggle(notePalmMute, "Palm mute", Technique::palmMute, { key('p') });
    toggle(noteTap, "Tapping", Technique::tap, { key('t') });
    toggle(noteSlap, "Slap", Technique::slap, { key('s', kShift) });
    toggle(notePop, "Pop", Technique::pop, { key('p', kShift) });
    separator_ = true;
    command(noteBend, "Bend...", { key('b') }, [dialog] { dialog(EditorController::Dialog::bend); }, [&c] { return c.state().bend; });
    command(noteTremoloBar, "Tremolo bar...", { key('w') }, [dialog] { dialog(EditorController::Dialog::tremoloBar); },
            [&c] { return c.state().tremoloBar; });

    submenu_ = "Harmonic";
    const auto harmonic = [&](juce::CommandID id, const char* name, HarmonicType type, Keys keys = {})
    {
        command(id, name, std::move(keys), [&c, type]
                { c.setHarmonic(c.state().harmonic == type ? HarmonicType::none : type); },
                [&c, type] { return c.state().harmonic == type; });
    };
    harmonic(noteHarmonicOff, "None", HarmonicType::none);
    harmonic(noteHarmonicNatural, "Natural", HarmonicType::natural, { key('y') });
    harmonic(noteHarmonicArtificial, "Artificial", HarmonicType::artificial);
    harmonic(noteHarmonicTapped, "Tapped", HarmonicType::tapped);
    harmonic(noteHarmonicPinch, "Pinch", HarmonicType::pinch);
    harmonic(noteHarmonicSemi, "Semi", HarmonicType::semi);
    submenu_ = {};
    command(noteGrace, "Grace note...", { key('g') }, [dialog] { dialog(EditorController::Dialog::grace); },
            [&c] { return c.state().grace; });
    command(noteTrill, "Trill...", { key('n') }, [dialog] { dialog(EditorController::Dialog::trill); },
            [&c] { return c.state().trill; });

    submenu_ = "Tremolo picking";
    const auto picking = [&](juce::CommandID id, const char* name, int denominator)
    {
        command(id, name, {}, [&c, denominator] { c.setTremoloPicking(denominator); },
                [&c, denominator] { return c.state().tremoloPicking == denominator; });
    };
    picking(noteTremoloOff, "None", 0);
    picking(noteTremolo8, "Eighths", 8);
    picking(noteTremolo16, "16ths", 16);
    picking(noteTremolo32, "32nds", 32);

    submenu_ = "Slide";
    const auto slide = [&](juce::CommandID id, const char* name, SlideType type, Keys keys = {})
    {
        command(id, name, std::move(keys), [&c, type] { c.setSlide(c.state().slide == type ? SlideType::none : type); },
                [&c, type] { return c.state().slide == type; });
    };
    slide(noteSlideOff, "None", SlideType::none);
    slide(noteSlideShift, "To next note", SlideType::shift, { key('s') });
    slide(noteSlideLegato, "To next note, legato", SlideType::legato);
    slide(noteSlideInBelow, "In from below", SlideType::intoFromBelow);
    slide(noteSlideInAbove, "In from above", SlideType::intoFromAbove);
    slide(noteSlideOutDown, "Out downwards", SlideType::outDown);
    slide(noteSlideOutUp, "Out upwards", SlideType::outUp);
    submenu_ = {};
    separator_ = true;
    toggle(noteFadeIn, "Fade in", Technique::fadeIn, { key('f') });
    toggle(noteFadeOut, "Fade out", Technique::fadeOut, { key('f', kShift) });
}

void EditorCommands::addLabels()
{
    auto& c = controller_;
    const auto label = CommandMenu::label;
    add(label, labelEdit, "Add or rename...", { key('k') }, [&c] { if (c.onDialog) c.onDialog(EditorController::Dialog::label); });
    add(label, labelDelete, "Delete", {}, [&c] { c.setLabel(c.cursor().measure, {}); }).enabled
        = [&c] { return !c.score().measures[static_cast<std::size_t>(c.cursor().measure)].label.empty(); };
    separator_ = true;
    const auto go = [&](juce::CommandID id, const char* name, int which, Keys keys = {})
    {
        add(label, id, name, std::move(keys), [&c, which] { c.goToLabel(which); }).enabled = [&c, which] { return c.canGoToLabel(which); };
    };
    go(labelFirst, "First", -2);
    go(labelPrevious, "Previous", -1, { key(Key::leftKey, kAlt) });
    go(labelNext, "Next", 1, { key(Key::rightKey, kAlt) });
    go(labelLast, "Last", 2);
}

const EditorCommand* EditorCommands::find(juce::CommandID id) const
{
    const auto it = std::find_if(commands_.begin(), commands_.end(), [id](const EditorCommand& c) { return c.id == id; });
    return it == commands_.end() ? nullptr : &*it;
}

bool EditorCommands::run(juce::CommandID id) const
{
    const auto* command = find(id);
    if (command == nullptr || !available() || !command->enabled())
        return false;
    command->perform();
    return true;
}

bool EditorCommands::keyPressed(const juce::KeyPress& pressed) const
{
    // Where plus sits depends on the keyboard, so go by the character it types.
    if (pressed.getTextCharacter() == '+')
        return run(beatLonger);
    for (const auto& command : commands_)
        if (std::find(command.keys.begin(), command.keys.end(), pressed) != command.keys.end())
        {
            run(command.id);
            return true; // a disabled command still owns its key
        }
    return false;
}

void EditorCommands::addItem(juce::PopupMenu& menu, const EditorCommand& command, juce::ApplicationCommandManager* manager) const
{
    if (manager != nullptr)
    {
        menu.addCommandItem(manager, command.id);
        return;
    }
    juce::PopupMenu::Item item(command.name);
    item.itemID = command.id;
    item.isEnabled = command.enabled();
    item.isTicked = command.ticked();
    if (!command.keys.empty())
        item.shortcutKeyDescription = command.keys.front().getTextDescription();
    item.action = [this, id = command.id] { run(id); };
    menu.addItem(std::move(item));
}

juce::PopupMenu EditorCommands::submenu(CommandMenu which, const juce::String& name, juce::ApplicationCommandManager* manager) const
{
    juce::PopupMenu menu;
    for (const auto& command : commands_)
        if (command.menu == which && command.submenu == name)
        {
            if (command.separatorBefore && name.isEmpty())
                menu.addSeparator();
            addItem(menu, command, manager);
        }
    return menu;
}

juce::PopupMenu EditorCommands::menu(CommandMenu which, juce::ApplicationCommandManager* manager) const
{
    juce::PopupMenu menu;
    juce::String open;
    for (const auto& command : commands_)
    {
        if (command.menu != which)
            continue;
        if (command.separatorBefore && command.submenu != open)
            menu.addSeparator();
        else if (command.separatorBefore && command.submenu.isEmpty())
            menu.addSeparator();
        if (command.submenu.isEmpty())
            addItem(menu, command, manager);
        else if (command.submenu != open)
            menu.addSubMenu(command.submenu, submenu(which, command.submenu, manager));
        open = command.submenu;
    }
    return menu;
}

void EditorCommands::getAllCommands(juce::Array<juce::CommandID>& ids)
{
    for (const auto& command : commands_)
        ids.add(command.id);
}

void EditorCommands::getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    const auto* command = find(id);
    if (command == nullptr)
        return;
    const auto name = command->submenu.isEmpty() ? command->name : command->submenu + ": " + command->name;
    info.setInfo(command->name, name, categoryName(command->menu), 0);
    info.setActive(available() && command->enabled());
    info.setTicked(command->ticked());
    for (const auto& press : command->keys)
        info.defaultKeypresses.add(press);
}

bool EditorCommands::perform(const InvocationInfo& info)
{
    return run(info.commandID);
}

} // namespace toanjam
