#include "highway/HighwayScene.h"

#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr float kBlockHalfHeight = 0.145f;
constexpr float kFrameHalfHeight = 0.185f;
constexpr float kOpenHalfHeight = 0.07f;
constexpr float kHalfDepth = 0.16f;
constexpr float kNoteWidth = 0.82f; // of the fret cell
constexpr float kVibratoRate = 34.0f; // radians per second
} // namespace

std::pair<float, float> SceneContext::laneEdges(int fret, int width) const
{
    const auto a = layout.wireX(static_cast<float>(fret - 1));
    const auto b = layout.wireX(static_cast<float>(std::min(layout.fretCount(), fret + width - 1)));
    return { std::min(a, b), std::max(a, b) };
}

std::pair<float, float> SceneContext::laneAt(double timeSec) const
{
    const auto& hand = track.hand;
    auto position = std::upper_bound(hand.begin(), hand.end(), timeSec,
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

float SceneContext::pushPerSemitone(int stringIndex) const
{
    const auto towardsThick = settings.lowStringAtBottom ? -1.0f : 1.0f;
    return layout.stringSpacing() * 0.8f * (stringIndex >= track.firstPushed ? towardsThick : -towardsThick);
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
        const auto wobble = std::sin(age * kVibratoRate) * saturate(age / 0.15f);
        point.x += wobble * 0.10f;
        point.y += wobble * 0.06f;
    }
    return point;
}

NoteBox SceneContext::boxOf(const PreparedNote& note) const
{
    NoteBox box;
    box.centre = soundingPoint(note, std::clamp(now(), note.startSec, note.endSec));
    box.centre.z = std::max(0.0f, zAt(note.startSec));
    // Faster notes than fit are made thinner, so that they stay apart.
    box.halfDepth = std::min(kHalfDepth, layout.timeZ(note.roomSec) * 0.22f);
    if (note.fret == 0)
    {
        const auto [left, right] = laneEdges(onsetOf(note).laneFret, onsetOf(note).laneWidth);
        box.halfWidth = (right - left) * 0.5f;
        box.halfHeight = kOpenHalfHeight;
        return box;
    }

    auto scale = 1.0f;
    if (note.continues || note.has(Technique::ghostNote))
        scale = 0.75f;
    else if (note.has(Technique::hammerOn) || note.has(Technique::pullOff) || note.has(Technique::legato))
        scale = 0.88f;
    box.halfWidth = layout.cellWidth(note.fret) * kNoteWidth * 0.5f * scale;
    box.halfHeight = (style.openFrames ? kFrameHalfHeight : kBlockHalfHeight) * scale;
    return box;
}

double SceneContext::glowEndSec(const PreparedNote& note) const
{
    if (note.has(Technique::mute) || note.has(Technique::palmMute))
        return note.startSec;
    return onsetOf(note).chord ? std::min(note.endSec, note.startSec + 0.15) : note.endSec;
}

float SceneContext::presence(const PreparedNote& note) const
{
    if (now() < note.startSec)
        return nearness(note.startSec - now());
    return saturate(1.0f - static_cast<float>((now() - glowEndSec(note)) / kPassSec));
}

void HighwayScene::build(const PreparedSong& song, const HighwaySettings& settings, const FrameState& frame)
{
    const SceneLayout layout(song.track.stringCount, song.track.fretCount, settings);
    style_ = &styleOf(settings.look);
    camera_ = Camera(frame.view, style_->pose, static_cast<float>(frame.width) / static_cast<float>(frame.height),
                     static_cast<float>(frame.height));
    const SceneContext context { song, song.track, settings, *style_, frame, layout, camera_ };

    FlatPainter floor(floor_, camera_, atlas_);
    FlatPainter world(world_, camera_, atlas_);
    FlatPainter labels(labels_, camera_, atlas_);
    FlatPainter overlay(overlay_, camera_, atlas_);
    for (auto* painter : { &floor, &world, &labels, &overlay })
        painter->clear();
    solids_.clear();

    drawFloor(context, floor);
    drawRails(context, world);
    if (settings.ghostNotes && song.ghost)
        drawGhostNotes(context, *song.ghost, solids_);
    drawNotes(context, solids_, world);
    drawFretboard(context, solids_, world);
    drawHits(context, world);
    drawLabels(placeLabels(context, atlas_), labels);
    drawFretRow(context, labels);
    drawOverlay(context, overlay);
}

} // namespace toanjam::highway
