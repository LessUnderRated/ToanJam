#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kOverhang = 0.75f; // how far the strings run past the nut and the last fret

struct Ringing
{
    float level = 0.0f; // 0-1
    float fret = 0.0f;
    float bend = 0.0f;
    float ageSec = 0.0f;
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
            result = { level, c.track.fretAt(note, when), c.track.bendAt(note, when), static_cast<float>(age) };
        }
    }
    return result;
}

void drawString(const SceneContext& c, int s, FlatPainter& world)
{
    const auto& layout = c.layout;
    const auto index = static_cast<std::size_t>(s);
    const auto ink = c.track.percussion ? ink::silver : stringInk(c.track.slots[index], c.settings.colourBlindPalette);
    const auto brightness = c.settings.stringBrightness;
    const auto y = layout.stringY(s);
    const auto width = 0.026f + 0.00098f * c.track.gauges[index];
    const auto ringing = ringingOn(c, s);

    const auto start = layout.wireX(0.0f) - kOverhang * layout.towardsBridge();
    const auto end = layout.wireX(static_cast<float>(layout.fretCount())) + kOverhang * layout.towardsBridge();
    const auto rod = [&](Vec3 a, Vec3 b, float ring)
    { world.line(a, b, width, ink.lit(brightness), ink.lit(brightness), { Shape::string, ring }); };
    if (ringing.level <= 0.0f)
    {
        rod({ start, y, 0.0f }, { end, y, 0.0f }, 0.0f);
        return;
    }

    // From the finger to the bridge the string swings; behind the finger it stays quiet.
    const auto shift = c.bendShift(ringing.bend);
    const Vec3 finger { ringing.fret > 0.0f ? layout.fretX(ringing.fret) + shift.x : layout.wireX(0.0f), y + shift.y, 0.0f };
    rod({ start, y, 0.0f }, finger, 0.12f * ringing.level);

    constexpr int kParts = 16;
    const auto swing = 0.075f * ringing.level;
    const auto phase = std::cos(ringing.ageSec * 74.0f);
    const auto pointAt = [&](int i, float side)
    {
        const auto t = static_cast<float>(i) / kParts;
        return Vec3 { lerp(finger.x, end, t),
                      lerp(finger.y, y, t) + swing * side * std::sin(juce::MathConstants<float>::pi * std::sqrt(t)), 0.0f };
    };
    world.beginStrip({ Shape::line, 0.35f, 0.0f, 1.0f });
    for (int i = 0; i <= kParts; ++i)
        world.stripPoint(pointAt(i, 1.0f), pointAt(i, -1.0f), 0.0f, ink.lit(1.3f).withAlpha(0.35f * ringing.level));
    for (int i = 0; i < kParts; ++i)
        rod(pointAt(i, phase), pointAt(i + 1, phase),
            ringing.level * lerp(1.7f, 0.6f, static_cast<float>(i) / kParts));
}

// The colour a fret number takes on as the next note there arrives, white when none is close.
Ink numberInk(const SceneContext& c, int fret)
{
    constexpr double kNoticeSec = 0.5;
    const auto& onsets = c.track.onsets;
    for (auto onset = firstAtOrAfter(onsets, c.now() - 0.1); onset != onsets.end() && onset->timeSec < c.now() + kNoticeSec; ++onset)
        for (int i = 0; i < onset->noteCount; ++i)
            if (const auto& note = c.track.notes[static_cast<std::size_t>(onset->firstNote + i)]; note.fret == fret)
            {
                const auto near = saturate(1.0f - static_cast<float>((note.startSec - c.now()) / kNoticeSec));
                return ink::white.mixed(c.noteInk(note).lit(1.5f), near);
            }
    return ink::white;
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
    const auto hand = c.track.handAt(c.now() + 0.05);
    const auto inHand = [&](int fret) { return !c.track.hand.empty() && fret >= hand.fret && fret < hand.fret + hand.width; };

    const Fill cover { Shape::line, 0.0f };
    const Fill light { Shape::line, 0.0f, 0.0f, 1.0f };
    world.quad({ nut, bottom, 0.0f }, { end, bottom, 0.0f }, { end, top, 0.0f }, { nut, top, 0.0f },
               ink::board.lit(1.5f).withAlpha(0.34f), cover);
    if (!c.track.hand.empty())
    {
        const auto [left, right] = c.laneEdges(hand.fret, hand.width);
        world.quad({ left, bottom, 0.0f }, { right, bottom, 0.0f }, { right, top, 0.0f }, { left, top, 0.0f },
                   Ink { 0.05f, 0.16f, 0.25f, 0.30f }, light);
    }

    const auto dotOffset = layout.stringCount() % 2 == 0 ? 0.0f : layout.stringSpacing() * 0.5f;
    for (int fret = 1; fret <= last; ++fret)
    {
        const auto x = layout.wireX(static_cast<float>(fret));
        const auto bright = inHand(fret) || inHand(fret + 1);
        world.line({ x, bottom, 0.0f }, { x, top, 0.0f }, 0.05f, ink::silver.withAlpha(bright ? 0.95f : 0.45f));

        const auto dots = c.track.percussion ? 0 : inlayDots(fret);
        for (int dot = 0; dot < dots; ++dot)
        {
            const auto spread = dots == 2 ? layout.stringSpacing() * (dot == 0 ? 1.0f : -1.0f) : 0.0f;
            world.sprite({ layout.fretX(static_cast<float>(fret)), (bottom + top) * 0.5f + dotOffset + spread, 0.02f }, 0.10f,
                         0.10f, ink::white.withAlpha(0.62f), { Shape::disc });
        }

        const auto held = c.track.percussion || inHand(fret);
        if (held || inlayDots(fret) > 0)
        {
            const auto text = c.track.percussion ? juce::String(drumLaneName(fret)) : juce::String(fret);
            const auto height = std::min(held ? 0.36f : 0.27f, 0.8f * layout.cellWidth(fret) / world.textWidth(text));
            world.text(text, { layout.fretX(static_cast<float>(fret)), 0.10f, -0.12f }, { 1.0f, 0.0f, 0.0f },
                       normalised({ 0.0f, 1.0f, 0.4f }), height, Align::centre,
                       numberInk(c, fret).withAlpha((held ? 1.0f : 0.4f) * c.settings.numberOpacity), 0.8f);
        }
    }

    addSolid(solids, roundedBox(0.075f, (top - bottom) * 0.5f, 0.03f),
             { nut - 0.05f * layout.towardsBridge(), (top + bottom) * 0.5f, 0.0f }, 0.09f, 0.03f, ink::white, 0.12f);

    for (int s = 0; s < layout.stringCount(); ++s)
        drawString(c, s, world);
}

} // namespace toanjam::highway
