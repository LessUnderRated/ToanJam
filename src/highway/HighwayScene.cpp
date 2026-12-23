#include "highway/HighwayScene.h"

#include "highway/SceneParts.h"

namespace toanjam::highway
{

Vec3 SceneContext::bendShift(float semitones) const
{
    const auto size = std::clamp(semitones, -4.0f, 4.0f);
    return { size * 0.21f * layout.towardsBridge(), size * 0.07f, 0.0f };
}

std::pair<float, float> SceneContext::laneEdges(int fret, int width) const
{
    const auto a = layout.wireX(static_cast<float>(fret - 1));
    const auto b = layout.wireX(static_cast<float>(std::min(layout.fretCount(), fret + width - 1)));
    return { std::min(a, b), std::max(a, b) };
}

Vec3 SceneContext::soundingPoint(const PreparedNote& note, double timeSec) const
{
    const auto y = noteY(note);
    if (note.fret == 0)
    {
        const auto& onset = track.onsets[static_cast<std::size_t>(note.onset)];
        const auto [left, right] = laneEdges(onset.laneFret, onset.laneWidth);
        return { (left + right) * 0.5f, y, 0.0f };
    }
    return Vec3 { layout.fretX(track.fretAt(note, timeSec)), y, 0.0f } + bendShift(track.bendAt(note, timeSec));
}

void HighwayScene::build(const PreparedSong& song, const HighwaySettings& settings, const FrameState& frame)
{
    const SceneLayout layout(song.track.stringCount, song.track.fretCount, settings);
    camera_ = Camera(frame.view, static_cast<float>(frame.width) / static_cast<float>(frame.height),
                     static_cast<float>(frame.height));
    const SceneContext context { song, song.track, settings, frame, layout, camera_ };

    FlatPainter floor(floor_, camera_, atlas_);
    FlatPainter world(world_, camera_, atlas_);
    FlatPainter overlay(overlay_, camera_, atlas_);
    floor.clear();
    world.clear();
    overlay.clear();
    solids_.clear();

    drawFloor(context, floor);
    drawRails(context, world);
    if (settings.ghostNotes && song.ghost)
        drawGhostNotes(context, *song.ghost, solids_);
    drawNotes(context, solids_, world);
    drawFretboard(context, solids_, world);
    drawHits(context, world);
    drawOverlay(context, overlay);
}

} // namespace toanjam::highway
