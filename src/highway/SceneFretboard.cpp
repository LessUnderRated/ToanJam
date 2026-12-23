#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kOverhang = 0.75f; // how far the strings run past the nut and the last fret

// What a string is doing at this moment.
struct Ringing
{
    float level = 0.0f; // 0-1
    float ageSec = 0.0f;
    bool open = true;
    Vec3 finger; // where it is held down, pushed out of its place by a bend
};

Ringing ringingOn(const SceneContext& c, int stringIndex)
{
    constexpr double kReleaseSec = 0.18;
    Ringing result;
    if (c.track.percussion)
        return result;
    const auto& notes = c.track.notes;
    for (auto i = c.track.firstNoteEndingAfter(c.now() - 0.5); i < notes.size() && notes[i].startSec <= c.now(); ++i)
    {
        const auto& note = notes[i];
        if (note.stringIndex != stringIndex)
            continue;
        const auto age = c.now() - note.startSec;
        const auto end = std::max(note.endSec, note.startSec + 0.10);
        const auto fade = saturate(1.0f - static_cast<float>((c.now() - end) / kReleaseSec));
        const auto level = fade * (0.45f + 0.55f * std::exp(-static_cast<float>(age) * 1.8f))
            * (note.has(Technique::mute) || note.has(Technique::palmMute) ? 0.4f : 1.0f);
        if (level > 0.0f)
        {
            const auto when = std::min(c.now(), note.endSec);
            auto finger = c.soundingPoint(note, when);
            finger.y = lerp(c.noteY(note), finger.y, smoothstep(0.55f, 1.0f, fade)); // let go of a bent string
            result = { level, static_cast<float>(age), note.fret == 0, finger };
        }
    }
    return result;
}

void drawString(const SceneContext& c, int s, FlatPainter& world)
{
    const auto& layout = c.layout;
    const auto index = static_cast<std::size_t>(s);
    const auto ink = (c.track.percussion ? ink::silver : stringInk(c.track.slots[index], c.settings.colourBlindPalette))
                         .lit(c.settings.stringBrightness);
    const auto width = 0.026f + 0.00098f * c.track.gauges[index];
    const auto y = layout.stringY(s);
    const Vec3 nut { layout.wireX(0.0f), y, 0.0f };
    const Vec3 behindNut { nut.x - kOverhang * layout.towardsBridge(), y, 0.0f };
    const Vec3 bridge { layout.wireX(static_cast<float>(layout.fretCount())) + kOverhang * layout.towardsBridge(), y, 0.0f };
    const auto rod = [&](Vec3 a, Vec3 b, float ring) { world.line(a, b, width, ink, ink, { Shape::string, ring }); };

    const auto ringing = ringingOn(c, s);
    if (ringing.level <= 0.0f)
    {
        rod(behindNut, bridge, 0.0f);
        return;
    }

    // A pushed string runs straight from the nut to the finger and straight on to the bridge.
    // Only the part beyond the finger swings.
    rod(behindNut, nut, 0.0f);
    const auto finger = ringing.open ? nut : ringing.finger;
    if (!ringing.open)
        rod(nut, finger, 0.12f * ringing.level);

    constexpr int kParts = 16;
    const auto swing = 0.07f * ringing.level;
    const auto phase = std::cos(ringing.ageSec * 74.0f);
    const auto pointAt = [&](int i, float side)
    {
        const auto t = static_cast<float>(i) / kParts;
        return finger + (bridge - finger) * t
             + Vec3 { 0.0f, swing * side * std::sin(juce::MathConstants<float>::pi * std::sqrt(t)), 0.0f };
    };
    world.beginStrip({ Shape::line, 0.35f, 0.0f, 1.0f });
    for (int i = 0; i <= kParts; ++i)
        world.stripPoint(pointAt(i, 1.0f), pointAt(i, -1.0f), 0.0f, ink.withAlpha(0.35f * ringing.level));
    for (int i = 0; i < kParts; ++i)
        rod(pointAt(i, phase), pointAt(i + 1, phase), ringing.level * lerp(1.5f, 0.6f, static_cast<float>(i) / kParts));
}

int inlayDots(int fret)
{
    const auto n = fret % 12;
    return fret > 0 && n == 0 ? 2 : n == 3 || n == 5 || n == 7 || n == 9 ? 1 : 0;
}
} // namespace

void drawFretboard(const SceneContext& c, Mesh<SolidVertex>& solids, FlatPainter& world)
{
    const auto& layout = c.layout;
    const auto last = layout.fretCount();
    const auto nut = layout.wireX(0.0f);
    const auto end = layout.wireX(static_cast<float>(last));
    const auto bottom = layout.bottomY();
    const auto top = layout.topY();
    const auto [laneLeft, laneRight] = c.laneAt(c.now());
    // 1 for a fret under the hand, 0 for one outside, in between while the hand moves over.
    const auto underHand = [&, left = laneLeft, right = laneRight](int fret)
    {
        const auto x = layout.fretX(static_cast<float>(fret));
        const auto half = layout.cellWidth(fret) * 0.5f;
        return saturate((x - left + half) / (2.0f * half)) * saturate((right - x + half) / (2.0f * half));
    };

    const Fill cover { Shape::line, 0.0f };
    const Fill light { Shape::line, 0.0f, 0.0f, 1.0f };
    world.quad({ nut, bottom, 0.0f }, { end, bottom, 0.0f }, { end, top, 0.0f }, { nut, top, 0.0f },
               ink::board.lit(1.5f).withAlpha(0.34f), cover);
    if (!c.track.hand.empty())
        world.quad({ laneLeft, bottom, 0.0f }, { laneRight, bottom, 0.0f }, { laneRight, top, 0.0f }, { laneLeft, top, 0.0f },
                   c.style.lane.faded(0.8f), light);

    const auto dotOffset = layout.stringCount() % 2 == 0 ? 0.0f : layout.stringSpacing() * 0.5f;
    for (int fret = 1; fret <= last; ++fret)
    {
        const auto x = layout.wireX(static_cast<float>(fret));
        const auto held = c.track.percussion ? 1.0f : underHand(fret);
        const auto bright = std::max(held, fret < last ? underHand(fret + 1) : 0.0f);
        world.line({ x, bottom, 0.0f }, { x, top, 0.0f }, 0.045f, ink::silver.withAlpha(lerp(0.32f, 0.85f, bright)));

        const auto dots = c.track.percussion ? 0 : inlayDots(fret);
        for (int dot = 0; dot < dots; ++dot)
        {
            const auto spread = dots == 2 ? layout.stringSpacing() * (dot == 0 ? 1.0f : -1.0f) : 0.0f;
            world.sprite({ layout.fretX(static_cast<float>(fret)), (bottom + top) * 0.5f + dotOffset + spread, 0.02f }, 0.10f,
                         0.10f, ink::white.withAlpha(0.62f), { Shape::disc });
        }

    }

    SolidLook bone;
    bone.ink = ink::white;
    bone.glow = 0.12f;
    addSolid(solids, roundedBox(0.075f, (top - bottom) * 0.5f, 0.03f),
             { nut - 0.05f * layout.towardsBridge(), (top + bottom) * 0.5f, 0.0f }, 0.09f, bone);

    for (int s = 0; s < layout.stringCount(); ++s)
        drawString(c, s, world);
}

} // namespace toanjam::highway
