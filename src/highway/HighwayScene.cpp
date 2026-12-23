#include "highway/HighwayScene.h"

#include "highway/SceneParts.h"

namespace toanjam::highway
{

std::vector<Onset>::const_iterator SceneContext::nextOnset() const
{
    return std::upper_bound(track.onsets.begin(), track.onsets.end(), now(),
                            [](double t, const Onset& onset) { return t < onset.timeSec; });
}

std::pair<float, float> SceneContext::laneEdges(int fret, int width) const
{
    const auto a = layout.wireX(static_cast<float>(fret - 1));
    const auto b = layout.wireX(static_cast<float>(std::min(layout.fretCount(), fret + width - 1)));
    return { std::min(a, b), std::max(a, b) };
}

std::pair<float, float> SceneContext::laneAt(double timeSec) const
{
    const auto& hand = track.hand;
    const auto position = std::upper_bound(hand.begin(), hand.end(), timeSec,
                                           [](double t, const HandPosition& h) { return t < h.endSec; });
    if (position == hand.end())
        return laneEdges(1, layout.fretCount());
    const auto [left, right] = laneEdges(position->fret, position->width);
    const auto next = position + 1;
    if (next == hand.end() || timeSec < position->endSec - kGlideSec)
        return { left, right };
    const auto t = smoothstep(0.0f, 1.0f, 1.0f - static_cast<float>((position->endSec - timeSec) / kGlideSec));
    const auto [nextLeft, nextRight] = laneEdges(next->fret, next->width);
    return { lerp(left, nextLeft, t), lerp(right, nextRight, t) };
}

std::pair<float, float> SceneContext::chordEdges(const Onset& onset) const
{
    auto [left, right] = laneEdges(onset.laneFret, onset.laneWidth);
    for (int i = 0; i < onset.noteCount; ++i)
        if (const auto& note = noteOf(onset, i); note.fret > 0)
        {
            const auto [a, b] = laneEdges(note.fret, 1);
            left = std::min(left, a);
            right = std::max(right, b);
        }
    return { left, right };
}

float SceneContext::pushPerSemitone(int stringIndex) const
{
    const auto towardsThick = settings.lowStringAtBottom ? -1.0f : 1.0f;
    return SceneLayout::kStringSpacing * 0.7f * (stringIndex >= track.firstPushed ? towardsThick : -towardsThick);
}

Vec3 SceneContext::soundingPoint(const PreparedNote& note, double timeSec) const
{
    const auto y = noteY(note);
    if (note.fret == 0)
    {
        const auto& onset = onsetOf(note);
        const auto [left, right] = laneEdges(onset.laneFret, onset.laneWidth);
        return { (left + right) * 0.5f, y, 0.0f };
    }
    Vec3 point { layout.fretX(track.fretAt(note, timeSec)),
                 y + std::clamp(track.bendAt(note, timeSec), -4.0f, 4.0f) * pushPerSemitone(note.stringIndex), 0.0f };
    if (note.has(Technique::vibrato))
    {
        const auto age = static_cast<float>(timeSec - note.startSec);
        const auto wobble = std::sin(age * 34.0f) * saturate(age / 0.15f);
        point.x += wobble * 0.10f;
        point.y += wobble * 0.07f;
    }
    return point;
}

Vec3 SceneContext::comingPoint(const PreparedNote& note, double timeSec) const
{
    auto point = soundingPoint(note, timeSec);
    point.z = zAt(timeSec);
    point.y *= layout.climbAt(point.z);
    return point;
}

float ScreenBox::gapTo(const ScreenBox& other) const
{
    const auto x = std::max({ 0.0f, other.left - right, left - other.right });
    const auto y = std::max({ 0.0f, other.bottom - top, bottom - other.top });
    return std::max(x, y);
}

ScreenBox screenBoxOf(const SceneContext& c, std::initializer_list<Vec3> points)
{
    const auto aspect = static_cast<float>(c.frame.width) / static_cast<float>(c.frame.height);
    ScreenBox box { 1.0e9f, 1.0e9f, -1.0e9f, -1.0e9f };
    for (const auto point : points)
    {
        const auto p = c.camera.project(point);
        box = { std::min(box.left, p.x * aspect), std::min(box.bottom, p.y), std::max(box.right, p.x * aspect), std::max(box.top, p.y) };
    }
    return box;
}

ScreenBox screenBoxOf(const SceneContext& c, Vec3 origin, Vec3 up, float width, float height, Align align)
{
    const auto a = origin - kRight * (width * (align == Align::left ? 0.0f : align == Align::centre ? 0.5f : 1.0f));
    const auto b = a + kRight * width;
    return screenBoxOf(c, { a, b, a + up * height, b + up * height });
}

void HighwayScene::build(const PreparedSong& song, const HighwaySettings& settings, const FrameState& frame)
{
    const SceneLayout layout(song.track.stringCount, song.track.fretCount, settings);
    style_ = &styleOf(settings.look);
    backdrop_ = settings.backdrop;
    camera_ = Camera(frame.view, poseFor(settings), static_cast<float>(frame.width) / static_cast<float>(frame.height),
                     static_cast<float>(frame.height));
    const SceneContext context { song, song.track, settings, *style_, frame, layout, camera_ };

    FlatPainter board(board_, camera_, atlas_);
    FlatPainter strings(strings_, camera_, atlas_);
    FlatPainter numbers(numbers_, camera_, atlas_);
    FlatPainter overlay(overlay_, camera_, atlas_);
    for (auto* painter : { &board, &strings, &numbers, &overlay })
        painter->clear();
    tiles_.clear();

    const auto tiles = collectTiles(context);
    drawFloor(context, board);
    drawRails(context, board);
    if (settings.ghostNotes && song.ghost)
        drawGhostNotes(context, *song.ghost, board);
    drawChords(context, board);
    drawFootprints(context, tiles, board);
    drawTrails(context, board);
    drawFretboard(context, board);
    drawHits(context, board);
    drawSigns(context, tiles, atlas_, board);
    drawTiles(context, tiles, tiles_);
    drawStrings(context, strings);
    drawNumbers(context, placeNumbers(context, tiles, atlas_), numbers);
    drawFretRow(context, numbers);
    drawOverlay(context, overlay);
}

} // namespace toanjam::highway
