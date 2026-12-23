#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kRailGap = 0.5f;
constexpr float kLineY = 0.012f;

struct Board
{
    float left, right;

    explicit Board(const SceneLayout& layout)
        : left(std::min(layout.wireX(0.0f), layout.wireX(static_cast<float>(layout.fretCount())))),
          right(std::max(layout.wireX(0.0f), layout.wireX(static_cast<float>(layout.fretCount())))) {}
};

void drawSurface(const Board& board, FlatPainter& floor)
{
    constexpr auto kFade = SceneLayout::kNearZ + 1.6f;
    const auto surface = ink::board.withAlpha(0.86f);
    floor.floorRect(board.left, board.right, SceneLayout::kNearZ, kFade, 0.0f, surface.withAlpha(0.0f), surface);
    floor.floorRect(board.left, board.right, kFade, SceneLayout::kLength, 0.0f, surface, surface);
}

// A quiet band along the frets the hand covers, flowing over to the next position.
void drawLane(const SceneContext& c, FlatPainter& floor)
{
    if (c.track.hand.empty())
        return;
    const auto from = c.now() - c.layout.secondsAhead(1.2f);
    const auto to = c.horizonSec();
    std::vector<double> times { from };
    for (auto position = std::upper_bound(c.track.hand.begin(), c.track.hand.end(), from,
                                          [](double t, const HandPosition& h) { return t < h.endSec; });
         position != c.track.hand.end() && position->endSec - kGlideSec < to; ++position)
        for (int i = 0; i <= 8; ++i)
            if (const auto t = position->endSec + kGlideSec * (i / 8.0 - 1.0); t > times.back() && t < to)
                times.push_back(t);
    times.push_back(to);

    floor.beginStrip({ Shape::line, 0.0f });
    for (const auto t : times)
    {
        const auto [left, right] = c.laneAt(t);
        floor.stripPoint({ left, 0.004f, c.zAt(t) }, { right, 0.004f, c.zAt(t) }, c.style.lane);
    }
}

void drawGrid(const SceneContext& c, const Board& board, FlatPainter& floor)
{
    const auto strength = c.settings.gridBrightness;
    const auto grid = c.style.grid.lit(strength);
    for (int fret = 0; fret <= c.layout.fretCount(); ++fret)
    {
        const auto x = c.layout.wireX(static_cast<float>(fret));
        const auto ink = fret == 0 ? ink::white.withAlpha(0.6f) : grid;
        floor.line({ x, kLineY, 0.0f }, { x, kLineY, SceneLayout::kLength }, fret == 0 ? 0.045f : 0.028f, ink);
        floor.line({ x, kLineY, SceneLayout::kNearZ }, { x, kLineY, 0.0f }, 0.028f, ink.withAlpha(0.0f), ink.faded(0.6f));
    }

    const auto& beats = c.song.beats;
    for (auto beat = firstAtOrAfter(beats, c.now()); beat != beats.end() && beat->timeSec < c.horizonSec(); ++beat)
    {
        const auto z = c.zAt(beat->timeSec);
        floor.line({ board.left, kLineY, z }, { board.right, kLineY, z }, beat->downbeat ? 0.055f : 0.028f,
                   beat->downbeat ? grid.withAlpha(0.95f) : grid.faded(0.35f));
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
    const auto tint = ink::loop.withAlpha(0.028f);
    floor.floorRect(board.left, board.right, z0, z1, 0.006f, tint, tint);
    for (const auto edge : { c.frame.loop.startSec, c.frame.loop.endSec })
        if (const auto z = c.zAt(edge); z > 0.0f && z < SceneLayout::kLength)
            floor.line({ board.left, kLineY, z }, { board.right, kLineY, z }, 0.09f, ink::loop);
}
} // namespace

void drawFloor(const SceneContext& c, FlatPainter& floor)
{
    const Board board(c.layout);
    drawSurface(board, floor);
    drawLoop(c, board, floor);
    drawLane(c, floor);
    drawGrid(c, board, floor);
}

void drawRails(const SceneContext& c, FlatPainter& painter)
{
    const Board board(c.layout);
    const auto nutOnLeft = c.layout.towardsBridge() > 0.0f;
    const auto standing = normalised({ 0.0f, 1.0f, 0.5f });

    // Seen from the camera, the strings stand in front of the floor up to here.
    const auto eye = c.camera.eye();
    const auto top = c.layout.topY();
    const auto behindStrings = std::min(SceneLayout::kLength * 0.5f, top * -eye.z / std::max(0.1f, eye.y - top));

    // Signs stand beside the board, or at the edge of the picture when that is closer. They
    // leave before they would stand among the strings.
    const auto sign = [&](const juce::String& text, float z, bool left, float height, Ink ink)
    {
        const auto width = painter.textWidth(text) * height;
        const auto margin = 0.025f * (c.camera.rightEdge(z) - c.camera.leftEdge(z));
        const auto x = left ? std::max(board.left - kRailGap, c.camera.leftEdge(z) + margin + width)
                            : std::min(board.right + kRailGap, c.camera.rightEdge(z) - margin - width);
        painter.text(text, { x, 0.12f, z }, standing, height, left ? Align::right : Align::left,
                     ink.faded(smoothstep(behindStrings * 0.85f, behindStrings * 1.1f, z)), 0.75f);
    };

    const auto numberInk = Ink { 0.19f, 0.38f, 0.47f, 0.95f }.lit(c.settings.gridBrightness);
    const auto& beats = c.song.beats;
    auto beat = std::lower_bound(beats.begin(), beats.end(), c.horizonSec(),
                                 [](const BeatLine& b, double t) { return b.timeSec < t; });
    while (beat != beats.begin() && (--beat)->timeSec > c.now())
    {
        if (!beat->downbeat)
            continue;
        const auto z = c.zAt(beat->timeSec);
        sign(juce::String(beat->measure), z, nutOnLeft, 0.55f, numberInk);
    }

    for (const auto& section : c.song.sections)
    {
        const auto z = c.zAt(section.startSec);
        if (z <= 0.0f || z >= SceneLayout::kLength)
            continue;
        painter.line({ board.left, 0.02f, z }, { board.right, 0.02f, z }, 0.09f, ink::gold.withAlpha(0.6f));
        sign(juce::String(juce::CharPointer_UTF8(section.name.c_str())), z, !nutOnLeft, 0.55f, ink::gold);
    }
}

} // namespace toanjam::highway
