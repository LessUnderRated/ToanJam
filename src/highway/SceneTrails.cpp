#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
struct Section
{
    Vec3 centre;
    float half;
    Ink ink;
};

void drawTrail(const SceneContext& c, const PreparedNote& note, FlatPainter& board)
{
    if (c.track.percussion || !note.ownTrail || note.has(Technique::palmMute) || note.has(Technique::mute))
        return;
    const auto unpitched = note.slideTo >= 0 && !note.slidePitched;
    const auto tremolo = note.has(Technique::tremoloPicking);
    const auto shaped = note.slideTo >= 0 || note.bendCount > 0 || tremolo || note.has(Technique::vibrato)
        || note.has(Technique::trill) || note.has(Technique::fadeIn) || note.has(Technique::fadeOut);
    const auto length = static_cast<float>(note.endSec - note.startSec);
    const auto from = std::max(note.startSec, c.now());
    const auto to = std::min(note.endSec, c.horizonSec());
    // Only notes held for longer than it takes to play them have one.
    if (to <= from || length < (shaped || note.has(Technique::linkNext) ? 0.15f : 0.35f))
        return;

    const auto open = note.fret == 0;
    const auto [laneLeft, laneRight] = c.laneEdges(c.onsetOf(note).laneFret, c.onsetOf(note).laneWidth);
    const auto half = open ? (laneRight - laneLeft) * 0.25f : c.layout.cellWidth(note.fret) * 0.21f;
    const auto ink = c.noteInk(note).withAlpha(open ? 0.22f : 0.5f);
    const auto rest = c.noteY(note);

    const auto sectionAt = [&](double t)
    {
        const auto seconds = static_cast<float>(t - note.startSec);
        const auto progress = seconds / length;
        Section s { c.soundingPoint(note, t), half, ink.faded(nearness(t - c.now())) };
        s.centre.z = c.zAt(t);
        if (note.has(Technique::trill))
            s.centre.x += std::sin(seconds * 36.0f) * half * 0.5f;
        if (tremolo)
            s.half *= 0.5f + 0.5f * std::abs(2.0f * (seconds * 9.0f - std::floor(seconds * 9.0f)) - 1.0f);
        if (unpitched)
            s.half *= lerp(1.0f, 0.25f, smoothstep(0.4f, 1.0f, progress));
        if (unpitched || note.has(Technique::fadeOut))
            s.ink = s.ink.faded(1.0f - 0.9f * smoothstep(0.35f, 1.0f, progress));
        if (note.has(Technique::fadeIn))
            s.ink = s.ink.faded(0.1f + 0.9f * smoothstep(0.0f, 0.8f, progress));
        return s;
    };
    // Sampled at fixed times from the start of the note, so that curves do not crawl as they approach.
    const auto eachSection = [&](auto&& visit)
    {
        const auto step = shaped ? 1.0 / 72.0 : 0.5;
        visit(sectionAt(from));
        for (auto t = note.startSec + (std::floor((from - note.startSec) / step) + 1.0) * step; t < to; t += step)
            visit(sectionAt(t));
        visit(sectionAt(to));
    };

    if (note.bendCount > 0) // a wall from where the string rests to where it is pushed
    {
        board.beginStrip({ Shape::line, 0.0f });
        eachSection([&](const Section& s)
        { board.stripPoint({ s.centre.x, rest, s.centre.z }, s.centre, 0.0f, s.ink.faded(0.6f)); });
    }
    board.beginStrip({ Shape::ribbon, open ? 0.2f : 0.6f });
    eachSection([&](const Section& s)
    { board.stripPoint(s.centre - kRight * s.half, s.centre + kRight * s.half, 0.0f, s.ink); });

    if (to == note.endSec && !unpitched && !note.has(Technique::linkNext) && !note.has(Technique::fadeOut))
    {
        const auto s = sectionAt(to);
        board.line(s.centre - kRight * s.half, s.centre + kRight * s.half, 0.05f, s.ink.faded(1.6f));
    }
}
} // namespace

void drawTrails(const SceneContext& c, FlatPainter& board)
{
    // Far to near, so that nearer trails lie on top.
    const auto end = firstAtOrAfter(c.track.onsets, c.horizonSec());
    auto i = end == c.track.onsets.end() ? c.track.notes.size() : static_cast<std::size_t>(end->firstNote);
    for (const auto first = c.track.firstNoteEndingAfter(c.now()); i > first;)
        drawTrail(c, c.track.notes[--i], board);
}

void drawGhostNotes(const SceneContext& c, const PreparedTrack& ghost, FlatPainter& board)
{
    const SceneContext own { c.song, ghost, c.settings, c.style, c.frame, c.layout, c.camera };
    for (auto onset = own.nextOnset(); onset != ghost.onsets.end() && onset->timeSec < c.horizonSec(); ++onset)
        for (int i = 0; i < onset->noteCount; ++i)
        {
            const auto& note = own.noteOf(*onset, i);
            auto at = own.soundingPoint(note, note.startSec);
            at.z = own.zAt(note.startSec);
            const auto [left, right] = own.laneEdges(onset->laneFret, onset->laneWidth);
            const auto half = note.fret == 0 ? (right - left) * 0.5f : c.layout.cellWidth(note.fret) * 0.4f;
            board.line(at - kRight * half, at + kRight * half, 0.09f, ink::silver.withAlpha(0.35f));
        }
}

} // namespace toanjam::highway
