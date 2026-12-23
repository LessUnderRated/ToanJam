#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kHalfHeight = 0.195f;
constexpr float kBarHalfHeight = 0.0675f; // of an open string
constexpr float kHalfDepth = 0.20f;
constexpr float kBarHalfDepth = 0.09f;
constexpr float kDashHeight = 0.20f; // of a full tile
constexpr float kOpenHeight = 0.80f; // the same, when it has just opened
constexpr float kFullSec = 0.5f;     // before it is played
constexpr float kNumberShare = 0.78f; // most of a tile's height that writing takes up
constexpr float kWidestHalf = 0.54f;
constexpr float kWidthOfCell = 0.92f;
constexpr float kNumberHeight = 0.28f;
constexpr float kFrameNumberHeight = 0.235f; // inside the border of a dark tile
constexpr float kBorder = 0.055f;
constexpr float kDim = 0.92f; // against the strings, which are to stand out
const Ink kDarkInk { 0.0021f, 0.0027f, 0.0037f };
const Ink kDeadInk { 0.40f, 0.43f, 0.48f };

juce::String numberText(const SceneContext& c, const PreparedNote& note)
{
    if (note.has(Technique::mute))
        return markText(Mark::dead);
    if (c.track.percussion)
        return drumLaneName(note.fret);
    return note.has(Technique::ghostNote) ? "(" + juce::String(note.fret) + ")" : juce::String(note.fret);
}

void drawTile(const SceneContext& c, const Tile& tile, Mesh<SolidVertex>& solids)
{
    const auto& note = *tile.note;
    const auto ink = (note.has(Technique::mute) ? kDeadInk : c.noteInk(note)).lit(kDim * nearness(note.startSec - c.now()));
    const auto opacity = 1.0f - c.settings.noteTransparency;
    const auto add = [&](const Outline& outline, float forward, const Ink& colour, float bevel)
    {
        addSolid(solids, outline, tile.centre + Tile::front() * forward, tile.halfDepth, bevel, Tile::kLean, colour.withAlpha(opacity));
    };
    if (tile.bar)
    {
        add(pointedBar(tile.halfWidth, tile.halfHeight, 0.22f), 0.0f, ink, 0.02f);
        return;
    }

    // Palm muted notes are closed off by a dark cap on either side.
    const auto h = tile.halfHeight;
    const auto w = note.has(Technique::palmMute) ? tile.halfWidth * 0.84f : tile.halfWidth;
    const auto capped = w < tile.halfWidth;
    if (!c.style.darkTiles)
    {
        const auto corner = std::min(0.06f, h * 0.6f);
        const auto bevel = std::min(0.045f, h * 0.35f);
        if (capped)
            add(roundedBox(tile.halfWidth, h, corner), 0.0f, ink.lit(0.22f), bevel);
        add(roundedBox(w, h, corner), capped ? 0.012f : 0.0f, ink, bevel);
        return;
    }
    const auto border = std::min(kBorder, h * 0.45f);
    if (capped)
        add(roundedBox(tile.halfWidth, h, std::min(0.08f, h * 0.8f)), 0.0f, ink.lit(0.22f), 0.012f);
    add(roundedBox(w, h, capped ? 0.02f : std::min(0.08f, h * 0.8f)), 0.006f, ink, 0.012f);
    add(roundedBox(w - border, h - border, std::min(0.045f, h * 0.4f)), 0.012f, kDarkInk, 0.0f);
}
} // namespace

juce::String attackText(const PreparedNote& note)
{
    if (note.continues || note.has(Technique::mute))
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

juce::String shapeText(const PreparedNote& note)
{
    if (note.has(Technique::heavyAccent))
        return markText(Mark::heavyAccent);
    if (note.has(Technique::accent))
        return markText(Mark::accent);
    if (note.has(Technique::vibrato))
        return markText(Mark::vibrato);
    if (note.has(Technique::tremoloPicking))
        return markText(Mark::tremolo);
    if (note.has(Technique::trill))
        return "tr";
    if (note.has(Technique::staccato))
        return markText(Mark::staccato);
    return {};
}

std::vector<Tile> collectTiles(const SceneContext& c)
{
    std::vector<Tile> tiles;
    for (auto onset = c.nextOnset(); onset != c.track.onsets.end() && onset->timeSec < c.horizonSec(); ++onset)
    {
        if (isBar(*onset))
            continue;
        const auto open = 1.0f - smoothstep(0.0f, Tile::kOpeningSec, c.secondsUntil(onset->timeSec) - c.settings.revealSeconds);
        const auto approach = 1.0f - saturate((c.secondsUntil(onset->timeSec) - kFullSec)
                                              / std::max(0.1f, c.settings.revealSeconds - kFullSec));
        const auto grown = lerp(kOpenHeight, 1.0f, approach);
        for (int i = 0; i < onset->noteCount; ++i)
        {
            const auto& note = c.noteOf(*onset, i);
            Tile tile;
            tile.note = &note;
            tile.centre = c.comingPoint(note, note.startSec);
            tile.open = open;
            // A dead note has no pitch, so on an open string it is a tile like any other.
            tile.bar = note.fret == 0 && !note.has(Technique::mute);
            if (tile.bar)
            {
                const auto [left, right] = c.laneEdges(onset->laneFret, onset->laneWidth);
                tile.halfWidth = (right - left) * 0.5f;
                tile.halfHeight = kBarHalfHeight;
                tile.halfDepth = kBarHalfDepth;
            }
            else
            {
                tile.halfWidth = std::min(kWidestHalf, c.layout.cellWidth(note.fret) * 0.5f * kWidthOfCell);
                tile.halfHeight = kHalfHeight * lerp(kDashHeight, grown, open);
                tile.halfDepth = kHalfDepth * lerp(0.4f, 1.0f, open);
                if (onset->chord) // stacked tiles share the room between two strings, front and top together
                {
                    const auto room = 0.47f * SceneLayout::kStringSpacing * c.layout.climbAt(tile.centre.z);
                    const auto eye = c.camera.eye();
                    const auto steepness = (eye.y - tile.centre.y) / (tile.centre.z - eye.z);
                    tile.halfHeight = std::min(tile.halfHeight, room * 0.82f);
                    tile.halfDepth = std::min(tile.halfDepth, (room - tile.halfHeight) / std::max(0.05f, steepness));
                }
            }
            tile.centre.z += tile.halfDepth; // the front is what meets the string

            const auto w = kRight * tile.halfWidth;
            const auto h = Tile::up() * tile.halfHeight;
            const auto d = Tile::front() * tile.halfDepth;
            const auto& m = tile.centre;
            tile.screen = screenBoxOf(c, { m - w - h - d, m + w - h - d, m - w + h - d, m + w + h - d,
                                           m - w - h + d, m + w - h + d, m - w + h + d, m + w + h + d });
            tiles.push_back(tile);
        }
    }
    return tiles;
}

std::vector<TileText> placeNumbers(const SceneContext& c, const std::vector<Tile>& tiles, TextAtlas& atlas)
{
    std::vector<TileText> texts;
    const auto border = c.style.darkTiles ? kBorder : 0.0f;

    // Adds a text unless something covers it, and returns how visible it is.
    const auto add = [&](const Tile& tile, const juce::String& text, bool symbol, float x, float height, float alpha)
    {
        TileText entry;
        entry.tile = &tile;
        entry.text = text;
        entry.symbol = symbol;
        entry.height = height;
        entry.origin = tile.centre + Tile::front() * (tile.halfDepth + 0.02f) - Tile::up() * (height * 0.5f) + kRight * x;
        entry.screen = screenBoxOf(c, entry.origin, Tile::up(), atlas.width(text) * height, height, Align::centre);

        // Only what is played earlier can stand in front; the other notes of a chord lie beside it.
        const auto clearance = 0.3f * (entry.screen.top - entry.screen.bottom);
        for (const auto& other : tiles)
        {
            if (other.note->onset > tile.note->onset || alpha <= 0.0f)
                break;
            if (&other == &tile)
                continue;
            const auto gap = entry.screen.gapTo(other.screen);
            alpha = std::min(alpha, other.note->onset == tile.note->onset ? (gap > 0.0f ? 1.0f : 0.0f)
                                                                          : smoothstep(0.0f, clearance, gap));
        }
        entry.alpha = alpha;
        if (alpha > 0.0f)
            texts.push_back(std::move(entry));
        return alpha;
    };

    for (const auto& tile : tiles)
    {
        const auto legible = saturate((tile.open - 0.6f) / 0.35f); // writing needs a tile that is nearly open
        if (legible <= 0.0f)
            break; // the rest is further off still
        if (tile.bar)
            continue;

        const auto numberHeight = std::min(c.style.darkTiles ? kFrameNumberHeight : kNumberHeight,
                                           2.0f * (tile.halfHeight - border) * (c.style.darkTiles ? 0.9f : kNumberShare));
        // The number and its symbols stand in the middle as one group, smaller if they have to be.
        const auto number = numberText(c, *tile.note);
        const auto attack = attackText(*tile.note);
        const auto shape = shapeText(*tile.note);
        const auto symbolHeight = numberHeight * 0.72f;
        const auto symbolWidth = [&](const juce::String& text)
        { return text.isEmpty() ? 0.0f : atlas.width(text) * symbolHeight + 0.035f; };
        const auto numberWidth = atlas.width(number) * numberHeight;
        const auto total = symbolWidth(attack) + numberWidth + symbolWidth(shape);
        const auto room = (tile.halfWidth - border) * (tile.note->has(Technique::palmMute) ? 1.60f : 1.84f);
        const auto scale = std::min(1.0f, room / total);

        const auto left = -0.5f * total;
        const auto visible = add(tile, number, false, (left + symbolWidth(attack) + numberWidth * 0.5f) * scale, numberHeight * scale, legible);
        const auto addSymbol = [&](const juce::String& text, float centre)
        {
            if (text.isNotEmpty() && visible > 0.0f) // they go when the number does
                add(tile, text, true, centre * scale, symbolHeight * scale, visible);
        };
        addSymbol(attack, left + atlas.width(attack) * symbolHeight * 0.5f);
        addSymbol(shape, -left - atlas.width(shape) * symbolHeight * 0.5f);
    }
    return texts;
}

void drawTiles(const SceneContext& c, const std::vector<Tile>& tiles, Mesh<SolidVertex>& solids)
{
    for (auto tile = tiles.rbegin(); tile != tiles.rend(); ++tile)
        drawTile(c, *tile, solids);
}

void drawFootprints(const SceneContext& c, const std::vector<Tile>& tiles, FlatPainter& board)
{
    for (auto tile = tiles.rbegin(); tile != tiles.rend(); ++tile)
    {
        if (tile->bar || c.onsetOf(*tile->note).chord) // a chord has its frame
            continue;
        // Gone before they are seen among the strings, where they would look like notes themselves.
        const auto& at = tile->centre;
        const Vec3 foot { at.x, 0.016f, at.z };
        const auto lowest = c.camera.project({ at.x, c.layout.topY(), 0.0f }).y;
        const auto clear = smoothstep(lowest, lowest + 0.12f, c.camera.project(foot).y);
        const auto ink = c.noteInk(*tile->note).withAlpha(0.28f * clear);
        if (clear <= 0.0f)
            continue;
        const auto x = kRight * tile->halfWidth;
        board.line(foot - x, foot + x, 0.06f, ink);
        board.line(foot, { at.x, at.y - tile->halfHeight, at.z }, 0.025f, ink);
    }
}

void drawNumbers(const SceneContext& c, const std::vector<TileText>& texts, FlatPainter& numbers)
{
    // Dark writing needs a tile behind it that is still bright.
    const auto faint = c.settings.noteTransparency > 0.45f;
    const auto ink = c.style.darkTiles || faint ? ink::white : kDarkInk;
    for (const auto& entry : texts)
        numbers.text(entry.text, entry.origin, Tile::up(), entry.height, Align::centre, ink.withAlpha(entry.alpha), faint ? 0.8f : 0.0f);
}

} // namespace toanjam::highway
