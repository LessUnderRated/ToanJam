#include "editor/PaletteComponent.h"

namespace toanjam
{

namespace
{
class NotePage final : public PalettePage
{
public:
    NotePage(EditorController& controller, EditorCommands& commands)
        : PalettePage(controller, commands)
    {
        section("Pitch");
        row({ &command(noteStringUp, "String up"), &command(noteStringDown, "String down") });
        row({ &command(noteSemitoneUp, "Semitone up"), &command(noteSemitoneDown, "Semitone down") });

        section("Attack");
        row({ &command(noteAccent, "Accent"), &command(noteHeavyAccent, "Heavy"), &command(noteGhost, "Ghost") });
        row({ &command(noteStaccato, "Staccato"), &command(noteLegato, "Legato"), &command(noteDead, "Dead") });
        row({ &command(notePalmMute, "Palm mute"), &command(noteLetRing, "Let ring") });
        row({ &command(noteTap, "Tap"), &command(noteSlap, "Slap"), &command(notePop, "Pop") });

        section("Left hand");
        row({ &command(noteHammer, "Hammer / pull"), &command(noteVibrato, "Vibrato") });
        auto& slide = choices("Slide", CommandMenu::note, "Slide");
        auto& trill = command(noteTrill, "Trill");
        trill.setDropDown(true);
        row({ &slide, &trill });
        auto& bend = command(noteBend, "Bend");
        bend.setDropDown(true);
        auto& grace = command(noteGrace, "Grace");
        grace.setDropDown(true);
        row({ &bend, &grace });

        section("Sound");
        row({ &choices("Harmonic", CommandMenu::note, "Harmonic"), &choices("Tremolo", CommandMenu::note, "Tremolo picking") });
        auto& bar = command(noteTremoloBar, "Tremolo bar");
        bar.setDropDown(true);
        row({ &bar });
        row({ &command(noteFadeIn, "Fade in"), &command(noteFadeOut, "Fade out") });
    }
};
} // namespace

std::unique_ptr<PalettePage> makeNotePage(EditorController& controller, EditorCommands& commands)
{
    return std::make_unique<NotePage>(controller, commands);
}

} // namespace toanjam
