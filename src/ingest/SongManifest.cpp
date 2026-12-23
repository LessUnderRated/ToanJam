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

// Some charting tools leave a comma after the last item of a list, which JSON does not allow.
std::string withoutTrailingCommas(const std::vector<std::uint8_t>& bytes)
{
    std::string result;
    result.reserve(bytes.size());
    auto quoted = false, escaped = false;
    for (const auto byte : bytes)
    {
        const auto c = static_cast<char>(byte);
        if (!quoted && (c == '}' || c == ']'))
            if (const auto last = result.find_last_not_of(" \t\r\n"); last != std::string::npos && result[last] == ',')
                result.erase(last, 1);
        if (c == '"' && !escaped)
            quoted = !quoted;
        escaped = quoted && c == '\\' && !escaped;
        result += c;
    }
    return result;
}

juce::var parseJson(const std::vector<std::uint8_t>& bytes)
{
    const auto json = withoutTrailingCommas(bytes);
    return juce::JSON::parse(juce::String::createStringFromData(json.data(), static_cast<int>(json.size())));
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

// Like "$[35715]BASS" and "$[35722]DISTORTION".
juce::String descriptorsOf(const juce::var& tone)
{
    return juce::JSON::toString(tone["ToneDescriptors"]);
}

bool hasOnlyBassTones(const juce::var& attributes)
{
    const auto* tones = attributes["Tones"].getArray();
    return tones != nullptr && !tones->isEmpty()
        && std::all_of(tones->begin(), tones->end(), [](const juce::var& tone) { return descriptorsOf(tone).contains("BASS"); });
}

TrackRole roleOf(const juce::var& attributes, const juce::String& arrangement)
{
    // Bonus bass parts are sometimes filed under a guitar path, but they still sound like one.
    const auto& paths = attributes["ArrangementProperties"];
    if (paths["pathBass"] || hasOnlyBassTones(attributes))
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

// The General MIDI program closest to a named tone, or -1 when there is no such tone.
int programFor(const juce::var& attributes, const juce::String& toneName, TrackRole role)
{
    constexpr int kFingeredBass = 33, kPickedBass = 34;
    if (role == TrackRole::bass)
        return attributes["ArrangementProperties"]["bassPick"] ? kPickedBass : kFingeredBass;

    const juce::var* found = nullptr;
    if (const auto* tones = attributes["Tones"].getArray(); tones != nullptr && toneName.isNotEmpty())
        for (const auto& tone : *tones)
            if (tone["Name"].toString().equalsIgnoreCase(toneName))
                found = &tone;
    if (found == nullptr)
        return -1;

    const auto sound = descriptorsOf(*found);
    if (sound.contains("ACOUSTIC"))
        return 25;
    if (sound.contains("DISTORTION") || sound.contains("FUZZ"))
        return 30;
    if (sound.contains("OVERDRIVE") || sound.contains("LEAD"))
        return 29;
    return 27;
}

// The path a player picks in the game, which is also how charts are talked about.
std::string nameOf(TrackRole role, const juce::var& attributes)
{
    switch (role)
    {
        case TrackRole::lead: return "Lead";
        case TrackRole::rhythm: return "Rhythm";
        case TrackRole::bass: return "Bass";
        case TrackRole::other: break;
    }
    const auto own = text(attributes, "ArrangementName");
    return own.empty() ? "Guitar" : own;
}

// "Drop D", "Eb standard"; empty when the manifest does not say or it has no common name.
juce::String tuningName(const juce::var& attributes, TrackRole role)
{
    const auto& tuning = attributes["Tuning"];
    if (!tuning.isObject())
        return {};
    const auto offset = [&](int string) -> int { return tuning[juce::Identifier("string" + juce::String(string))]; };
    const auto strings = role == TrackRole::bass ? 4 : 6;
    for (int string = 2; string < strings; ++string)
        if (offset(string) != offset(1))
            return "other tuning";

    static const std::map<int, const char*> standard { { 1, "F" }, { 0, "E" }, { -1, "Eb" }, { -2, "D" }, { -3, "C#" }, { -4, "C" }, { -5, "B" } };
    static const std::map<int, const char*> dropped { { 1, "Eb" }, { 0, "D" }, { -1, "Db" }, { -2, "C" }, { -3, "B" }, { -4, "Bb" }, { -5, "A" } };
    if (const auto name = standard.find(offset(1)); name != standard.end() && offset(0) == offset(1))
        return juce::String(name->second) + " standard";
    if (const auto name = dropped.find(offset(1)); name != dropped.end() && offset(0) == offset(1) - 2)
        return "Drop " + juce::String(name->second);
    return "other tuning";
}

struct Candidate
{
    ArrangementInfo info;
    int rank = 0; // main arrangement of its kind, alternate, bonus
    juce::String tuning;
};

Candidate describeArrangement(const std::string& sngName, const juce::var& attributes)
{
    const auto arrangement = baseName(sngName);
    const auto& properties = attributes["ArrangementProperties"];

    Candidate candidate;
    candidate.info.sngName = sngName;
    candidate.info.role = roleOf(attributes, arrangement);
    if (const auto program = programFor(attributes, attributes["Tone_Base"].toString(), candidate.info.role); program >= 0)
        candidate.info.midiProgram = program;
    static constexpr const char* slots[] { "Tone_A", "Tone_B", "Tone_C", "Tone_D" };
    for (std::size_t slot = 0; slot < 4; ++slot)
        candidate.info.tonePrograms[slot] = programFor(attributes, attributes[slots[slot]].toString(), candidate.info.role);
    candidate.info.pitchShift = juce::roundToInt(static_cast<double>(attributes["CentOffset"]) / 100.0);
    // A bass part filed under a guitar path reaches its pitch by tuning a guitar far down.
    candidate.info.tunedAsBass = candidate.info.role == TrackRole::bass && !properties["pathLead"] && !properties["pathRhythm"];
    candidate.info.trackName = nameOf(candidate.info.role, attributes);
    candidate.tuning = tuningName(attributes, candidate.info.role);

    if (properties["bonusArr"])
        candidate.rank = 2;
    else if (properties.hasProperty("represent") && !properties["represent"])
        candidate.rank = 1;
    return candidate;
}

// Says how each extra part differs from the main one: "Lead (alternate, Drop D)".
void nameVariants(std::vector<Candidate>& sorted)
{
    const Candidate* main = nullptr;
    for (auto& candidate : sorted)
    {
        if (main == nullptr || main->info.role != candidate.info.role)
            main = &candidate;
        juce::StringArray notes;
        if (candidate.rank > 0)
            notes.add(candidate.rank == 2 ? "bonus" : "alternate");
        if (candidate.tuning != main->tuning)
            notes.add(candidate.tuning);
        notes.removeEmptyStrings();
        if (!notes.isEmpty())
            candidate.info.trackName += " (" + notes.joinIntoString(", ").toStdString() + ")";
    }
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
    nameVariants(candidates);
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
