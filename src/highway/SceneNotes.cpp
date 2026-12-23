#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kBlockHalfHeight = 0.155f;
constexpr float kBlockHalfDepth = 0.19f;
constexpr float kBlockWidth = 0.80f; // of the fret cell
constexpr float kOpenHalfHeight = 0.075f;
constexpr double kShortestTrailSec = 0.2;
constexpr Vec3 kRight { 1.0f, 0.0f, 0.0f };

// Notes further off than this carry no text, which would be too small to read.
float readable(float z)
{
    return 1.0f - smoothstep(SceneLayout::kLength * 0.50f, SceneLayout::kLength * 0.72f, z);
}

// 1 until the note is played, then quickly down to 0.
float presence(double untilSec)
{
    return untilSec >= 0.0 ? 1.0f : saturate(1.0f + static_cast<float>(untilSec / kPassSec));
}

struct Block
{
    Vec3 centre;
    float halfWidth = 0.0f;
    float halfHeight = kBlockHalfHeight;
    float halfDepth = kBlockHalfDepth;
};

Block blockFor(const SceneContext& c, const PreparedNote& note, const Onset& onset)
{
    Block block;
    block.centre = c.soundingPoint(note, note.startSec);
    block.centre.z = std::max(0.0f, c.zAt(note.startSec)); // dissolves on the string
    if (note.fret == 0)
    {
        const auto [left, right] = c.laneEdges(onset.laneFret, onset.laneWidth);
        block.halfWidth = (right - left) * 0.5f + 0.12f;
        block.halfHeight = kOpenHalfHeight;
        block.halfDepth = 0.15f;
    }
    else
    {
        block.halfWidth = c.layout.cellWidth(note.fret) * kBlockWidth * 0.5f;
    }

    auto scale = 1.0f;
    if (note.has(Technique::hammerOn) || note.has(Technique::pullOff) || note.has(Technique::tap) || note.has(Technique::legato))
        scale = 0.86f;
    if (note.has(Technique::ghostNote))
        scale = 0.78f;
    if (note.continues)
        scale = 0.6f;
    if (note.has(Technique::heavyAccent))
        scale = 1.1f;
    block.halfHeight *= scale;
    if (note.fret > 0)
        block.halfWidth *= scale;
    if (onset.repeat)
        block.halfHeight *= 0.5f;
    return block;
}

void drawBlock(const SceneContext& c, const PreparedNote& note, const Onset& onset, Mesh<SolidVertex>& solids)
{
    if (onset.repeat && note.fret == 0)
        return; // the frame says enough
    const auto until = note.startSec - c.now();
    const auto block = blockFor(c, note, onset);
    auto ink = c.noteInk(note);
    auto glow = 0.10f + 0.45f * smoothstep(0.45f, 0.0f, static_cast<float>(until));
    auto alpha = presence(until);

    if (until < 0.0)
        glow = 1.8f;

    if (note.has(Technique::mute))
        ink = ink.mixed(ink::dead, 0.72f);
    else if (note.has(Technique::palmMute))
        ink = ink.lit(0.42f);
    if (note.has(Technique::harmonic))
        ink = ink.mixed(ink::white, 0.35f);
    if (note.has(Technique::accent) || note.has(Technique::heavyAccent))
        glow += 0.35f;
    if (note.has(Technique::ghostNote) || note.continues)
        alpha *= 0.6f;
    if (onset.repeat)
        alpha *= 0.55f;

    const auto outline = note.fret == 0 && !c.track.percussion ? pointedBar(block.halfWidth, block.halfHeight, 0.32f)
        : note.has(Technique::harmonic) ? diamond(block.halfWidth * 1.05f, block.halfHeight * 1.45f, 0.03f)
                                        : roundedBox(block.halfWidth, block.halfHeight, 0.05f);
    addSolid(solids, outline, block.centre, block.halfDepth, 0.045f, ink.withAlpha(alpha), glow);
}

// The line down to the board and the mark where it lands show which fret a floating block is on.
void drawStem(const SceneContext& c, const PreparedNote& note, const Onset& onset, FlatPainter& world)
{
    if (note.fret == 0)
        return;
    const auto until = note.startSec - c.now();
    const auto block = blockFor(c, note, onset);
    const auto& at = block.centre;
    const auto ink = c.noteInk(note).withAlpha(0.75f * presence(until) * (onset.repeat ? 0.5f : 1.0f));
    world.line({ at.x, at.y - block.halfHeight, at.z }, { at.x, 0.02f, at.z }, 0.035f, ink, ink.faded(0.55f));
    world.line({ at.x - block.halfWidth, 0.02f, at.z }, { at.x + block.halfWidth, 0.02f, at.z }, 0.06f, ink.faded(0.9f));
}

void drawTrail(const SceneContext& c, const PreparedNote& note, FlatPainter& world)
{
    const auto length = note.endSec - note.startSec;
    if (length < kShortestTrailSec || c.track.percussion || note.has(Technique::palmMute) || note.has(Technique::mute))
        return;
    const auto from = std::max(note.startSec, c.now());
    const auto to = std::min(note.endSec, c.horizonSec());
    if (to <= from)
        return;

    const auto& onset = c.track.onsets[static_cast<std::size_t>(note.onset)];
    const auto open = note.fret == 0;
    if (open && onset.chord)
        return; // sheets of open strings would hide the shape
    const auto [laneLeft, laneRight] = c.laneEdges(onset.laneFret, onset.laneWidth);
    const auto half = open ? (laneRight - laneLeft) * 0.5f - 0.1f : c.layout.cellWidth(note.fret) * 0.27f;
    const auto ringing = note.startSec <= c.now();
    const auto unpitched = note.slideTo >= 0 && !note.slidePitched;
    const auto vibrato = note.has(Technique::vibrato) || note.has(Technique::trill);
    const auto tremolo = note.has(Technique::tremoloPicking);
    const auto shaped = note.slideTo >= 0 || note.bendCount > 0 || vibrato || tremolo || note.has(Technique::fadeIn)
        || note.has(Technique::fadeOut);

    // Notes that only last their written length stay quieter than ones meant to ring.
    const auto weight = lerp(0.3f, 1.0f, smoothstep(0.2f, onset.chord ? 1.0f : 0.6f, static_cast<float>(length)))
        * (onset.repeat ? 0.4f : 1.0f);
    const auto ink = c.noteInk(note).lit(ringing ? 1.35f : 1.0f).withAlpha((open ? 0.26f : 0.62f) * weight * (ringing ? 1.25f : 1.0f));

    const auto pointAt = [&](double t, float& width)
    {
        const auto seconds = static_cast<float>(t - note.startSec);
        const auto progress = seconds / static_cast<float>(length);
        auto p = c.soundingPoint(note, t);
        p.z = c.zAt(t);
        width = half;
        if (vibrato && !open)
            p.x += std::sin(seconds * 36.0f) * half * 0.42f * saturate(seconds / 0.15f);
        if (tremolo)
            width *= 0.58f + 0.42f * std::abs(2.0f * (seconds * 9.0f - std::floor(seconds * 9.0f)) - 1.0f);
        if (unpitched)
            width *= lerp(1.0f, 0.25f, smoothstep(0.4f, 1.0f, progress));
        auto shade = ink;
        if (unpitched || note.has(Technique::fadeOut))
            shade = shade.faded(1.0f - 0.9f * smoothstep(0.35f, 1.0f, progress));
        if (note.has(Technique::fadeIn))
            shade = shade.faded(0.1f + 0.9f * smoothstep(0.0f, 0.8f, progress));
        return std::pair { p, shade };
    };

    // Curves are sampled at fixed times from the start of the note, so they do not crawl as it approaches.
    constexpr double kStep = 1.0 / 72.0;
    world.beginStrip({ Shape::ribbon, open ? 1.0f : 1.6f });
    const auto add = [&](double t)
    {
        float width = 0.0f;
        const auto [p, shade] = pointAt(t, width);
        world.stripPoint({ p.x - width, p.y, p.z }, { p.x + width, p.y, p.z }, 0.0f, shade);
    };
    add(from);
    if (shaped)
        for (auto t = note.startSec + (std::floor((from - note.startSec) / kStep) + 1.0) * kStep; t < to; t += kStep)
            add(t);
    add(to);

    if (!unpitched && to == note.endSec && !note.has(Technique::linkNext) && !note.has(Technique::fadeOut))
    {
        float width = 0.0f;
        const auto [p, shade] = pointAt(to, width);
        world.line({ p.x - width, p.y, p.z }, { p.x + width, p.y, p.z }, 0.05f, shade.lit(1.8f).faded(1.3f));
    }
}

juce::String bendText(float semitones)
{
    static const std::array<const char*, 4> fractions { "", "\xc2\xbc", "\xc2\xbd", "\xc2\xbe" };
    const auto quarters = juce::roundToInt(std::abs(semitones) * 2.0f); // of a whole tone
    if (quarters == 0)
        return {};
    if (quarters == 4)
        return "full";
    const auto whole = quarters / 4;
    return (whole > 0 ? juce::String(whole) : juce::String())
         + juce::String(juce::CharPointer_UTF8(fractions[static_cast<std::size_t>(quarters % 4)]));
}

// The one symbol that goes on the block itself.
juce::String faceText(const PreparedNote& note)
{
    if (note.has(Technique::mute))
        return markText(Mark::dead);
    if (note.continues)
        return {};
    if (note.has(Technique::pinchHarmonic))
        return markText(Mark::pinchHarmonic);
    if (note.has(Technique::harmonic))
        return markText(Mark::harmonic);
    if (note.has(Technique::tap))
        return "T";
    if (note.has(Technique::slap))
        return "S";
    if (note.has(Technique::pop))
        return "P";
    if (note.has(Technique::hammerOn))
        return markText(Mark::hammerOn);
    if (note.has(Technique::pullOff))
        return markText(Mark::pullOff);
    return {};
}

// Symbols above the block. How a whole chord is struck is written once, beside its name.
juce::String strikeText(const PreparedNote& note)
{
    juce::String text;
    if (note.has(Technique::heavyAccent))
        text << markText(Mark::heavyAccent);
    else if (note.has(Technique::accent))
        text << markText(Mark::accent);
    if (note.has(Technique::staccato))
        text << markText(Mark::staccato);
    if (note.has(Technique::tremoloPicking))
        text << markText(Mark::tremolo);
    if (note.has(Technique::vibrato))
        text << markText(Mark::vibrato);
    if (note.has(Technique::trill))
        text << "tr";
    return text;
}

juce::String pitchText(const SceneContext& c, const PreparedNote& note)
{
    juce::String text;
    if (note.bendCount > 0)
        text << markText(Mark::bend) << (note.maxBend < 0.0f ? "-" : "") << bendText(note.maxBend);
    if (note.slideTo >= 0)
    {
        const auto toTheRight = (note.slideTo > note.fret) == (c.layout.towardsBridge() > 0.0f);
        text << markText(toTheRight ? Mark::slideUp : Mark::slideDown);
        if (note.slidePitched)
            text << note.slideTo;
    }
    return text;
}

void drawMarks(const SceneContext& c, const PreparedNote& note, const Onset& onset, FlatPainter& world)
{
    const auto block = blockFor(c, note, onset);
    const auto alpha = readable(block.centre.z) * presence(note.startSec - c.now());
    if (alpha <= 0.0f || c.track.percussion)
        return;

    const auto up = c.camera.up();
    const auto ink = ink::white.withAlpha(alpha);
    const auto front = block.centre + normalised(c.camera.eye() - block.centre) * (block.halfDepth + 0.12f);
    if (const auto face = faceText(note); face.isNotEmpty() && !onset.repeat)
    {
        const auto height = onset.chord || note.fret == 0 ? 0.22f : 0.30f;
        world.text(face, front - up * (height * 0.5f), kRight, up, height, Align::centre, ink, 1.0f);
    }

    auto above = pitchText(c, note);
    if (!onset.chord)
        above = strikeText(note) + (above.isNotEmpty() && strikeText(note).isNotEmpty() ? " " : "") + above
              + (onset.palmMuteTag ? "PM" : "");
    if (above.isEmpty())
        return;
    if (onset.chord) // beside the block, as the next string is right above it
        world.text(above, front + kRight * (block.halfWidth + 0.08f) - up * 0.1f, kRight, up, 0.2f, Align::left, ink, 1.0f);
    else
        world.text(above, front + up * (block.halfHeight + 0.16f), kRight, up, 0.27f, Align::centre, ink, 1.0f);
}

void drawChordFrame(const SceneContext& c, const Onset& onset, FlatPainter& world)
{
    const auto z = std::max(0.0f, c.zAt(onset.timeSec));
    const auto alpha = presence(onset.timeSec - c.now()) * (onset.repeat || onset.muted ? 0.45f : 1.0f);
    auto [left, right] = c.laneEdges(onset.laneFret, onset.laneWidth);
    juce::String strike;
    for (int i = 0; i < onset.noteCount; ++i)
    {
        const auto& note = c.track.notes[static_cast<std::size_t>(onset.firstNote + i)];
        if (note.fret > 0)
        {
            const auto [a, b] = c.laneEdges(note.fret, 1);
            left = std::min(left, a);
            right = std::max(right, b);
        }
        if (strike.isEmpty())
            strike = strikeText(note);
    }

    const auto bottom = 0.03f;
    const auto top = c.layout.topY() + 0.05f;
    const auto frame = (onset.muted ? ink::silver : Ink { 0.30f, 0.62f, 0.78f }).withAlpha(0.85f * alpha);
    world.quad({ left, bottom, z }, { right, bottom, z }, { right, top, z }, { left, top, z },
               frame.withAlpha((onset.repeat || onset.muted ? 0.055f : 0.04f) * presence(onset.timeSec - c.now())), { Shape::line, 0.0f, 0.0f, 1.0f });
    for (const auto x : { left, right })
        world.line({ x, bottom, z }, { x, top, z }, 0.045f, frame.faded(0.35f), frame);
    world.line({ left, top, z }, { right, top, z }, 0.045f, frame);
    world.line({ left, bottom, z }, { right, bottom, z }, 0.045f, frame.faded(0.5f));

    const auto shown = readable(z) * presence(onset.timeSec - c.now());
    const auto up = c.camera.up();
    const Vec3 corner { left + 0.04f, top + 0.12f, z };
    const auto name = juce::String(juce::CharPointer_UTF8(onset.name.c_str()));
    world.text(name, corner, kRight, up, 0.42f, Align::left, ink::gold.withAlpha(shown), 0.9f);
    if (onset.palmMuteTag)
        strike << (strike.isEmpty() ? "PM" : " PM");
    world.text(strike, { right - 0.04f, top + 0.12f, z }, kRight, up, 0.28f, Align::right, ink::white.withAlpha(shown), 0.9f);
}

void drawArpeggio(const SceneContext& c, const NamedSpan& span, FlatPainter& world)
{
    const auto hand = c.track.handAt(span.startSec + 0.01);
    const auto [left, right] = c.laneEdges(hand.fret, hand.width);
    const auto z0 = std::max(0.0f, c.zAt(span.startSec));
    const auto z1 = std::min(SceneLayout::kLength, c.zAt(span.endSec));
    const auto y = c.layout.bottomY();
    const auto ink = ink::gold.withAlpha(0.55f);
    for (const auto x : { left, right })
        world.line({ x, y, z0 }, { x, y, z1 }, 0.06f, ink);
    if (c.zAt(span.startSec) > 0.0f)
    {
        for (const auto x : { left, right })
            world.line({ x, 0.03f, z0 }, { x, c.layout.topY(), z0 }, 0.05f, ink);
        world.line({ left, c.layout.topY(), z0 }, { right, c.layout.topY(), z0 }, 0.05f, ink);
        world.text(juce::String(juce::CharPointer_UTF8(span.name.c_str())), { left + 0.04f, c.layout.topY() + 0.12f, z0 },
                   kRight, c.camera.up(), 0.42f, Align::left, ink::gold.withAlpha(readable(z0)), 0.9f);
    }
}

// How much of a number on the floor can be seen past the nearer notes floating on its fret.
// Those have the same number, so nothing is lost by leaving the covered one out.
float uncovered(const SceneContext& c, const FretLabel& label, float z)
{
    const auto eye = c.camera.eye();
    auto result = 1.0f;
    const auto& onsets = c.track.onsets;
    for (auto onset = firstAtOrAfter(onsets, c.now()); onset != onsets.end() && onset->timeSec < label.timeSec - 0.02; ++onset)
        for (int i = 0; i < onset->noteCount; ++i)
        {
            const auto& note = c.track.notes[static_cast<std::size_t>(onset->firstNote + i)];
            if (note.fret != label.fret)
                continue;
            const auto noteZ = c.zAt(note.startSec);
            const auto height = c.noteY(note) - 0.25f;
            const auto behind = noteZ + height * (noteZ - eye.z) / (eye.y - height);
            result = std::min(result, smoothstep(0.9f, 1.7f, std::abs(z - behind)));
        }
    return result;
}

void drawNumbers(const SceneContext& c, FlatPainter& world)
{
    const auto standing = normalised({ 0.0f, 1.0f, 0.55f });
    const auto& labels = c.track.labels;
    auto label = firstAtOrAfter(labels, c.horizonSec());
    while (label != labels.begin() && (--label)->timeSec > c.now())
    {
        const auto z = c.zAt(label->timeSec);
        // The fretboard has its own numbers, so these bow out just before they reach it.
        const auto alpha = readable(z) * smoothstep(1.2f, 3.6f, z) * c.settings.numberOpacity * uncovered(c, *label, z);
        if (alpha <= 0.01f)
            continue;
        const auto cell = c.layout.cellWidth(label->fret);
        const auto drums = c.track.percussion;
        const auto text = drums ? juce::String(drumLaneName(label->fret)) : juce::String(label->fret);
        const auto height = std::min(drums ? 0.3f : 0.52f, 0.92f * cell / world.textWidth(text));
        world.text(text, { c.layout.fretX(static_cast<float>(label->fret)), 0.05f, z - 0.3f }, kRight, standing, height,
                   Align::centre, ink::white.withAlpha(alpha), 1.0f);
    }
}
} // namespace

void drawGhostNotes(const SceneContext& c, const PreparedTrack& ghost, Mesh<SolidVertex>& solids)
{
    const SceneContext own { c.song, ghost, c.settings, c.frame, c.layout, c.camera };
    const auto begin = firstAtOrAfter(ghost.onsets, c.now());
    for (auto onset = firstAtOrAfter(ghost.onsets, c.horizonSec()); onset != begin;)
    {
        --onset;
        for (int i = 0; i < onset->noteCount; ++i)
        {
            const auto& note = ghost.notes[static_cast<std::size_t>(onset->firstNote + i)];
            const auto block = blockFor(own, note, *onset);
            addSolid(solids, roundedBox(block.halfWidth * 0.9f, block.halfHeight * 0.5f, 0.03f), block.centre,
                     block.halfDepth * 0.7f, 0.03f, ink::silver.withAlpha(0.34f), 0.0f);
        }
    }
}

void drawNotes(const SceneContext& c, Mesh<SolidVertex>& solids, FlatPainter& world)
{
    // Far to near throughout, so that nearer things are blended over farther ones.
    const auto& track = c.track;
    const auto begin = firstAtOrAfter(track.onsets, c.now() - kPassSec);
    const auto end = firstAtOrAfter(track.onsets, c.horizonSec());
    const auto eachOnset = [&](auto&& visit)
    {
        for (auto onset = end; onset != begin;)
            visit(*--onset);
    };
    const auto eachNote = [&](const Onset& onset, auto&& visit)
    {
        for (int i = 0; i < onset.noteCount; ++i)
            visit(track.notes[static_cast<std::size_t>(onset.firstNote + i)]);
    };

    const auto firstRinging = track.firstNoteEndingAfter(c.now());
    const auto lastNote = end == track.onsets.end() ? track.notes.size() : static_cast<std::size_t>(end->firstNote);
    for (auto i = lastNote; i > firstRinging;)
        if (const auto& note = track.notes[--i]; note.endSec > c.now())
            drawTrail(c, note, world);

    for (const auto& span : track.arpeggios)
        if (span.endSec > c.now() && span.startSec < c.horizonSec())
            drawArpeggio(c, span, world);

    eachOnset([&](const Onset& onset)
    {
        eachNote(onset, [&](const PreparedNote& note) { drawBlock(c, note, onset, solids); });
        if (onset.chord)
            drawChordFrame(c, onset, world);
        eachNote(onset, [&](const PreparedNote& note) { drawStem(c, note, onset, world); });
    });
    drawNumbers(c, world);
    eachOnset([&](const Onset& onset)
    {
        eachNote(onset, [&](const PreparedNote& note) { drawMarks(c, note, onset, world); });
    });
}

} // namespace toanjam::highway
