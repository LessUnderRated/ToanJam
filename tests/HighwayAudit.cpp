#include "HighwayAudit.h"

#include "highway/SceneParts.h"

namespace toanjam
{

using namespace highway;

namespace
{
template <typename Visit>
void atMoment(const PreparedSong& song, const HighwaySettings& settings, int width, int height, double timeSec, Visit&& visit)
{
    const SceneLayout layout(song.track.stringCount, song.track.fretCount, settings);
    const auto aspect = static_cast<float>(width) / static_cast<float>(height);
    FrameState frame;
    frame.playheadSec = timeSec;
    frame.width = width;
    frame.height = height;
    frame.view = viewAt(song.track, layout, settings, timeSec, aspect);
    const Camera camera(frame.view, poseFor(settings), aspect, static_cast<float>(height));
    visit(SceneContext { song, song.track, settings, styleOf(settings.look), frame, layout, camera });
}

bool overlap(const ScreenBox& a, const ScreenBox& b)
{
    return a.left < b.right && a.right > b.left && a.bottom < b.top && a.top > b.bottom;
}

void checkMoment(const SceneContext& context, TextAtlas& atlas, HighwayAudit& audit)
{
    const auto tiles = collectTiles(context);
    const auto texts = placeNumbers(context, tiles, atlas);
    ++audit.moments;

    std::map<const PreparedNote*, float> shown;
    for (const auto& text : texts)
    {
        if (!text.symbol)
        {
            ++audit.numbers;
            shown[text.tile->note] = text.alpha;
        }
        auto touched = text.screen.bottom < fretRowTop(context);
        for (const auto& tile : tiles)
            touched = touched || (tile.note != text.tile->note && tile.note->onset <= text.tile->note->onset
                                  && overlap(text.screen, tile.screen));
        audit.touched += touched ? 1 : 0;
    }

    const auto nextOnset = tiles.empty() ? -1 : tiles.front().note->onset;
    for (const auto& tile : tiles)
    {
        const auto& note = *tile.note;
        const auto until = note.startSec - context.now();
        if (until > 2.0 || (note.fret == 0 && !note.has(Technique::mute)))
            continue;
        const auto entry = shown.find(&note);
        const auto alpha = entry != shown.end() ? entry->second : 0.0f;
        ++audit.notesSoon;
        audit.notesSoonShown += alpha >= 0.5f ? 1 : 0;
        if (note.onset == nextOnset && until < 1.0)
            audit.nextHidden += alpha < 1.0f ? 1 : 0;
    }
    for (const auto& text : texts)
        if (!text.symbol && text.tile->note->onset == nextOnset)
            audit.smallestNextPx = std::min(audit.smallestNextPx, (text.screen.top - text.screen.bottom) * 0.5f
                                                                      * static_cast<float>(context.frame.height));
}
} // namespace

void HighwayAudit::add(const HighwayAudit& other)
{
    moments += other.moments;
    numbers += other.numbers;
    touched += other.touched;
    nextHidden += other.nextHidden;
    notesSoon += other.notesSoon;
    notesSoonShown += other.notesSoonShown;
    smallestNextPx = std::min(smallestNextPx, other.smallestNextPx);
}

HighwayAudit auditHighway(const PreparedSong& song, const HighwaySettings& settings, int width, int height, double fromSec,
                          double toSec, double stepSec)
{
    HighwayAudit audit;
    TextAtlas atlas;
    for (auto time = fromSec; time < toSec; time += stepSec)
        atMoment(song, settings, width, height, time, [&](const SceneContext& context) { checkMoment(context, atlas, audit); });
    return audit;
}

std::vector<juce::Rectangle<int>> numberAreas(const PreparedSong& song, const HighwaySettings& settings, int width, int height,
                                              double timeSec)
{
    std::vector<juce::Rectangle<int>> areas;
    TextAtlas atlas;
    atMoment(song, settings, width, height, timeSec, [&](const SceneContext& context)
    {
        const auto tiles = collectTiles(context);
        const auto half = static_cast<float>(height) * 0.5f;
        const auto middle = static_cast<float>(width) * 0.5f;
        for (const auto& text : placeNumbers(context, tiles, atlas))
            if (!text.symbol && text.alpha >= 1.0f)
                areas.push_back(juce::Rectangle<float>::leftTopRightBottom(middle + text.screen.left * half, half - text.screen.top * half,
                                                                           middle + text.screen.right * half,
                                                                           half - text.screen.bottom * half)
                                    .toNearestInt());
    });
    return areas;
}

float bendPush(const PreparedSong& song, const HighwaySettings& settings, int stringIndex)
{
    auto push = 0.0f;
    atMoment(song, settings, 1280, 500, 0.0, [&](const SceneContext& context) { push = context.pushPerSemitone(stringIndex); });
    return push;
}

double densestMoment(const PreparedTrack& track, double lengthSec)
{
    std::size_t most = 0;
    auto best = 0.0;
    std::size_t end = 0;
    for (std::size_t i = 0; i < track.notes.size(); ++i)
    {
        while (end < track.notes.size() && track.notes[end].startSec < track.notes[i].startSec + lengthSec)
            ++end;
        if (end - i > most)
        {
            most = end - i;
            best = track.notes[i].startSec;
        }
    }
    return best;
}

} // namespace toanjam
