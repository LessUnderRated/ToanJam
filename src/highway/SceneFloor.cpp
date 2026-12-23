#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kRailGap = 0.5f;
constexpr float kLineY = 0.012f;

bool hasInlay(int fret)
{
    const auto n = fret % 12;
    return n == 3 || n == 5 || n == 7 || n == 9 || (n == 0 && fret > 0);
}

struct Board
{
    float left, right;

    explicit Board(const SceneLayout& layout)
        : left(std::min(layout.wireX(0.0f), layout.wireX(static_cast<float>(layout.fretCount())))),
          right(std::max(layout.wireX(0.0f), layout.wireX(static_cast<float>(layout.fretCount())))) {}
};

void drawSurface(const SceneContext& c, const Board& board, FlatPainter& floor)
{
    constexpr auto kFade = SceneLayout::kNearZ + 1.6f;
    const auto surface = ink::board.withAlpha(0.86f);
    const Fill plain { Shape::line, 0.0f };
    floor.floorRect(board.left, board.right, SceneLayout::kNearZ, kFade, 0.0f, surface.withAlpha(0.0f), surface, plain);
    floor.floorRect(board.left, board.right, kFade, SceneLayout::kLength, 0.0f, surface, surface, plain);

    const auto strength = c.settings.gridBrightness;
    for (int fret = 1; fret <= c.layout.fretCount(); ++fret)
        if (c.track.percussion ? fret % 2 == 1 : hasInlay(fret))
        {
            const auto shade = ink::structure.withAlpha((fret % 12 == 0 ? 0.17f : 0.085f) * strength);
            const auto [left, right] = c.laneEdges(fret, 1);
            floor.floorRect(left, right, 0.0f, SceneLayout::kLength, 0.0f, shade, shade, { Shape::line, 0.0f, 0.0f, 1.0f });
        }
}

void drawLanes(const SceneContext& c, FlatPainter& floor)
{
    constexpr double kLeadSec = 0.05; // so that a block sits wholly inside its own lane
    const Fill light { Shape::line, 0.0f, 0.0f, 1.0f };
    const auto& hand = c.track.hand;
    auto position = std::upper_bound(hand.begin(), hand.end(), c.now(),
                                     [](double t, const HandPosition& h) { return t < h.endSec; });
    for (; position != hand.end() && position->startSec < c.horizonSec(); ++position)
    {
        const auto first = position == hand.begin();
        const auto z0 = std::max(-1.0f, first ? -1.0f : c.zAt(position->startSec - kLeadSec));
        const auto z1 = std::min(SceneLayout::kLength, c.zAt(position->endSec - kLeadSec));
        if (z1 <= z0)
            continue;
        const auto [left, right] = c.laneEdges(position->fret, position->width);
        const Ink tint { 0.030f, 0.105f, 0.165f, 0.62f };
        floor.floorRect(left, right, z0, z1, 0.004f, tint, tint, light);
        const Ink edge { 0.10f, 0.42f, 0.62f, 0.75f };
        for (const auto x : { left, right })
            floor.line({ x, kLineY, z0 }, { x, kLineY, z1 }, 0.045f, edge, edge, { Shape::line, 0.6f, 0.0f, 1.0f });
        if (z0 > 0.0f)
            floor.line({ left, kLineY, z0 }, { right, kLineY, z0 }, 0.05f, edge.faded(0.7f));
    }
}

void drawGrid(const SceneContext& c, const Board& board, FlatPainter& floor)
{
    const auto strength = std::min(1.5f, c.settings.gridBrightness);
    for (int fret = 0; fret <= c.layout.fretCount(); ++fret)
    {
        const auto x = c.layout.wireX(static_cast<float>(fret));
        const auto edge = fret == 0 || fret == c.layout.fretCount();
        const auto ink = ink::structure.lit(edge ? 1.5f : 1.0f).withAlpha((edge ? 0.9f : 0.62f) * strength);
        floor.line({ x, kLineY, 0.0f }, { x, kLineY, SceneLayout::kLength }, edge ? 0.05f : 0.03f, ink);
        floor.line({ x, kLineY, SceneLayout::kNearZ }, { x, kLineY, 0.0f }, 0.03f, ink.withAlpha(0.0f), ink.faded(0.6f));
    }

    const auto& beats = c.song.beats;
    for (auto beat = firstAtOrAfter(beats, c.now()); beat != beats.end() && beat->timeSec < c.horizonSec(); ++beat)
    {
        const auto z = c.zAt(beat->timeSec);
        const auto ink = beat->downbeat ? ink::structure.lit(2.6f).withAlpha(0.95f * strength)
                                        : ink::structure.withAlpha(0.6f * strength);
        floor.line({ board.left, kLineY, z }, { board.right, kLineY, z }, beat->downbeat ? 0.07f : 0.03f, ink);
    }
}

void drawLoop(const SceneContext& c, const Board& board, FlatPainter& floor)
{
    if (!c.frame.loop.isActive())
        return;
    const auto z0 = std::max(-1.0f, c.zAt(c.frame.loop.startSec));
    const auto z1 = std::min(SceneLayout::kLength, c.zAt(c.frame.loop.endSec));
    if (z1 <= z0)
        return;
    const auto tint = ink::loop.withAlpha(0.13f);
    floor.floorRect(board.left, board.right, z0, z1, 0.006f, tint, tint, { Shape::line, 0.0f, 0.0f, 1.0f });
    for (const auto edge : { c.frame.loop.startSec, c.frame.loop.endSec })
        if (const auto z = c.zAt(edge); z > 0.0f && z < SceneLayout::kLength)
            floor.line({ board.left, kLineY, z }, { board.right, kLineY, z }, 0.12f, ink::loop.lit(1.6f));
}
} // namespace

void drawFloor(const SceneContext& c, FlatPainter& floor)
{
    const Board board(c.layout);
    drawSurface(c, board, floor);
    drawLoop(c, board, floor);
    drawLanes(c, floor);
    drawGrid(c, board, floor);
}

void drawRails(const SceneContext& c, FlatPainter& world)
{
    const Board board(c.layout);
    const auto nutOnLeft = c.layout.towardsBridge() > 0.0f;
    const auto standing = normalised({ 0.0f, 1.0f, 0.5f });

    // Signs stand beside the board, or at the edge of the picture when that is closer. They
    // leave before they would stand among the strings.
    const auto sign = [&](const juce::String& text, float z, bool left, float height, Ink ink)
    {
        const auto width = world.textWidth(text) * height;
        const auto margin = 0.025f * (c.camera.rightEdge(z) - c.camera.leftEdge(z));
        const auto x = left ? std::max(board.left - kRailGap, c.camera.leftEdge(z) + margin + width)
                            : std::min(board.right + kRailGap, c.camera.rightEdge(z) - margin - width);
        world.text(text, { x, 0.12f, z }, { 1.0f, 0.0f, 0.0f }, standing, height, left ? Align::right : Align::left,
                   ink.faded(smoothstep(1.5f, 5.0f, z)));
    };

    const auto strength = std::min(1.5f, c.settings.gridBrightness);
    const auto& beats = c.song.beats;
    auto beat = std::lower_bound(beats.begin(), beats.end(), c.horizonSec(),
                                 [](const BeatLine& b, double t) { return b.timeSec < t; });
    while (beat != beats.begin() && (--beat)->timeSec > c.now())
    {
        if (!beat->downbeat)
            continue;
        const auto z = c.zAt(beat->timeSec);
        const auto post = ink::structure.lit(3.0f).withAlpha(0.8f * strength);
        for (const auto x : { board.left, board.right })
            world.line({ x, 0.0f, z }, { x, 1.5f, z }, 0.06f, post, post.withAlpha(0.0f));
        sign(juce::String(beat->measure), z, nutOnLeft, 0.62f, Ink { 0.20f, 0.52f, 0.72f, 0.95f * strength });
    }

    for (const auto& section : c.song.sections)
    {
        const auto z = c.zAt(section.startSec);
        if (z <= 0.0f || z >= SceneLayout::kLength)
            continue;
        world.line({ board.left, 0.02f, z }, { board.right, 0.02f, z }, 0.09f, ink::gold.withAlpha(0.75f));
        sign(juce::String(juce::CharPointer_UTF8(section.name.c_str())), z, !nutOnLeft, 0.62f,
             ink::gold);
    }
}

} // namespace toanjam::highway
