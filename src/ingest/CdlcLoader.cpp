#include "ingest/CdlcLoader.h"

#include "ingest/PsarcArchive.h"
#include "ingest/SngParser.h"
#include "ingest/WemToOgg.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

#include <juce_core/juce_core.h>

namespace toanjam::ingest
{

namespace
{

constexpr const char* kDefaultPsarcName = "Front-Bottoms_Twin-Size-Mattress_v1_3_p.psarc";

std::string toLower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string fileNameOnly(const std::string& path)
{
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string stripExtension(const std::string& name)
{
    const auto dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

std::optional<std::string> findJsonForSng(const PsarcArchive& archive, const std::string& sngPath)
{
    const auto sngBase = stripExtension(fileNameOnly(sngPath));
    for (const auto& path : archive.manifest())
    {
        if (!toLower(path).ends_with(".json"))
            continue;

        if (stripExtension(fileNameOnly(path)) == sngBase)
            return path;
    }

    return std::nullopt;
}

std::optional<std::string> extractJsonString(const juce::var& root, const juce::String& key, int depth = 0)
{
    if (depth > 8)
        return std::nullopt;

    if (auto* obj = root.getDynamicObject())
    {
        if (obj->hasProperty(key))
            return obj->getProperty(key).toString().toStdString();

        static const juce::Identifier kEntries("Entries");
        static const juce::Identifier kAttributes("Attributes");
        if (obj->hasProperty(kAttributes))
            if (auto value = extractJsonString(obj->getProperty(kAttributes), key, depth + 1))
                return value;
        if (obj->hasProperty(kEntries))
            if (auto value = extractJsonString(obj->getProperty(kEntries), key, depth + 1))
                return value;

        for (const auto& prop : obj->getProperties())
        {
            if (prop.name.toString() == key)
                continue;
            if (prop.value.isArray() && prop.value.size() > 8)
                continue;
            if (auto value = extractJsonString(prop.value, key, depth + 1))
                return value;
        }
    }
    else if (root.isArray())
    {
        const auto n = juce::jmin(root.size(), 8);
        for (int i = 0; i < n; ++i)
        {
            if (auto value = extractJsonString(root[i], key, depth + 1))
                return value;
        }
    }

    return std::nullopt;
}

std::string scanJsonStringField(const std::vector<std::uint8_t>& bytes, const char* key)
{
    const auto text = juce::String::fromUTF8(reinterpret_cast<const char*>(bytes.data()),
                                             static_cast<int>(juce::jmin(bytes.size(), static_cast<std::size_t>(1 << 20))));
    const auto haystack = text.toStdString();
    const auto needle = std::string("\"") + key + "\"";
    auto pos = haystack.find(needle);
    if (pos == std::string::npos)
        return {};

    pos = haystack.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return {};

    ++pos;
    while (pos < haystack.size() && (haystack[pos] == ' ' || haystack[pos] == '\t' || haystack[pos] == '\n' || haystack[pos] == '\r'))
        ++pos;

    if (pos >= haystack.size() || haystack[pos] != '"')
        return {};

    std::size_t end = pos + 1;
    bool escape = false;
    for (; end < haystack.size(); ++end)
    {
        if (escape)
        {
            escape = false;
            continue;
        }
        if (haystack[end] == '\\')
        {
            escape = true;
            continue;
        }
        if (haystack[end] == '"')
            break;
    }

    if (end >= haystack.size())
        return {};

    const auto snippet = haystack.substr(pos, end - pos + 1);
    const auto parsed = juce::JSON::parse(snippet);
    if (parsed.isString())
        return parsed.toString().toStdString();
    return {};
}

std::string sanitizeFileStem(std::string name)
{
    for (auto& ch : name)
    {
        if (ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*'
            || static_cast<unsigned char>(ch) < 32)
            ch = ' ';
    }

    std::string out;
    out.reserve(name.size());
    bool lastSpace = false;
    for (const auto ch : name)
    {
        if (ch == ' ' || ch == '\t')
        {
            if (!lastSpace && !out.empty())
            {
                out.push_back(' ');
                lastSpace = true;
            }
            continue;
        }
        lastSpace = false;
        out.push_back(ch);
    }

    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();

    if (out.size() > 160)
        out.resize(160);

    return out;
}

std::string readManifestAttribute(const std::vector<std::uint8_t>& jsonBytes, const juce::String& key)
{
    const auto text = juce::String::fromUTF8(reinterpret_cast<const char*>(jsonBytes.data()),
                                             static_cast<int>(jsonBytes.size()));
    const auto parsed = juce::JSON::parse(text);
    if (parsed.isVoid())
        return {};

    if (auto value = extractJsonString(parsed, key))
        return *value;

    return {};
}

int arrangementSortRank(const std::string& path)
{
    const auto lower = toLower(path);
    if (lower.find("lead") != std::string::npos)
        return 0;
    if (lower.find("rhythm") != std::string::npos)
        return 1;
    if (lower.find("bass") != std::string::npos)
        return 2;
    if (lower.find("combo") != std::string::npos)
        return 3;
    return 4;
}

std::vector<std::string> findPlayableSngs(const PsarcArchive& archive)
{
    std::vector<std::string> paths;
    for (const auto& path : archive.manifest())
    {
        const auto lower = toLower(path);
        if (!lower.ends_with(".sng"))
            continue;
        if (lower.find("vocals") != std::string::npos || lower.find("showlights") != std::string::npos)
            continue;
        paths.push_back(path);
    }

    std::sort(paths.begin(), paths.end(), [](const std::string& a, const std::string& b)
    {
        const auto rankA = arrangementSortRank(a);
        const auto rankB = arrangementSortRank(b);
        if (rankA != rankB)
            return rankA < rankB;
        return toLower(a) < toLower(b);
    });

    return paths;
}

std::string uniquifyTrackName(std::string name, const std::vector<Track>& tracks)
{
    if (name.empty())
        name = "Arrangement";

    const auto exists = [&](const std::string& candidate)
    {
        return std::any_of(tracks.begin(), tracks.end(),
                           [&](const Track& track) { return track.name == candidate; });
    };

    if (!exists(name))
        return name;

    for (int n = 2; n < 99; ++n)
    {
        const auto candidate = name + " " + std::to_string(n);
        if (!exists(candidate))
            return candidate;
    }

    return name;
}

TrackRole roleFromPath(const std::string& path)
{
    const auto lower = toLower(path);
    if (lower.find("bass") != std::string::npos)
        return TrackRole::bass;
    if (lower.find("rhythm") != std::string::npos)
        return TrackRole::rhythm;
    if (lower.find("lead") != std::string::npos)
        return TrackRole::lead;
    return TrackRole::other;
}

constexpr std::uint32_t kMaskChord = 0x00000002u;
constexpr std::uint32_t kMaskHarmonic = 0x00000020u;
constexpr std::uint32_t kMaskPalmMute = 0x00000040u;
constexpr std::uint32_t kMaskHammerOn = 0x00000200u;
constexpr std::uint32_t kMaskPullOff = 0x00000400u;
constexpr std::uint32_t kMaskSlide = 0x00000800u;
constexpr std::uint32_t kMaskBend = 0x00001000u;
constexpr std::uint32_t kMaskTap = 0x00004000u;
constexpr std::uint32_t kMaskPinchHarmonic = 0x00008000u;
constexpr std::uint32_t kMaskVibrato = 0x00010000u;
constexpr std::uint32_t kMaskMute = 0x00020000u;
constexpr std::uint32_t kMaskIgnore = 0x00040000u;
constexpr std::uint32_t kMaskUnpitchedSlide = 0x00400000u;
constexpr std::uint32_t kMaskAccent = 0x04000000u;

int toanJamString(int rsStringIndex, int stringCount = 6)
{
    // Rocksmith 0 = low E (thickest). Same as ToanJam: 0 = top/red.
    return juce::jlimit(0, stringCount - 1, rsStringIndex);
}

std::uint32_t techniquesFromMask(std::uint32_t mask)
{
    std::uint32_t techniques = 0;
    if (mask & kMaskBend)
        techniques |= static_cast<std::uint32_t>(Technique::bend);
    if (mask & kMaskHammerOn)
        techniques |= static_cast<std::uint32_t>(Technique::hammerOn);
    if (mask & kMaskPullOff)
        techniques |= static_cast<std::uint32_t>(Technique::pullOff);
    if (mask & (kMaskSlide | kMaskUnpitchedSlide))
        techniques |= static_cast<std::uint32_t>(Technique::slide);
    if (mask & kMaskUnpitchedSlide)
        techniques |= static_cast<std::uint32_t>(Technique::unpitchedSlide);
    if (mask & kMaskPalmMute)
        techniques |= static_cast<std::uint32_t>(Technique::palmMute);
    if (mask & (kMaskHarmonic | kMaskPinchHarmonic))
        techniques |= static_cast<std::uint32_t>(Technique::harmonic);
    if (mask & kMaskVibrato)
        techniques |= static_cast<std::uint32_t>(Technique::vibrato);
    if (mask & kMaskTap)
        techniques |= static_cast<std::uint32_t>(Technique::tap);
    if (mask & kMaskMute)
        techniques |= static_cast<std::uint32_t>(Technique::mute);
    if (mask & kMaskAccent)
        techniques |= static_cast<std::uint32_t>(Technique::accent);
    if (mask & kMaskChord)
        techniques |= static_cast<std::uint32_t>(Technique::chord);
    return techniques;
}

Note convertRsNote(const RsNote& rsNote, int stringIndex, int fret)
{
    Note note;
    note.timeSec = rsNote.timeSec;
    note.durationSec = std::max(0.08, static_cast<double>(rsNote.sustainSec));
    note.stringIndex = stringIndex;
    note.fret = juce::jmax(0, fret);
    note.techniques = techniquesFromMask(rsNote.mask);
    note.chordId = rsNote.chordId;
    note.slideTo = rsNote.slideTo;
    note.slideUnpitchTo = rsNote.slideUnpitchTo;
    if (note.slideTo < 0 && note.slideUnpitchTo >= 0)
        note.slideTo = note.slideUnpitchTo;
    note.maxBend = rsNote.maxBend;
    for (const auto& point : rsNote.bends)
        note.bends.push_back({ point.timeSec, point.step });
    if (note.maxBend > 0.01f || !note.bends.empty())
        note.techniques |= static_cast<std::uint32_t>(Technique::bend);
    return note;
}

int appendRsNote(Track& track, const RsNote& rsNote, const std::vector<RsChord>& chords)
{
    int emitted = 0;
    const auto chordIdValid = rsNote.chordId >= 0
        && static_cast<std::size_t>(rsNote.chordId) < chords.size();

    // Official SNG: ChordId == -1 is a single note; any valid ChordId is a chord event
    // whose strings come from the chord template (StringIndex/Fret are usually -1).
    if (chordIdValid)
    {
        const auto& chord = chords[static_cast<std::size_t>(rsNote.chordId)];
        for (int rsString = 0; rsString < 6; ++rsString)
        {
            if (chord.frets[rsString] < 0)
                continue;

            auto note = convertRsNote(rsNote, toanJamString(rsString), chord.frets[rsString]);
            note.techniques |= static_cast<std::uint32_t>(Technique::chord);
            track.notes.push_back(std::move(note));
            ++emitted;
        }

        if (emitted > 0)
            return emitted;
    }

    if (rsNote.fret >= 0 && rsNote.stringIndex >= 0 && rsNote.stringIndex < 6)
    {
        track.notes.push_back(convertRsNote(rsNote, toanJamString(rsNote.stringIndex), rsNote.fret));
        ++emitted;
    }

    return emitted;
}

void dedupeNotes(std::vector<Note>& notes)
{
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b)
    {
        if (a.timeSec != b.timeSec)
            return a.timeSec < b.timeSec;
        if (a.stringIndex != b.stringIndex)
            return a.stringIndex < b.stringIndex;
        return a.fret < b.fret;
    });

    notes.erase(std::unique(notes.begin(), notes.end(),
                            [](const Note& a, const Note& b)
                            {
                                return std::abs(a.timeSec - b.timeSec) < 0.002
                                    && a.stringIndex == b.stringIndex && a.fret == b.fret;
                            }),
                notes.end());
}

const RsLevel* fullestLevel(const RsSng& sng)
{
    const RsLevel* byDifficulty = nullptr;
    const RsLevel* densest = nullptr;
    for (const auto& level : sng.levels)
    {
        if (densest == nullptr || level.notes.size() > densest->notes.size())
            densest = &level;
        if (level.difficulty == sng.maxDifficulty)
            byDifficulty = &level;
    }

    if (byDifficulty != nullptr && densest != nullptr
        && densest->notes.size() > byDifficulty->notes.size())
        return densest;

    return byDifficulty != nullptr ? byDifficulty : densest;
}

struct TrackBuildStats
{
    int chosenDifficulty = -1;
    bool usedPhraseMerge = false;
    int phraseIterations = 0;
    std::size_t rawNotes = 0;
    std::size_t chordEvents = 0;
    std::size_t singleEvents = 0;
    std::size_t ignored = 0;
    std::size_t emitted = 0;
    std::size_t afterDedupe = 0;
    std::size_t dropped = 0;
    float firstNoteSec = 0.0f;
    float lastNoteSec = 0.0f;
    std::vector<float> firstTimes;
};

const RsLevel* levelByDifficulty(const RsSng& sng, int difficulty)
{
    const RsLevel* bestAtOrBelow = nullptr;
    for (const auto& level : sng.levels)
    {
        if (level.difficulty == difficulty)
            return &level;
        if (level.difficulty <= difficulty
            && (bestAtOrBelow == nullptr || level.difficulty > bestAtOrBelow->difficulty))
            bestAtOrBelow = &level;
    }
    return bestAtOrBelow;
}

void collectNotesFromLevelWindow(Track& track, TrackBuildStats& stats, const RsLevel& level,
                                 const std::vector<RsChord>& chords, float startSec, float endSec)
{
    for (const auto& rsNote : level.notes)
    {
        if (rsNote.timeSec + 0.0005f < startSec)
            continue;
        if (endSec > startSec && rsNote.timeSec >= endSec)
            continue;

        ++stats.rawNotes;
        if ((rsNote.mask & kMaskIgnore) != 0)
            ++stats.ignored;
        if (rsNote.chordId >= 0)
            ++stats.chordEvents;
        else
            ++stats.singleEvents;

        const auto before = track.notes.size();
        appendRsNote(track, rsNote, chords);
        const auto added = track.notes.size() - before;
        if (added == 0)
            ++stats.dropped;
    }
}

Track buildTrack(const std::string& path, const RsSng& sng, const std::string& displayName,
                 TrackBuildStats& stats)
{
    Track track;
    track.name = displayName.empty() ? stripExtension(fileNameOnly(path)) : displayName;
    track.role = roleFromPath(path);
    track.capo = sng.capo < 0 ? 0 : sng.capo;

    const auto canMergePhrases = !sng.phraseIterations.empty() && !sng.phrases.empty() && !sng.levels.empty();
    if (canMergePhrases)
    {
        stats.usedPhraseMerge = true;
        stats.phraseIterations = static_cast<int>(sng.phraseIterations.size());
        for (std::size_t i = 0; i < sng.phraseIterations.size(); ++i)
        {
            const auto& iteration = sng.phraseIterations[i];
            int phraseDifficulty = 0;
            if (iteration.phraseId >= 0
                && static_cast<std::size_t>(iteration.phraseId) < sng.phrases.size())
                phraseDifficulty = sng.phrases[static_cast<std::size_t>(iteration.phraseId)].maxDifficulty;

            const auto* level = levelByDifficulty(sng, phraseDifficulty);
            if (level == nullptr)
                continue;

            stats.chosenDifficulty = std::max(stats.chosenDifficulty, phraseDifficulty);

            auto startSec = iteration.startTime;
            auto endSec = iteration.endTime;
            if (endSec <= startSec && i + 1 < sng.phraseIterations.size())
                endSec = sng.phraseIterations[i + 1].startTime;
            if (endSec <= startSec)
                endSec = 1.0e9f;

            collectNotesFromLevelWindow(track, stats, *level, sng.chords, startSec, endSec);
        }
    }
    else if (const auto* level = fullestLevel(sng); level != nullptr)
    {
        stats.chosenDifficulty = level->difficulty;
        collectNotesFromLevelWindow(track, stats, *level, sng.chords, -1.0e9f, 1.0e9f);
    }

    stats.emitted = track.notes.size();
    dedupeNotes(track.notes);
    stats.afterDedupe = track.notes.size();

    if (!track.notes.empty())
    {
        stats.firstNoteSec = static_cast<float>(track.notes.front().timeSec);
        stats.lastNoteSec = static_cast<float>(track.notes.back().timeSec);
        const auto n = std::min<std::size_t>(8, track.notes.size());
        for (std::size_t i = 0; i < n; ++i)
            stats.firstTimes.push_back(static_cast<float>(track.notes[i].timeSec));
    }

    if (!sng.tuningSemitones.empty())
        track.tuningMidi = sng.tuningSemitones;

    return track;
}

juce::File convertWemToPlayable(const juce::File& wemFile, const std::vector<std::uint8_t>& wemBytes,
                                std::string& errorOut)
{
    const auto oggFile = wemFile.getSiblingFile(wemFile.getFileNameWithoutExtension() + ".toanjam.ogg");
    if (oggFile.existsAsFile() && oggFile.getSize() > 64)
        return oggFile;

    const auto converted = convertWemToOgg(wemBytes);
    if (converted.ok())
    {
        oggFile.replaceWithData(converted.ogg.data(), static_cast<int>(converted.ogg.size()));
        if (oggFile.existsAsFile())
            return oggFile;
        errorOut = "Failed to write converted Ogg";
    }
    else
    {
        errorOut = converted.error;
    }

    const auto wavFile = wemFile.getSiblingFile(wemFile.getFileNameWithoutExtension() + ".wav");
    if (wavFile.existsAsFile() && wavFile.getSize() > 64)
        return wavFile;

    const juce::StringArray converters { "vgmstream-cli", "vgmstream", "ffmpeg" };
    for (const auto& converter : converters)
    {
        juce::ChildProcess process;
        juce::String command;
        if (converter == "ffmpeg")
            command = converter + " -y -i \"" + wemFile.getFullPathName() + "\" \"" + wavFile.getFullPathName() + "\"";
        else
            command = converter + " \"" + wemFile.getFullPathName() + "\" -o \"" + wavFile.getFullPathName() + "\"";

        if (process.start(command) && process.waitForProcessToFinish(120000) == 0 && wavFile.existsAsFile())
            return wavFile;
    }

    if (errorOut.empty())
        errorOut = "No playable audio could be decoded from WEM";
    return {};
}

std::optional<std::string> findSongWem(const PsarcArchive& archive)
{
    const auto wems = archive.findAll(".wem");
    std::string best;
    std::uint64_t bestSize = 0;
    std::string preview;
    std::uint64_t previewSize = 0;

    for (const auto& path : wems)
    {
        const auto size = archive.uncompressedLength(path);
        const auto lower = toLower(path);
        if (lower.find("preview") != std::string::npos)
        {
            if (size > previewSize)
            {
                preview = path;
                previewSize = size;
            }
            continue;
        }

        if (size > bestSize)
        {
            best = path;
            bestSize = size;
        }
    }

    if (!best.empty())
        return best;
    if (!preview.empty())
        return preview;
    return std::nullopt;
}

} // namespace

juce::File findDefaultPsarc()
{
    juce::Array<juce::File> roots;
    roots.add(juce::File::getCurrentWorkingDirectory());

    auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    for (int depth = 0; depth < 6 && dir.exists(); ++depth, dir = dir.getParentDirectory())
        roots.add(dir);

    for (const auto& root : roots)
    {
        const auto direct = root.getChildFile(kDefaultPsarcName);
        if (direct.existsAsFile())
            return direct;
    }

    return {};
}

CdlcLoadResult loadCdlcFromFile(const juce::File& file)
{
    CdlcLoadResult result;
    result.loadedPath = file.getFullPathName().toStdString();

    try
    {
        auto archive = PsarcArchive::openFile(file.getFullPathName().toStdString());
        const auto sngPaths = findPlayableSngs(archive);

        if (sngPaths.empty())
            throw std::runtime_error("No playable arrangement SNG found in PSARC");

        result.song.title = stripExtension(file.getFileNameWithoutExtension().toStdString());
        result.song.artist = "Unknown Artist";

        bool haveMeta = false;
        bool haveTempo = false;
        std::ostringstream debug;
        debug << std::fixed << std::setprecision(3);

        for (const auto& sngPath : sngPaths)
        {
            const auto sngBytes = archive.extractByName(sngPath);
            const auto sng = parseSngBytes(sngBytes);

            if (!haveMeta)
            {
                if (const auto jsonPath = findJsonForSng(archive, sngPath))
                {
                    const auto jsonBytes = archive.extractByName(*jsonPath);
                    if (const auto title = readManifestAttribute(jsonBytes, "SongName"); !title.empty())
                        result.song.title = title;
                    if (const auto artist = readManifestAttribute(jsonBytes, "ArtistName"); !artist.empty())
                        result.song.artist = artist;
                    if (const auto album = readManifestAttribute(jsonBytes, "AlbumName"); !album.empty())
                        result.song.album = album;
                }
                haveMeta = true;
            }

            std::string arrangementName;
            if (const auto jsonPath = findJsonForSng(archive, sngPath))
                arrangementName = readManifestAttribute(archive.extractByName(*jsonPath), "ArrangementName");
            if (arrangementName.empty())
                arrangementName = stripExtension(fileNameOnly(sngPath));

            TrackBuildStats stats;
            auto track = buildTrack(sngPath, sng, arrangementName, stats);
            track.name = uniquifyTrackName(std::move(track.name), result.song.tracks);

            debug << "Arrangement: " << track.name << " (" << fileNameOnly(sngPath) << ")\n";
            debug << "  meta: startTime=" << sng.startTimeSec
                  << " firstBeatLen=" << sng.firstBeatLengthSec
                  << " firstNote=" << sng.firstNoteTimeSec
                  << " songLength=" << sng.songLengthSec
                  << " maxDifficulty=" << sng.maxDifficulty
                  << " capo=" << static_cast<int>(sng.capo) << "\n";
            debug << "  beats=" << sng.beats.size();
            if (!sng.beats.empty())
                debug << " firstBeat=" << sng.beats.front().timeSec
                      << " lastBeat=" << sng.beats.back().timeSec;
            debug << " chords=" << sng.chords.size() << "\n";
            debug << "  levels:";
            for (const auto& level : sng.levels)
                debug << " d" << level.difficulty << "=" << level.notes.size();
            debug << "\n";
            debug << "  chosenDifficulty=" << stats.chosenDifficulty
                  << (stats.usedPhraseMerge ? " phraseMerge" : " densestLevel")
                  << " iterations=" << stats.phraseIterations
                  << " raw=" << stats.rawNotes
                  << " singles=" << stats.singleEvents
                  << " chords=" << stats.chordEvents
                  << " ignored=" << stats.ignored
                  << " emitted=" << stats.emitted
                  << " afterDedupe=" << stats.afterDedupe
                  << " dropped=" << stats.dropped << "\n";
            if (!stats.firstTimes.empty())
            {
                debug << "  noteWindow: first=" << stats.firstNoteSec
                      << " last=" << stats.lastNoteSec
                      << " metaFirstNote=" << sng.firstNoteTimeSec;
                if (std::abs(stats.firstNoteSec - sng.firstNoteTimeSec) > 0.05f)
                    debug << " MISMATCH";
                debug << " times=";
                for (std::size_t i = 0; i < stats.firstTimes.size(); ++i)
                {
                    if (i > 0)
                        debug << ",";
                    debug << stats.firstTimes[i];
                }
                debug << "\n";
            }

            int stringCounts[6] {};
            int maxFret = 0;
            for (const auto& note : track.notes)
            {
                if (note.stringIndex >= 0 && note.stringIndex < 6)
                    ++stringCounts[note.stringIndex];
                maxFret = std::max(maxFret, note.fret);
            }
            debug << "  strings(lowE..highE):";
            for (int count : stringCounts)
                debug << " " << count;
            debug << " maxFret=" << maxFret << "\n";

            result.song.tracks.push_back(std::move(track));

            if (!haveTempo)
            {
                if (sng.firstBeatLengthSec > 0.0f)
                    result.song.tempoMap.push_back({ 0.0, 60.0 / static_cast<double>(sng.firstBeatLengthSec) });
                else if (!sng.beats.empty() && sng.beats.size() > 1)
                {
                    const auto beatDuration = sng.beats[1].timeSec - sng.beats[0].timeSec;
                    if (beatDuration > 0.0f)
                        result.song.tempoMap.push_back({ 0.0, 60.0 / static_cast<double>(beatDuration) });
                }

                if (result.song.tempoMap.empty())
                    result.song.tempoMap.push_back({ 0.0, 120.0 });

                haveTempo = true;
            }
        }

        result.song.timeSignatures.push_back({ 0.0, 4, 4 });

        if (const auto wemPath = findSongWem(archive))
        {
            const auto wemBytes = archive.extractByName(*wemPath);
            const auto cacheDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                      .getChildFile("ToanJam")
                                      .getChildFile(file.getFileNameWithoutExtension());
            cacheDir.createDirectory();
            const auto wemFile = cacheDir.getChildFile(juce::File(*wemPath).getFileName());
            wemFile.replaceWithData(wemBytes.data(), static_cast<int>(wemBytes.size()));

            if (const auto playable = convertWemToPlayable(wemFile, wemBytes, result.audioError);
                playable.existsAsFile())
            {
                result.song.backingAudioPath = playable.getFullPathName().toStdString();
                result.audioError.clear();
            }
            else if (result.audioError.empty())
            {
                result.audioError = "Decoded WEM was empty";
            }
        }
        else
        {
            result.audioError = "No .wem audio found in PSARC";
        }

        if (result.song.backingAudioPath.has_value())
            debug << "Audio: " << *result.song.backingAudioPath << "\n";
        else
            debug << "Audio: (none) " << result.audioError << "\n";

        result.debugReport = debug.str();
    }
    catch (const std::exception& ex)
    {
        result.error = ex.what();
    }

    return result;
}

CdlcLoadResult loadImportedSong(const juce::File& file)
{
    return loadCdlcFromFile(file);
}

CdlcMeta readCdlcMeta(const juce::File& file)
{
    CdlcMeta meta;
    try
    {
        auto archive = PsarcArchive::openFile(file.getFullPathName().toStdString());
        std::vector<std::string> hsan;
        std::vector<std::string> json;
        for (const auto& path : archive.manifest())
        {
            const auto lower = toLower(path);
            if (lower.find("vocal") != std::string::npos || lower.find("showlight") != std::string::npos)
                continue;
            if (lower.ends_with(".hsan"))
                hsan.push_back(path);
            else if (lower.ends_with(".json"))
                json.push_back(path);
        }

        std::vector<std::string> candidates;
        candidates.insert(candidates.end(), hsan.begin(), hsan.end());
        candidates.insert(candidates.end(), json.begin(), json.end());

        for (const auto& path : candidates)
        {
            const auto bytes = archive.extractByName(path);
            auto title = scanJsonStringField(bytes, "SongName");
            auto artist = scanJsonStringField(bytes, "ArtistName");
            if (title.empty())
                title = readManifestAttribute(bytes, "SongName");
            if (artist.empty())
                artist = readManifestAttribute(bytes, "ArtistName");

            if (!title.empty() || !artist.empty())
            {
                meta.title = title;
                meta.artist = artist;
                return meta;
            }
        }

        meta.error = "No SongName/ArtistName in PSARC";
    }
    catch (const std::exception& ex)
    {
        meta.error = ex.what();
    }

    return meta;
}

std::string renameDlcDirectory(const juce::File& dir, bool dryRun)
{
    if (!dir.isDirectory())
        throw std::runtime_error("DLC folder not found: " + dir.getFullPathName().toStdString());

    const auto files = dir.findChildFiles(juce::File::findFiles, false, "*.psarc");
    struct Mapping
    {
        juce::File source;
        std::string originalName;
        std::string targetStem;
        std::string error;
    };

    std::vector<Mapping> mappings;
    mappings.reserve(static_cast<std::size_t>(files.size()));

    for (int i = 0; i < files.size(); ++i)
    {
        const auto& file = files.getReference(i);
        Mapping row;
        row.source = file;
        row.originalName = file.getFileName().toStdString();

        if ((i + 1) % 50 == 0 || i + 1 == files.size())
            std::cout << "Reading metadata " << (i + 1) << "/" << files.size() << std::endl;

        const auto lower = toLower(row.originalName);
        if (lower.find("rs1compatibility") != std::string::npos)
        {
            row.error = "skipped compatibility pack";
            mappings.push_back(std::move(row));
            continue;
        }

        const auto meta = readCdlcMeta(file);
        if (!meta.error.empty() || (meta.artist.empty() && meta.title.empty()))
        {
            row.error = meta.error.empty() ? "missing metadata" : meta.error;
            mappings.push_back(std::move(row));
            continue;
        }

        const auto artist = sanitizeFileStem(meta.artist);
        const auto title = sanitizeFileStem(meta.title);
        if (artist.empty() && title.empty())
        {
            row.error = "empty sanitized name";
            mappings.push_back(std::move(row));
            continue;
        }

        if (artist.empty())
            row.targetStem = title;
        else if (title.empty())
            row.targetStem = artist;
        else
            row.targetStem = artist + " - " + title;

        mappings.push_back(std::move(row));
    }

    std::set<std::string> used;
    for (auto& row : mappings)
    {
        if (!row.error.empty() || row.targetStem.empty())
            continue;

        auto stem = row.targetStem;
        auto key = toLower(stem);
        if (used.contains(key))
        {
            const auto id = stripExtension(row.originalName);
            stem += " (" + sanitizeFileStem(id) + ")";
            key = toLower(stem);
        }

        int n = 2;
        auto unique = stem;
        auto uniqueKey = key;
        while (used.contains(uniqueKey))
        {
            unique = stem + " " + std::to_string(n++);
            uniqueKey = toLower(unique);
        }

        used.insert(uniqueKey);
        row.targetStem = unique;
    }

    const auto logFile = dir.getChildFile("_rename_log.tsv");
    std::ostringstream log;
    log << "original\ttarget\tstatus\n";

    int renamed = 0;
    int skipped = 0;
    int failed = 0;

    for (const auto& row : mappings)
    {
        if (!row.error.empty())
        {
            log << row.originalName << "\t\t" << row.error << "\n";
            ++skipped;
            continue;
        }

        const auto targetName = row.targetStem + ".psarc";
        if (toLower(row.originalName) == toLower(targetName))
        {
            log << row.originalName << "\t" << targetName << "\talready named\n";
            ++skipped;
            continue;
        }

        if (dryRun)
        {
            log << row.originalName << "\t" << targetName << "\tdry-run\n";
            ++renamed;
            continue;
        }

        const auto target = dir.getChildFile(juce::String(targetName));
        if (target.existsAsFile() && target.getFullPathName() != row.source.getFullPathName())
        {
            log << row.originalName << "\t" << targetName << "\tfailed: target exists\n";
            ++failed;
            continue;
        }

        if (!row.source.moveFileTo(target))
        {
            log << row.originalName << "\t" << targetName << "\tfailed: move\n";
            ++failed;
        }
        else
        {
            log << row.originalName << "\t" << targetName << "\trenamed\n";
            ++renamed;
        }
    }

    logFile.replaceWithText(log.str());

    std::ostringstream summary;
    summary << (dryRun ? "Dry run" : "Rename") << " complete. "
            << renamed << " would-change/renamed, " << skipped << " skipped, " << failed << " failed. "
            << "Log: " << logFile.getFullPathName();
    return summary.str();
}

} // namespace toanjam::ingest
