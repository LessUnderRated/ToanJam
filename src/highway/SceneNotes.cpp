#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
const Ink kFrameInk { 0.397f, 0.658f, 0.791f };

void drawNote(const SceneContext& c, const PreparedNote& note, Mesh<SolidVertex>& solids)
{
    const auto& onset = c.onsetOf(note);
    const auto until = note.startSec - c.now();
    const auto sounding = until <= 0.0;
    const auto alpha = c.presence(note) * (note.has(Technique::ghostNote) ? 0.55f : 1.0f);
    if (alpha <= 0.0f || (isBar(onset) && !sounding))
        return;

    const auto box = c.boxOf(note);
    auto ink = c.noteInk(note);
    if (note.has(Technique::mute))
        ink = ink.mixed(ink::dead, 0.72f);
    else if (note.has(Technique::palmMute))
        ink = ink.lit(0.45f);
    else if (note.has(Technique::harmonic))
        ink = ink.mixed(ink::white, 0.3f);

    SolidLook look;
    look.ink = ink.withAlpha(alpha);
    look.glow = sounding ? (onset.chord ? 0.5f : 0.9f) : 0.06f + 0.3f * smoothstep(0.45f, 0.0f, static_cast<float>(until));
    if (note.has(Technique::accent) || note.has(Technique::heavyAccent))
        look.glow += 0.3f;

    if (note.fret == 0)
    {
        look.bevel = 0.03f;
        addSolid(solids, pointedBar(box.halfWidth, box.halfHeight, 0.3f), box.centre, box.halfDepth * 0.7f, look);
        return;
    }
    const auto outline = [&](float inset)
    {
        return note.has(Technique::harmonic)
            ? diamond((box.halfWidth - inset) * 1.05f, (box.halfHeight - inset) * 1.4f, 0.03f)
            : roundedBox(box.halfWidth - inset, box.halfHeight - inset, std::max(0.02f, (c.style.openFrames ? 0.10f : 0.05f) - inset));
    };
    if (!c.style.openFrames)
    {
        look.bevel = std::min(0.045f, box.halfDepth * 0.4f);
        addSolid(solids, outline(0.0f), box.centre, box.halfDepth, look);
        return;
    }

    // A bright frame around a dark plate that the number stands on; the plate lights up when played.
    constexpr float kTilt = 0.35f;
    constexpr float kBorder = 0.06f;
    SolidLook plate;
    plate.ink = sounding ? look.ink : ink.lit(0.10f).withAlpha(alpha * 0.92f);
    plate.glow = sounding ? 0.7f : 0.0f;
    plate.bevel = 0.0f;
    plate.tilt = kTilt;
    addSolid(solids, outline(kBorder * 0.8f), box.centre, 0.02f, plate);
    look.glow += 0.55f;
    look.bevel = 0.018f;
    look.tilt = kTilt;
    addOpenFrame(solids, outline(0.0f), kBorder, box.centre, std::min(0.07f, box.halfDepth), look);
}

// Only notes held for longer than it takes to play them get a trail.
bool hasTrail(const SceneContext& c, const PreparedNote& note, bool shaped)
{
    const auto length = note.endSec - note.startSec;
    if (c.track.percussion || note.has(Technique::palmMute) || note.has(Technique::mute))
        return false;
    if (shaped || note.has(Technique::linkNext))
        return length > 0.15;
    return length > (c.onsetOf(note).chord ? 0.65 : 0.35);
}

void drawTrail(const SceneContext& c, const PreparedNote& note, FlatPainter& world)
{
    const auto unpitched = note.slideTo >= 0 && !note.slidePitched;
    const auto tremolo = note.has(Technique::tremoloPicking);
    const auto shaped = note.slideTo >= 0 || note.bendCount > 0 || tremolo || note.has(Technique::vibrato)
        || note.has(Technique::trill) || note.has(Technique::fadeIn) || note.has(Technique::fadeOut);
    const auto from = std::max(note.startSec, c.now());
    const auto to = std::min(note.endSec, c.horizonSec());
    if (to <= from || !hasTrail(c, note, shaped))
        return;

    const auto open = note.fret == 0;
    const auto length = static_cast<float>(note.endSec - note.startSec);
    const auto [laneLeft, laneRight] = c.laneEdges(c.onsetOf(note).laneFret, c.onsetOf(note).laneWidth);
    const auto half = open ? (laneRight - laneLeft) * 0.25f
                           : c.layout.cellWidth(note.fret) * (c.onsetOf(note).chord ? 0.15f : 0.21f);
    const auto ink = c.noteInk(note).withAlpha(open ? 0.30f : 0.62f);
    const auto rest = c.noteY(note);

    struct Section
    {
        Vec3 centre;
        float half;
        Ink ink;
    };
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
        const auto step = shaped ? 1.0 / 72.0 : 0.25;
        visit(sectionAt(from));
        for (auto t = note.startSec + (std::floor((from - note.startSec) / step) + 1.0) * step; t < to; t += step)
            visit(sectionAt(t));
        visit(sectionAt(to));
    };

    if (note.bendCount > 0) // a wall from where the string rests up to where it is pushed
    {
        world.beginStrip({ Shape::line, 0.0f });
        eachSection([&](const Section& s)
        { world.stripPoint({ s.centre.x, rest, s.centre.z }, s.centre, 0.0f, s.ink.faded(0.75f)); });
    }
    world.beginStrip({ Shape::ribbon, open ? 0.6f : 1.3f });
    eachSection([&](const Section& s)
    { world.stripPoint({ s.centre.x - s.half, s.centre.y, s.centre.z }, { s.centre.x + s.half, s.centre.y, s.centre.z }, 0.0f, s.ink); });

    if (!unpitched && to == note.endSec && !note.has(Technique::linkNext) && !note.has(Technique::fadeOut))
    {
        const auto s = sectionAt(to);
        world.line({ s.centre.x - s.half, s.centre.y, s.centre.z }, { s.centre.x + s.half, s.centre.y, s.centre.z }, 0.04f,
                   s.ink.lit(1.6f).faded(1.3f));
    }
}

void drawChordFrame(const SceneContext& c, const Onset& onset, Mesh<SolidVertex>& solids, FlatPainter& world)
{
    const auto until = onset.timeSec - c.now();
    const auto alpha = until >= 0.0 ? nearness(until) : saturate(1.0f + static_cast<float>(until / kPassSec));
    const auto z = std::max(0.0f, c.zAt(onset.timeSec));
    const auto [left, right] = chordEdges(c, onset);

    if (isBar(onset))
    {
        SolidLook look;
        look.ink = (onset.muted ? ink::silver : onset.palmMuted ? kFrameInk.lit(0.45f) : kFrameInk).withAlpha(alpha);
        look.glow = 0.25f;
        look.bevel = 0.015f;
        constexpr float kPost = 0.32f;
        addSolid(solids, roundedBox((right - left) * 0.5f, 0.045f, 0.015f), { (left + right) * 0.5f, 0.06f, z }, 0.06f, look);
        for (const auto x : { left, right })
            addSolid(solids, roundedBox(0.03f, kPost, 0.01f), { x, kPost, z }, 0.03f, look);
        return;
    }

    const auto top = c.layout.topY() + 0.05f;
    const auto ink = kFrameInk.withAlpha(0.65f * alpha);
    for (const auto x : { left, right })
        world.line({ x, 0.02f, z }, { x, top, z }, 0.035f, ink.faded(0.5f), ink);
    world.line({ left, top, z }, { right, top, z }, 0.035f, ink);
}

// Rails along the hand for as long as a broken chord is held, starting with an open gate.
void drawArpeggio(const SceneContext& c, const NamedSpan& span, FlatPainter& world)
{
    const auto hand = c.track.handAt(span.startSec + 0.01);
    const auto [left, right] = c.laneEdges(hand.fret, hand.width);
    const auto z0 = std::max(0.0f, c.zAt(span.startSec));
    const auto z1 = std::min(SceneLayout::kLength, c.zAt(span.endSec));
    const auto y = c.layout.bottomY();
    const auto top = c.layout.topY() + 0.05f;
    const auto ink = kFrameInk.withAlpha(0.6f);
    for (const auto x : { left, right })
    {
        world.line({ x, y, z0 }, { x, y, z1 }, 0.045f, ink);
        if (z0 > 0.0f)
            world.line({ x, 0.02f, z0 }, { x, top, z0 }, 0.035f, ink.faded(0.5f), ink);
    }
    if (z0 > 0.0f)
        world.line({ left, top, z0 }, { right, top, z0 }, 0.035f, ink);
}
} // namespace

std::pair<float, float> chordEdges(const SceneContext& c, const Onset& onset)
{
    auto [left, right] = c.laneEdges(onset.laneFret, onset.laneWidth);
    for (int i = 0; i < onset.noteCount; ++i)
        if (const auto& note = c.noteOf(onset, i); note.fret > 0)
        {
            const auto [a, b] = c.laneEdges(note.fret, 1);
            left = std::min(left, a);
            right = std::max(right, b);
        }
    return { left - 0.06f, right + 0.06f };
}

void drawGhostNotes(const SceneContext& c, const PreparedTrack& ghost, Mesh<SolidVertex>& solids)
{
    const SceneContext own { c.song, ghost, c.settings, c.style, c.frame, c.layout, c.camera };
    const auto begin = firstAtOrAfter(ghost.onsets, c.now());
    for (auto onset = firstAtOrAfter(ghost.onsets, c.horizonSec()); onset != begin;)
    {
        --onset;
        for (int i = 0; i < onset->noteCount; ++i)
        {
            const auto& note = own.noteOf(*onset, i);
            const auto box = own.boxOf(note);
            SolidLook look;
            look.ink = ink::silver.withAlpha(0.4f * own.presence(note));
            look.bevel = 0.02f;
            addSolid(solids, roundedBox(box.halfWidth * 0.85f, box.halfHeight * 0.45f, 0.02f), box.centre, box.halfDepth * 0.7f, look);
        }
    }
}

void drawNotes(const SceneContext& c, Mesh<SolidVertex>& solids, FlatPainter& world)
{
    // Far to near throughout, so that nearer things cover farther ones.
    const auto& track = c.track;
    const auto end = firstAtOrAfter(track.onsets, c.horizonSec());
    const auto lastNote = end == track.onsets.end() ? track.notes.size() : static_cast<std::size_t>(end->firstNote);

    for (auto i = lastNote; i > track.firstNoteEndingAfter(c.now());)
        drawTrail(c, track.notes[--i], world);
    for (const auto& span : track.arpeggios)
        if (span.endSec > c.now() && span.startSec < c.horizonSec())
            drawArpeggio(c, span, world);
    for (auto i = lastNote; i > track.firstNoteEndingAfter(c.now() - kPassSec);)
        drawNote(c, track.notes[--i], solids);
    for (auto onset = end; onset != track.onsets.begin() && (--onset)->timeSec > c.now() - kPassSec;)
        if (onset->chord)
            drawChordFrame(c, *onset, solids, world);
}

} // namespace toanjam::highway
