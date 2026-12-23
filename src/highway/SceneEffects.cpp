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

// Light of many notes at once adds up, so each gives less in a chord.
float shareOf(const Onset& onset)
{
    return std::pow(static_cast<float>(onset.noteCount), -0.7f);
}

void drawBurst(const SceneContext& c, const PreparedNote& note, FlatPainter& world)
{
    const auto age = static_cast<float>((c.now() - note.startSec) / kBurstSec); // 0-1
    const auto at = c.soundingPoint(note, std::min(c.now(), note.endSec)) + Vec3 { 0.0f, 0.0f, -0.05f };
    const auto dull = note.has(Technique::mute) || note.has(Technique::palmMute);
    const auto ink = dull ? c.noteInk(note).mixed(ink::silver, 0.5f) : c.noteInk(note);
    const auto fade = (1.0f - age) * (1.0f - age) * shareOf(c.onsetOf(note)) * (dull ? 0.45f : 1.0f);
    const Fill glow { Shape::glow, 0.0f, 0.0f, 1.0f };

    if (note.fret == 0)
    {
        world.sprite(at, c.boxOf(note).halfWidth * (1.2f + 0.5f * age), 0.36f, ink.lit(2.2f).withAlpha(fade), glow);
        return;
    }
    world.sprite(at, 0.8f + 0.4f * age, 0.62f + 0.4f * age, ink.lit(2.4f).withAlpha(fade), glow);
    if (c.style.openFrames)
        return; // this look lights the fret instead

    const auto size = 0.3f + 0.75f * std::sqrt(age);
    world.sprite(at, size, size, ink.lit(1.4f).withAlpha(fade * 0.6f), { Shape::ring, 0.88f, 0.10f, 1.0f });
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
                   ink.lit(3.0f).withAlpha(fade), { Shape::line, 0.7f, 0.0f, 1.0f });
    }
}

// The light under the finger while a note is held.
void drawHeld(const SceneContext& c, const PreparedNote& note, FlatPainter& world)
{
    const auto age = static_cast<float>(c.now() - note.startSec);
    const auto level = c.presence(note) * (0.55f + 0.45f * std::exp(-age * 2.0f)) * saturate(age / 0.03f) * shareOf(c.onsetOf(note));
    const auto at = c.soundingPoint(note, std::min(c.now(), note.endSec)) + Vec3 { 0.0f, 0.0f, -0.04f };
    const auto box = c.boxOf(note);
    const auto ink = c.noteInk(note);
    world.sprite(at, box.halfWidth + (note.fret == 0 ? 0.2f : 0.45f), note.fret == 0 ? 0.26f : 0.55f,
                 ink.lit(1.7f).withAlpha(level), { Shape::glow, 0.0f, 0.0f, 1.0f });
    if (!c.style.openFrames || note.fret == 0)
        return;
    const auto reach = box.halfWidth * 1.7f;
    const auto beam = ink.lit(0.9f).withAlpha(0.55f * level);
    const Fill soft { Shape::line, 1.0f, 0.0f, 1.0f };
    world.floorRect(at.x - reach, at.x + reach, 0.0f, 9.0f, 0.02f, beam, beam.withAlpha(0.0f), soft);
    world.floorRect(at.x - reach, at.x + reach, SceneLayout::kNearZ, 0.0f, 0.02f, beam.withAlpha(0.0f), beam, soft);
}

// The shape of the next chord, outlined on the strings just before it lands.
void drawNextShape(const SceneContext& c, FlatPainter& world)
{
    constexpr float kNoticeSec = 1.0f;
    const auto& onsets = c.track.onsets;
    const auto next = std::upper_bound(onsets.begin(), onsets.end(), c.now(),
                                       [](double t, const Onset& onset) { return t < onset.timeSec; });
    if (next == onsets.end() || !next->chord)
        return;
    const auto near = saturate(1.0f - static_cast<float>(next->timeSec - c.now()) / kNoticeSec);
    const auto since = next == onsets.begin() ? 1.0f : static_cast<float>(c.now() - (next - 1)->timeSec);
    for (int i = 0; i < next->noteCount; ++i)
    {
        const auto& note = c.noteOf(*next, i);
        const auto box = c.boxOf(note);
        const auto at = c.soundingPoint(note, note.startSec);
        const auto w = box.halfWidth + 0.03f;
        const auto h = box.halfHeight + 0.03f;
        const auto ink = c.noteInk(note).lit(1.1f).withAlpha(0.95f * near * saturate(since / 0.1f));
        const Vec3 x { w, 0.0f, 0.0f };
        const Vec3 y { 0.0f, h, 0.0f };
        world.quad(at - x - y, at + x - y, at + x + y, at - x + y, ink, { Shape::frame, w / h, 0.035f / h });
    }
}
} // namespace

void drawHits(const SceneContext& c, FlatPainter& world)
{
    drawNextShape(c, world);

    const auto& notes = c.track.notes;
    for (auto i = c.track.firstNoteEndingAfter(c.now() - kPassSec); i < notes.size() && notes[i].startSec <= c.now(); ++i)
        if (!notes[i].has(Technique::mute) && !notes[i].has(Technique::palmMute))
            drawHeld(c, notes[i], world);

    const auto& onsets = c.track.onsets;
    for (auto onset = firstAtOrAfter(onsets, c.now() - kBurstSec); onset != onsets.end() && onset->timeSec <= c.now(); ++onset)
        for (int i = 0; i < onset->noteCount; ++i)
            if (const auto& note = c.noteOf(*onset, i); !note.continues && note.startSec <= c.now())
                drawBurst(c, note, world);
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
