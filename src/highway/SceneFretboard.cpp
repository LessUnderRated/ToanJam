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
    float swing = 0.0f; // 0-1, how widely it moves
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
        const auto dull = note.has(Technique::mute) || note.has(Technique::palmMute);
        const auto swing = fade * std::exp(-static_cast<float>(age) * 1.6f) * (dull ? 0.3f : 1.0f);
        if (fade > 0.0f)
        {
            const auto when = std::min(c.now(), note.endSec);
            auto finger = c.soundingPoint(note, when);
            finger.y = lerp(c.noteY(note), finger.y, smoothstep(0.55f, 1.0f, fade)); // let go of a bent string
            result = { fade * (dull ? 0.5f : 1.0f), static_cast<float>(age), swing, note.fret == 0, finger };
        }
    }
    return result;
}

Ink inkOfString(const SceneContext& c, int s)
{
    return (c.track.percussion ? ink::silver : stringInk(c.track.slots[static_cast<std::size_t>(s)], c.settings.colourBlindPalette))
        .lit(c.settings.stringBrightness)
        .faded(1.0f - c.settings.stringTransparency);
}

Vec3 bridgeEnd(const SceneLayout& layout, int s)
{
    return { layout.wireX(static_cast<float>(layout.fretCount())) + kOverhang * layout.towardsBridge(), layout.stringY(s), 0.0f };
}

// Light around the part that rings.
void drawStringGlow(const SceneContext& c, int s, FlatPainter& board)
{
    const auto ringing = ringingOn(c, s);
    if (ringing.level <= 0.0f)
        return;
    const auto ink = inkOfString(c, s);
    const Vec3 nut { c.layout.wireX(0.0f), c.layout.stringY(s), 0.0f };
    board.line(ringing.open ? nut : ringing.finger, bridgeEnd(c.layout, s), 0.34f, ink.withAlpha(0.22f * ringing.level * ink.a),
               ink.withAlpha(0.0f), { Shape::line, 1.0f, 0.0f, 1.0f });
}

void drawString(const SceneContext& c, int s, FlatPainter& board)
{
    const auto& layout = c.layout;
    const auto index = static_cast<std::size_t>(s);
    const auto ink = inkOfString(c, s);
    const auto width = 0.026f + 0.00098f * c.track.gauges[index];
    const auto y = layout.stringY(s);
    const Vec3 nut { layout.wireX(0.0f), y, 0.0f };
    const Vec3 behindNut { nut.x - kOverhang * layout.towardsBridge(), y, 0.0f };
    const auto bridge = bridgeEnd(layout, s);
    const auto rod = [&](Vec3 a, Vec3 b, float ring) { board.line(a, b, width, ink, ink, { Shape::string, ring }); };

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
        rod(nut, finger, 0.0f);

    constexpr int kParts = 16;
    const auto phase = 0.055f * ringing.swing * std::cos(ringing.ageSec * 74.0f);
    const auto pointAt = [&](int i)
    {
        const auto t = static_cast<float>(i) / kParts;
        return finger + (bridge - finger) * t + Vec3 { 0.0f, phase * std::sin(juce::MathConstants<float>::pi * std::sqrt(t)), 0.0f };
    };
    for (int i = 0; i < kParts; ++i)
        rod(pointAt(i), pointAt(i + 1), 0.35f * ringing.level);
}

int inlayDots(int fret)
{
    const auto n = fret % 12;
    return fret > 0 && n == 0 ? 2 : n == 3 || n == 5 || n == 7 || n == 9 ? 1 : 0;
}
constexpr Vec3 kRowUp { 0.0f, 0.93f, 0.37f };
constexpr float kRowHeight = 0.29f;
constexpr float kRowGrowth = 1.3f; // for the next event
constexpr Vec3 kRowOrigin { 0.0f, 0.06f, -0.12f };
} // namespace

void drawFretboard(const SceneContext& c, FlatPainter& board)
{
    const auto& layout = c.layout;
    const auto last = layout.fretCount();
    const auto bottom = layout.bottomY();
    const auto top = layout.topY();
    const auto middle = (layout.stringY(0) + layout.stringY(layout.stringCount() - 1)) * 0.5f
        + (layout.stringCount() % 2 == 0 ? 0.0f : SceneLayout::kStringSpacing * 0.5f);
    for (int fret = 1; fret <= last; ++fret)
    {
        const auto x = layout.wireX(static_cast<float>(fret));
        board.line({ x, bottom, 0.0f }, { x, top, 0.0f }, 0.03f, ink::silver.withAlpha(0.26f));
        const auto dots = c.track.percussion ? 0 : inlayDots(fret);
        for (int dot = 0; dot < dots; ++dot)
        {
            const auto spread = dots == 2 ? SceneLayout::kStringSpacing * (dot == 0 ? 1.0f : -1.0f) : 0.0f;
            board.sprite({ layout.fretX(static_cast<float>(fret)), middle + spread, 0.0f }, 0.09f, 0.09f,
                         ink::silver.withAlpha(0.42f), { Shape::disc });
        }
    }

    const auto nut = layout.wireX(0.0f);
    board.line({ nut, bottom, 0.0f }, { nut, top, 0.0f }, 0.13f, ink::bone, ink::bone, { Shape::line, 0.1f });
    if (c.softGlow())
        for (int s = 0; s < layout.stringCount(); ++s)
            drawStringGlow(c, s, board);
}

void drawStrings(const SceneContext& c, FlatPainter& strings)
{
    for (int s = 0; s < c.layout.stringCount(); ++s)
        drawString(c, s, strings);
}

float fretRowTop(const SceneContext& c)
{
    const Vec3 middle { c.camera.eye().x, 0.0f, 0.0f };
    return c.camera.project(middle + kRowOrigin + kRowUp * (kRowHeight * kRowGrowth)).y;
}

void drawFretRow(const SceneContext& c, FlatPainter& numbers)
{
    const auto& layout = c.layout;
    const auto next = c.nextOnset();
    const auto since = next == c.track.onsets.begin() ? 1.0f : static_cast<float>(c.now() - (next - 1)->timeSec);
    const auto [left, right] = c.laneAt(c.now());

    struct Cue
    {
        float strength = 0.0f;
        Ink ink;
    };
    std::vector<Cue> cues(static_cast<std::size_t>(layout.fretCount()) + 1);
    const auto cue = [&](const Onset& onset, float strength)
    {
        for (int i = 0; i < onset.noteCount; ++i)
            if (const auto& note = c.noteOf(onset, i); note.fret <= layout.fretCount())
                if (auto& entry = cues[static_cast<std::size_t>(note.fret)]; strength > entry.strength)
                    entry = { strength, ink::white.mixed(c.noteInk(note), onset.chord ? 0.3f : 0.85f) };
    };
    if (next != c.track.onsets.begin())
        cue(*(next - 1), 1.0f - saturate(since / 0.12f));
    if (next != c.track.onsets.end())
        cue(*next, saturate(since / 0.08f));

    for (int fret = 1; fret <= layout.fretCount(); ++fret)
    {
        const auto x = layout.fretX(static_cast<float>(fret));
        const auto cell = layout.cellWidth(fret);
        const auto held = c.track.percussion ? 1.0f : saturate((x - left) / cell + 0.5f) * saturate((right - x) / cell + 0.5f);
        const auto& entry = cues[static_cast<std::size_t>(fret)];
        const auto text = c.track.percussion ? juce::String(drumLaneName(fret)) : juce::String(fret);
        const auto height = std::min(kRowHeight * lerp(0.8f, 1.0f, held) * lerp(1.0f, kRowGrowth, entry.strength),
                                     lerp(0.8f, 0.98f, entry.strength) * cell / numbers.textWidth(text));
        numbers.text(text, kRight * x + kRowOrigin, kRowUp, height, Align::centre,
                     ink::white.mixed(entry.ink, entry.strength).withAlpha(std::max(lerp(0.13f, 0.95f, held), entry.strength)), 0.0f);
    }
}

} // namespace toanjam::highway
