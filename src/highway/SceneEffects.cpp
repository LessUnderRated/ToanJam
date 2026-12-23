#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
const Fill kHalo { Shape::glow, 0.0f, 0.0f, 1.0f };

// 1 just as a note is struck, then quickly down.
float attackOf(const SceneContext& c, double startSec)
{
    return std::exp(-static_cast<float>(c.now() - startSec) * 9.0f);
}

float releaseOf(const SceneContext& c, double endSec, float fadeSec)
{
    return saturate(1.0f - static_cast<float>(c.now() - endSec) / fadeSec);
}

// A white frame on the string that settles into its colour. What comes next shows through.
void drawStruckNote(const SceneContext& c, const PreparedNote& note, FlatPainter& board)
{
    const auto dull = note.has(Technique::mute) || note.has(Technique::palmMute) || c.track.percussion;
    const auto level = releaseOf(c, dull ? note.startSec + 0.06 : std::max(note.endSec, note.startSec + 0.08), 0.12f);
    if (level <= 0.0f)
        return;
    const auto attack = attackOf(c, note.startSec) * (note.continues ? 0.0f : 1.0f);
    const auto ink = c.noteInk(note);
    const auto at = c.soundingPoint(note, std::min(c.now(), note.endSec));
    const auto [left, right] = c.laneEdges(c.onsetOf(note).laneFret, c.onsetOf(note).laneWidth);
    const auto bar = note.fret == 0 && !note.has(Technique::mute);
    const auto w = (bar ? (right - left) * 0.5f : c.layout.cellWidth(note.fret) * 0.46f) + 0.05f + attack * 0.10f;
    const auto h = (bar ? 0.11f : 0.22f) + attack * 0.07f;
    if (c.softGlow())
        board.sprite(at, w + 0.7f, h + 0.5f, ink.withAlpha(0.45f * level), kHalo);
    const auto x = kRight * w;
    const auto y = Tile::up() * h;
    board.quad(at - x - y, at + x - y, at + x + y, at - x + y, ink.mixed(ink::white.lit(1.1f), attack).withAlpha(level),
               { Shape::frame, w / h, 0.05f / h });
}

// Dots like in a chord diagram: one under each finger, a ring at the nut for an open string.
void drawDots(const SceneContext& c, const Onset& onset, float attack, float alpha, FlatPainter& board)
{
    if (alpha <= 0.0f)
        return;
    for (int i = 0; i < onset.noteCount; ++i)
    {
        const auto& note = c.noteOf(onset, i);
        const auto ink = c.noteInk(note).mixed(ink::white, attack * 0.8f).withAlpha(alpha);
        const auto radius = 0.13f + 0.10f * attack;
        auto at = c.soundingPoint(note, std::clamp(c.now(), note.startSec, note.endSec));
        if (note.fret == 0)
            at.x = c.layout.wireX(0.0f) - 0.36f * c.layout.towardsBridge();
        if (c.softGlow())
            board.sprite(at, 0.5f, 0.5f, ink.faded(0.4f), kHalo);
        if (note.has(Technique::mute))
            board.text(markText(Mark::dead), at - c.camera.up() * 0.12f, kRight, c.camera.up(), 0.24f, Align::centre,
                       ink::silver.withAlpha(alpha), 0.0f);
        else
            board.sprite(at, radius, radius, ink, note.fret == 0 ? Fill { Shape::ring, 0.76f, 0.2f } : Fill { Shape::disc });
    }
}

// Dim dots where the next event will be played, from the moment its tiles open. They
// brighten as it comes but stay weaker than anything that sounds.
void drawNextDots(const SceneContext& c, FlatPainter& board)
{
    const auto next = c.nextOnset();
    if (next == c.track.onsets.end())
        return;
    const auto until = c.secondsUntil(next->timeSec);
    const auto closeness = 1.0f - until / c.settings.revealSeconds;
    if (closeness <= 0.0f)
        return;
    const auto sinceLast = next == c.track.onsets.begin() ? 1.0f : static_cast<float>(c.now() - (next - 1)->timeSec);
    const auto appear = saturate((c.settings.revealSeconds - until) / 0.15f) * saturate(sinceLast / 0.08f);
    const auto strength = 0.30f + 0.45f * closeness; // as the eye sees it
    drawDots(c, *next, 0.0f, std::pow(strength, 2.2f) * appear, board);
}
} // namespace

void drawHits(const SceneContext& c, FlatPainter& board)
{
    drawNextDots(c, board);

    constexpr double kLongestReleaseSec = 0.25;
    const auto& notes = c.track.notes;
    for (auto i = c.track.firstNoteEndingAfter(c.now() - kLongestReleaseSec); i < notes.size() && notes[i].startSec <= c.now(); ++i)
        if (!c.onsetOf(notes[i]).chord)
            drawStruckNote(c, notes[i], board);

    // A chord stays on the strings for as long as it sounds.
    const auto next = c.nextOnset();
    if (next == c.track.onsets.begin() || !(next - 1)->chord)
        return;
    const auto& last = *(next - 1);
    const auto end = last.muted ? last.timeSec + 0.1 : std::max(last.holdEndSec, last.timeSec + 0.15);
    drawDots(c, last, attackOf(c, last.timeSec), releaseOf(c, end, 0.1f), board);
}

void drawOverlay(const SceneContext& c, FlatPainter& overlay)
{
    if (c.frame.countInBeats <= 0)
        return;
    const Vec3 up { 0.0f, 1.0f, 0.0f };
    const Vec3 middle { 0.0f, 0.17f, 0.0f };
    const auto x = kRight * 0.4f;
    const auto y = up * 0.3f;
    overlay.quad(middle - x - y, middle + x - y, middle + x + y, middle - x + y, ink::board.withAlpha(0.95f), { Shape::glow });
    overlay.text(juce::String(c.frame.countInBeats), middle - up * 0.1f, kRight, up, 0.2f, Align::centre, ink::white);
}

} // namespace toanjam::highway
