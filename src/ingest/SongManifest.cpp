#include "ingest/SongManifest.h"

#include <algorithm>
#include <map>
#include <tuple>

namespace toanjam::ingest
{

namespace
{

juce::String toJuce(const std::string& text)
{
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

// "songs/bin/generic/key_lead2.sng" -> "key_lead2"
juce::String baseName(const std::string& entryName)
{
    return toJuce(entryName).fromLastOccurrenceOf("/", false, false).upToLastOccurrenceOf(".", false, false).toLowerCase();
}

// "key_lead2" -> "key"; empty for lyrics and light shows, which have nothing to play.
juce::String songKeyOf(const juce::String& arrangement)
{
    const auto part = arrangement.fromLastOccurrenceOf("_", false, false);
    if (part.startsWith("vocals") || part.startsWith("jvocals") || part.startsWith("showlights"))
        return {};
    return arrangement.contains("_") ? arrangement.upToLastOccurrenceOf("_", false, false) : arrangement;
}

bool hasExtension(const std::string& name, const char* extension)
{
    return toJuce(name).endsWithIgnoreCase(extension);
}

juce::var parseJson(const std::vector<std::uint8_t>& bytes)
{
    return juce::JSON::parse(juce::String::createStringFromData(bytes.data(), static_cast<int>(bytes.size())));
}

// Manifests are { "Entries": { "<id>": { "Attributes": { ... } } } }.
std::vector<juce::var> readAttributes(PsarcArchive& archive, const std::string& name)
{
    std::vector<juce::var> all;
    const auto manifest = parseJson(archive.extract(name));
    if (const auto* entries = manifest["Entries"].getDynamicObject())
        for (const auto& entry : entries->getProperties())
            all.push_back(entry.value["Attributes"]);
    return all;
}

std::string text(const juce::var& attributes, const char* key)
{
    return attributes[key].toString().toStdString();
}

CdlcSongInfo describe(const std::string& key, const juce::var& attributes)
{
    return { key, text(attributes, "SongName"), text(attributes, "ArtistName"), text(attributes, "AlbumName") };
}

const std::string* findJson(const PsarcArchive& archive, const juce::String& arrangement)
{
    for (const auto& name : archive.names())
        if (hasExtension(name, ".json") && baseName(name) == arrangement)
            return &name;
    return nullptr;
}

TrackRole roleOf(const juce::var& attributes, const juce::String& arrangement)
{
    const auto& paths = attributes["ArrangementProperties"];
    if (paths["pathBass"])
        return TrackRole::bass;
    if (paths["pathLead"])
        return TrackRole::lead;
    if (paths["pathRhythm"])
        return TrackRole::rhythm;

    const auto part = arrangement.fromLastOccurrenceOf("_", false, false);
    if (part.startsWith("bass"))
        return TrackRole::bass;
    if (part.startsWith("rhythm"))
        return TrackRole::rhythm;
    return part.startsWith("lead") || part.startsWith("combo") ? TrackRole::lead : TrackRole::other;
}

// The General MIDI program closest to the sound the arrangement starts with.
int programFor(const juce::var& attributes, TrackRole role)
{
    juce::String sound;
    if (const auto* tones = attributes["Tones"].getArray())
        for (const auto& tone : *tones)
            if (sound.isEmpty() || tone["Name"] == attributes["Tone_Base"])
                sound = juce::JSON::toString(tone["ToneDescriptors"]);

    constexpr int kFingeredBass = 33, kPickedBass = 34;
    if (role == TrackRole::bass || sound.contains("BASS"))
        return attributes["ArrangementProperties"]["bassPick"] ? kPickedBass : kFingeredBass;
    if (sound.contains("ACOUSTIC"))
        return 25;
    if (sound.contains("DISTORTION") || sound.contains("FUZZ"))
        return 30;
    if (sound.contains("OVERDRIVE") || sound.contains("LEAD"))
        return 29;
    return 27;
}

struct Candidate
{
    ArrangementInfo info;
    int rank = 0; // main arrangement of its kind, alternate, bonus
};

Candidate describeArrangement(const std::string& sngName, const juce::var& attributes)
{
    const auto arrangement = baseName(sngName);
    const auto& properties = attributes["ArrangementProperties"];

    Candidate candidate;
    candidate.info.sngName = sngName;
    candidate.info.role = roleOf(attributes, arrangement);
    candidate.info.midiProgram = programFor(attributes, candidate.info.role);
    candidate.info.pitchShift = juce::roundToInt(static_cast<double>(attributes["CentOffset"]) / 100.0);
    candidate.info.trackName = text(attributes, "ArrangementName");
    if (candidate.info.trackName.empty())
    {
        const auto part = arrangement.fromLastOccurrenceOf("_", false, false);
        candidate.info.trackName = (part.substring(0, 1).toUpperCase() + part.substring(1)).toStdString();
    }

    if (properties["bonusArr"])
    {
        candidate.rank = 2;
        candidate.info.trackName += " (bonus)";
    }
    else if (properties.hasProperty("represent") && !properties["represent"])
    {
        candidate.rank = 1;
        candidate.info.trackName += " (alternate)";
    }
    return candidate;
}

} // namespace

std::vector<CdlcSongInfo> listSongs(PsarcArchive& archive)
{
    std::vector<std::pair<juce::String, juce::String>> playable; // song key, its first arrangement
    for (const auto& name : archive.names())
    {
        const auto arrangement = baseName(name);
        const auto key = hasExtension(name, ".sng") ? songKeyOf(arrangement) : juce::String();
        const auto known = std::any_of(playable.begin(), playable.end(), [&](const auto& s) { return s.first == key; });
        if (key.isNotEmpty() && !known)
            playable.emplace_back(key, arrangement);
    }

    std::map<juce::String, juce::var> indexed;
    for (const auto& name : archive.names())
        if (hasExtension(name, ".hsan"))
            for (const auto& attributes : readAttributes(archive, name))
                if (attributes["SongName"].toString().isNotEmpty())
                    indexed.emplace(songKeyOf(attributes["ManifestUrn"].toString()
                                                  .fromLastOccurrenceOf(":", false, false).toLowerCase()),
                                    attributes);

    std::vector<CdlcSongInfo> songs;
    for (const auto& [key, arrangement] : playable)
    {
        juce::var attributes;
        if (const auto found = indexed.find(key); found != indexed.end())
            attributes = found->second;
        else if (const auto* json = findJson(archive, arrangement))
            if (const auto entries = readAttributes(archive, *json); !entries.empty())
                attributes = entries.front();
        songs.push_back(describe(key.toStdString(), attributes));
    }
    return songs;
}

SongManifest readSongManifest(PsarcArchive& archive, const CdlcSongInfo& song)
{
    SongManifest manifest;
    manifest.info = song;

    std::vector<Candidate> candidates;
    for (const auto& name : archive.names())
    {
        if (!hasExtension(name, ".sng") || songKeyOf(baseName(name)) != toJuce(song.key))
            continue;

        juce::var attributes;
        if (const auto* json = findJson(archive, baseName(name)))
            if (const auto entries = readAttributes(archive, *json); !entries.empty())
                attributes = entries.front();
        if (manifest.soundBank.empty())
            manifest.soundBank = text(attributes, "SongBank");
        candidates.push_back(describeArrangement(name, attributes));
    }

    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b)
    {
        return std::tie(a.info.role, a.rank) < std::tie(b.info.role, b.rank);
    });
    for (auto& candidate : candidates)
        manifest.arrangements.push_back(std::move(candidate.info));

    // Names must tell tracks apart: number the repeats.
    std::map<std::string, int> uses;
    for (auto& arrangement : manifest.arrangements)
        if (const auto count = ++uses[arrangement.trackName]; count > 1)
            arrangement.trackName += " " + std::to_string(count);
    return manifest;
}

} // namespace toanjam::ingest
