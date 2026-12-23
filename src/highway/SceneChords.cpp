#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
const Ink kChordInk { 0.397f, 0.658f, 0.791f };

// One strip on the board says how long to hold, whatever the number of strings. It runs
// out at the strings as the chord ends.
void drawHoldStrip(const SceneContext& c, double startSec, double endSec, std::pair<float, float> edges, FlatPainter& board)
{
    constexpr double kLeastSec = 0.4;
    if (endSec - startSec < kLeastSec || endSec <= c.now())
        return;
    const auto [left, right] = edges;
    const auto z0 = std::max(0.0f, c.zAt(startSec));
    const auto z1 = std::min(SceneLayout::kLength, c.zAt(endSec));
    const auto quiet = startSec <= c.now() ? 1.0f : 0.7f;
    const auto fill = kChordInk.withAlpha(0.055f * quiet);
    board.floorRect(left, right, z0, z1, 0.02f, fill, fill, { Shape::line, 0.0f });
    for (const auto x : { left, right })
        board.line({ x, 0.03f, z0 }, { x, 0.03f, z1 }, 0.03f, kChordInk.withAlpha(0.45f * quiet));
    if (z1 < SceneLayout::kLength)
        board.line({ left, 0.04f, z1 }, { right, 0.04f, z1 }, 0.11f, kChordInk.withAlpha(0.8f * quiet));
}

void drawGate(const SceneContext& c, float z, std::pair<float, float> edges, float alpha, FlatPainter& board)
{
    const auto top = c.layout.topY();
    const auto ink = kChordInk.withAlpha(0.40f * alpha);
    for (const auto x : { edges.first, edges.second })
        board.line({ x, 0.03f, z }, { x, top, z }, 0.028f, ink);
    board.line({ edges.first, top, z }, { edges.second, top, z }, 0.028f, ink);
}

void drawBar(const Onset& onset, float z, std::pair<float, float> edges, float alpha, FlatPainter& board)
{
    const auto ink = (onset.muted ? ink::silver : onset.palmMuted ? kChordInk.lit(0.4f) : kChordInk).withAlpha(alpha);
    const Fill solid { Shape::line, 0.15f };
    for (const auto x : { edges.first, edges.second })
        board.line({ x, 0.02f, z }, { x, 0.62f, z }, 0.065f, ink, ink, solid);
    board.line({ edges.first, 0.07f, z }, { edges.second, 0.07f, z }, 0.10f, ink, ink, solid);
}
} // namespace

void drawChords(const SceneContext& c, FlatPainter& board)
{
    constexpr double kLongestHoldSec = 20.0;
    const auto& onsets = c.track.onsets;
    const auto end = firstAtOrAfter(onsets, c.horizonSec());

    for (const auto& span : c.track.arpeggios)
        if (span.endSec > c.now() && span.startSec < c.horizonSec())
        {
            const auto hand = c.track.handAt(span.startSec + 0.01);
            const auto edges = c.laneEdges(hand.fret, hand.width);
            drawHoldStrip(c, span.startSec, span.endSec, edges, board);
            if (span.startSec > c.now())
                drawGate(c, c.zAt(span.startSec), edges, nearness(span.startSec - c.now()), board);
        }

    for (auto onset = firstAtOrAfter(onsets, c.now() - kLongestHoldSec); onset != end; ++onset)
        if (onset->chord && !onset->muted)
            drawHoldStrip(c, onset->timeSec, onset->holdEndSec, c.chordEdges(*onset), board);

    for (auto onset = end; onset != onsets.begin() && (--onset)->timeSec > c.now();)
        if (onset->chord)
        {
            const auto z = c.zAt(onset->timeSec);
            const auto alpha = nearness(onset->timeSec - c.now());
            if (isBar(*onset))
                drawBar(*onset, z, c.chordEdges(*onset), alpha, board);
            else
                drawGate(c, z, c.chordEdges(*onset), alpha, board);
        }
}

} // namespace toanjam::highway
