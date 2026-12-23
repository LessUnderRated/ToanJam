#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr double kBurstSec = 0.36;

float random01(int seed)
{
    const auto s = std::sin(static_cast<float>(seed) * 12.9898f) * 43758.547f;
    return s - std::floor(s);
}

void drawBurst(const SceneContext& c, const PreparedNote& note, float strength, FlatPainter& world)
{
    const auto age = static_cast<float>((c.now() - note.startSec) / kBurstSec); // 0-1
    const auto at = c.soundingPoint(note, c.now()) + Vec3 { 0.0f, 0.0f, -0.05f };
    const auto dull = note.has(Technique::mute) || note.has(Technique::palmMute);
    const auto ink = dull ? c.noteInk(note).mixed(ink::silver, 0.5f) : c.noteInk(note);
    const auto fade = (1.0f - age) * (1.0f - age) * strength * (dull ? 0.45f : 1.0f);
    const Fill glow { Shape::glow, 0.0f, 0.0f, 1.0f };

    if (note.fret == 0)
    {
        const auto [left, right] = c.laneEdges(c.track.onsets[static_cast<std::size_t>(note.onset)].laneFret,
                                               c.track.onsets[static_cast<std::size_t>(note.onset)].laneWidth);
        world.sprite(at, (right - left) * (0.62f + 0.25f * age), 0.42f, ink.lit(3.0f).withAlpha(fade), glow);
        return;
    }

    world.sprite(at, 0.75f + 0.4f * age, 0.62f + 0.4f * age, ink.lit(2.6f).withAlpha(fade), glow);
    world.sprite(at, 0.34f, 0.34f, ink::white.lit(3.0f).withAlpha(fade * fade), glow);
    const auto size = 0.30f + 0.75f * std::sqrt(age);
    world.sprite(at, size, size, ink.lit(1.5f).withAlpha(fade * 0.5f), { Shape::ring, 0.88f, 0.10f, 1.0f });
    if (dull)
        return;

    constexpr int kSparks = 9;
    const auto seconds = age * static_cast<float>(kBurstSec);
    const auto seed = static_cast<int>(std::fmod(note.startSec * 977.0, 65536.0)) + note.stringIndex * 31;
    for (int i = 0; i < kSparks; ++i)
    {
        const auto angle = juce::MathConstants<float>::twoPi * (static_cast<float>(i) + random01(seed + i)) / kSparks;
        const auto speed = 2.2f + 3.2f * random01(seed + 50 + i);
        const auto pointAt = [&](float t)
        {
            const auto reach = speed * t * (1.0f - 0.9f * t);
            return at + Vec3 { std::cos(angle) * reach, std::sin(angle) * reach + 0.5f * t - 3.0f * t * t, -0.3f * reach };
        };
        world.line(pointAt(std::max(0.0f, seconds - 0.05f)), pointAt(seconds), 0.035f, ink.lit(2.0f).withAlpha(0.0f),
                   ink.lit(3.5f).withAlpha(fade), { Shape::line, 0.7f, 0.0f, 1.0f });
    }
}

// The glow under the finger while a note is held.
void drawHeld(const SceneContext& c, const PreparedNote& note, FlatPainter& world)
{
    const auto at = c.soundingPoint(note, c.now()) + Vec3 { 0.0f, 0.0f, -0.04f };
    const auto age = static_cast<float>(c.now() - note.startSec);
    const auto left = static_cast<float>(note.endSec - c.now());
    const auto level = (0.62f + 0.38f * std::exp(-age * 2.0f)) * saturate(left / 0.08f) * saturate(age / 0.03f)
        * (0.94f + 0.06f * std::sin(age * 23.0f));
    const auto ink = c.noteInk(note);
    const Fill glow { Shape::glow, 0.0f, 0.0f, 1.0f };
    if (note.fret == 0)
    {
        const auto& onset = c.track.onsets[static_cast<std::size_t>(note.onset)];
        const auto [laneLeft, laneRight] = c.laneEdges(onset.laneFret, onset.laneWidth);
        world.sprite(at, (laneRight - laneLeft) * 0.6f, 0.26f, ink.lit(2.0f).withAlpha(0.7f * level), glow);
        return;
    }
    world.sprite(at, 0.75f, 0.52f, ink.lit(2.2f).withAlpha(level), glow);
    world.sprite(at, 0.32f, 0.20f, ink::white.lit(2.2f).withAlpha(0.8f * level), glow);
}

// An empty outline on the string where the next notes land, closing in as they arrive.
void drawTargets(const SceneContext& c, FlatPainter& world)
{
    constexpr double kNoticeSec = 0.45;
    const auto& onsets = c.track.onsets;
    for (auto onset = firstAtOrAfter(onsets, c.now()); onset != onsets.end() && onset->timeSec < c.now() + kNoticeSec; ++onset)
    {
        if (onset->repeat)
            continue;
        for (int i = 0; i < onset->noteCount; ++i)
        {
            const auto& note = c.track.notes[static_cast<std::size_t>(onset->firstNote + i)];
            const auto near = 1.0f - static_cast<float>((note.startSec - c.now()) / kNoticeSec);
            const auto at = c.soundingPoint(note, note.startSec);
            const auto [left, right] = c.laneEdges(onset->laneFret, onset->laneWidth);
            const auto w = (note.fret == 0 ? (right - left) * 0.5f : c.layout.cellWidth(note.fret) * 0.42f) + 0.12f * (1.0f - near);
            const auto h = (note.fret == 0 ? 0.09f : 0.17f) + 0.12f * (1.0f - near);
            const auto ink = c.noteInk(note).lit(1.2f).withAlpha(0.7f * near * near);
            const Vec3 a { at.x - w, at.y - h, 0.0f }, b { at.x + w, at.y - h, 0.0f };
            const Vec3 d { at.x - w, at.y + h, 0.0f }, e { at.x + w, at.y + h, 0.0f };
            world.line(a, b, 0.03f, ink);
            world.line(d, e, 0.03f, ink);
            world.line(a, d, 0.03f, ink);
            world.line(b, e, 0.03f, ink);
        }
    }
}
} // namespace

void drawHits(const SceneContext& c, FlatPainter& world)
{
    drawTargets(c, world);

    const auto& notes = c.track.notes;
    for (auto i = c.track.firstNoteEndingAfter(c.now()); i < notes.size() && notes[i].startSec <= c.now(); ++i)
        if (notes[i].endSec > c.now() && !notes[i].has(Technique::mute) && !notes[i].has(Technique::palmMute))
            drawHeld(c, notes[i], world);

    const auto& onsets = c.track.onsets;
    for (auto onset = firstAtOrAfter(onsets, c.now() - kBurstSec); onset != onsets.end() && onset->timeSec <= c.now(); ++onset)
    {
        const auto strength = 1.0f / std::sqrt(static_cast<float>(onset->noteCount));
        for (int i = 0; i < onset->noteCount; ++i)
            if (const auto& note = notes[static_cast<std::size_t>(onset->firstNote + i)];
                !note.continues && note.startSec <= c.now())
                drawBurst(c, note, strength, world);
    }
}

void drawOverlay(const SceneContext& c, FlatPainter& overlay)
{
    if (c.frame.countInBeats <= 0)
        return;
    const Vec3 right { 1.0f, 0.0f, 0.0f };
    const Vec3 up { 0.0f, 1.0f, 0.0f };
    const Vec3 middle { 0.0f, 0.1f, 0.0f };
    overlay.quad(middle - right * 0.4f - up * 0.3f, middle + right * 0.4f - up * 0.3f, middle + right * 0.4f + up * 0.3f,
                 middle - right * 0.4f + up * 0.3f, ink::board.withAlpha(0.9f), { Shape::glow });
    overlay.text(juce::String(c.frame.countInBeats), middle - up * 0.1f, right, up, 0.2f, Align::centre, ink::white.lit(1.15f));
}

} // namespace toanjam::highway
