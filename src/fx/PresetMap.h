#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "score/Score.h"

namespace toanjam
{

class FxSession;

// Which preset plays from which place of a song: from a measure of the score, or from a named
// section, either every one with that name or only the first, second and so on. A preset stays
// until the next place that has one. Plain data, to be stored with the project.
struct PresetMap
{
    struct Entry
    {
        int measureIndex = -1; // into Score::measures; -1 when bound to a section
        juce::String section;
        int occurrence = 0;    // 0 = every section with that name, 1 = the first, ...
        juce::String preset;

        bool samePlace(const Entry& other) const
        {
            return measureIndex == other.measureIndex && section == other.section && occurrence == other.occurrence;
        }
        bool operator==(const Entry&) const = default;
    };

    std::vector<Entry> entries;

    void set(const Entry& entry);        // replaces what was at the same place; no preset name removes it
    bool renamePreset(const juce::String& name, const juce::String& newName); // true if it was in use

    juce::var toVar() const;
    static PresetMap fromVar(const juce::var& value);
    bool operator==(const PresetMap&) const = default;
};

// A moment at which a preset takes over.
struct PresetCue
{
    double timeSec = 0.0;
    juce::String preset;

    bool operator==(const PresetCue&) const = default;
};

// The map laid out in time, through repeats, sorted. Where a section and a measure meet, the
// measure decides, and one particular section decides over all of that name.
std::vector<PresetCue> cuesFor(const PresetMap& map, const Song& song, const std::vector<PlayedMeasure>& timeline);

// Loads presets into a session as the playhead comes to them. It acts only when the playhead
// enters the reach of another cue, so a preset picked or edited by hand stays until then. The
// session has to outlive it.
class PresetSwitcher
{
public:
    explicit PresetSwitcher(FxSession& session);
    ~PresetSwitcher();

    void setSong(std::shared_ptr<const Song> song, std::vector<PlayedMeasure> timeline); // also after every edit
    void setMap(PresetMap map); // from the project that is being opened
    const PresetMap& map() const { return map_; }

    // A change by the player, which the project has to save.
    void edit(const PresetMap::Entry& entry);
    std::function<void()> onMapEdited;

    // Call for every frame, whether the panel shows or not. Also keeps synced echoes at the
    // song's tempo.
    void update(const TransportEngine& transport);
    // While playing it looks a moment ahead, also round the end of a loop, so the new sound is
    // there on the first beat.
    void update(double positionSec, double rate, bool playing, const LoopRegion& loop);

    const std::vector<PresetCue>& cues() const { return cues_; }
    const std::shared_ptr<const Song>& song() const { return song_; }

private:
    static constexpr int kBeforeFirst = -1;
    static constexpr int kUnknown = -2; // the cue that was playing has gone

    void layOut();
    int cueAt(double timeSec) const;

    FxSession& session_;
    PresetMap map_;
    std::shared_ptr<const Song> song_;
    std::vector<PlayedMeasure> timeline_;
    std::vector<PresetCue> cues_;
    int active_ = kBeforeFirst; // index into cues_
    juce::String before_;       // what was playing before the first cue took over
};

} // namespace toanjam
