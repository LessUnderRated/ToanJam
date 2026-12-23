#include "fx/PresetMap.h"

#include <algorithm>

#include "fx/FxSession.h"
#include "fx/dsp/FxPath.h"

namespace toanjam
{

void PresetMap::set(const Entry& entry)
{
    const auto place = std::find_if(entries.begin(), entries.end(), [&](const Entry& e) { return e.samePlace(entry); });
    if (entry.preset.isEmpty())
    {
        if (place != entries.end())
            entries.erase(place);
    }
    else if (place != entries.end())
    {
        *place = entry;
    }
    else
    {
        entries.push_back(entry);
    }
}

bool PresetMap::renamePreset(const juce::String& name, const juce::String& newName)
{
    auto found = false;
    for (auto& entry : entries)
        if (entry.preset.equalsIgnoreCase(name))
        {
            entry.preset = newName;
            found = true;
        }
    return found;
}

juce::var PresetMap::toVar() const
{
    juce::Array<juce::var> list;
    for (const auto& entry : entries)
    {
        auto object = std::make_unique<juce::DynamicObject>();
        if (entry.measureIndex >= 0)
        {
            object->setProperty("measure", entry.measureIndex + 1);
        }
        else
        {
            object->setProperty("section", entry.section);
            if (entry.occurrence > 0)
                object->setProperty("occurrence", entry.occurrence);
        }
        object->setProperty("preset", entry.preset);
        list.add(object.release());
    }
    return list;
}

PresetMap PresetMap::fromVar(const juce::var& value)
{
    PresetMap map;
    if (const auto* list = value.getArray())
        for (const auto& item : *list)
        {
            Entry entry;
            entry.measureIndex = juce::jmax(0, static_cast<int>(item["measure"])) - 1;
            entry.section = item["section"].toString();
            entry.occurrence = juce::jmax(0, static_cast<int>(item["occurrence"]));
            entry.preset = item["preset"].toString();
            if (entry.measureIndex >= 0 || entry.section.isNotEmpty())
                map.set(entry);
        }
    return map;
}

std::vector<PresetCue> cuesFor(const PresetMap& map, const Song& song, const std::vector<PlayedMeasure>& timeline)
{
    struct Candidate
    {
        PresetCue cue;
        int weight;
    };
    std::vector<Candidate> candidates;
    for (const auto& entry : map.entries)
    {
        if (entry.measureIndex >= 0)
        {
            for (const auto& played : timeline)
                if (played.measureIndex == entry.measureIndex)
                    candidates.push_back({ { played.startSec, entry.preset }, 2 });
            continue;
        }
        auto count = 0;
        for (const auto& section : song.sections)
            if (entry.section == juce::String::fromUTF8(section.name.c_str()))
                if (++count == entry.occurrence || entry.occurrence == 0)
                    candidates.push_back({ { section.startSec, entry.preset }, entry.occurrence > 0 ? 1 : 0 });
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.cue.timeSec < b.cue.timeSec; });

    // Sections and measures of an imported song can miss each other by a hair.
    constexpr auto same = 0.02;
    std::vector<PresetCue> cues;
    auto weight = 0;
    for (const auto& [cue, itsWeight] : candidates)
    {
        if (cues.empty() || cue.timeSec > cues.back().timeSec + same)
            cues.push_back(cue);
        else if (itsWeight >= weight)
            cues.back().preset = cue.preset;
        else
            continue;
        weight = itsWeight;
    }
    return cues;
}

// ---------------------------------------------------------------- PresetSwitcher

namespace
{
constexpr double kLeadSec = fx::FxPath::kWarmSec + fx::FxPath::kFadeSec;
}

PresetSwitcher::PresetSwitcher(FxSession& session) : session_(session)
{
    session_.onRenamed = [this](const juce::String& name, const juce::String& newName)
    {
        if (map_.renamePreset(name, newName))
        {
            layOut();
            if (onMapEdited)
                onMapEdited();
        }
    };
}

PresetSwitcher::~PresetSwitcher() { session_.onRenamed = nullptr; }

void PresetSwitcher::setSong(std::shared_ptr<const Song> song, std::vector<PlayedMeasure> timeline)
{
    song_ = std::move(song);
    timeline_ = std::move(timeline);
    layOut();
}

void PresetSwitcher::setMap(PresetMap map)
{
    map_ = std::move(map);
    layOut();
}

void PresetSwitcher::edit(const PresetMap::Entry& entry)
{
    const auto before = map_;
    map_.set(entry);
    if (map_ == before)
        return;
    layOut();
    if (onMapEdited)
        onMapEdited();
}

void PresetSwitcher::layOut()
{
    auto cues = song_ != nullptr ? cuesFor(map_, *song_, timeline_) : std::vector<PresetCue>();
    if (cues == cues_)
        return;
    // An edit elsewhere in the song leaves the sound alone; only what plays now matters.
    if (active_ >= 0)
    {
        const auto found = std::find(cues.begin(), cues.end(), cues_[static_cast<std::size_t>(active_)]);
        active_ = found != cues.end() ? static_cast<int>(found - cues.begin()) : kUnknown;
    }
    cues_ = std::move(cues);
    if (cues_.empty())
        active_ = kBeforeFirst;
}

int PresetSwitcher::cueAt(double timeSec) const
{
    return static_cast<int>(std::upper_bound(cues_.begin(), cues_.end(), timeSec + 1.0e-6,
                                             [](double time, const PresetCue& cue) { return time < cue.timeSec; }) - cues_.begin()) - 1;
}

void PresetSwitcher::update(double positionSec, double rate, bool playing, const LoopRegion& loop)
{
    if (cues_.empty())
        return;
    auto at = positionSec;
    if (playing)
    {
        at += kLeadSec * rate;
        if (loop.isActive() && positionSec < loop.endSec && at >= loop.endSec)
            at = loop.startSec + (at - loop.endSec);
    }

    const auto cue = cueAt(at);
    if (cue == active_)
        return;
    if (active_ == kBeforeFirst)
        before_ = session_.presetName();
    active_ = cue;
    session_.load(cue >= 0 ? cues_[static_cast<std::size_t>(cue)].preset : before_);
}

void PresetSwitcher::update(const TransportEngine& transport)
{
    const auto position = transport.getPositionSec(), rate = transport.getPlaybackRate();
    if (song_ != nullptr)
        session_.chain()->setTempo(song_->bpmAt(position) * rate);
    update(position, rate, transport.isPlaying(), transport.getLoopRegion());
}

} // namespace toanjam
