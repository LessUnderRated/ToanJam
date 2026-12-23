#include "ingest/SongAudio.h"

#include "ingest/ByteReader.h"
#include "ingest/WemToOgg.h"

#include <algorithm>
#include <optional>
#include <stdexcept>

#include <juce_cryptography/juce_cryptography.h>

namespace toanjam::ingest
{

namespace
{

constexpr juce::int64 kMaxCacheBytes = 400 * 1024 * 1024;

const std::string* findFile(const PsarcArchive& archive, const juce::String& fileName)
{
    for (const auto& name : archive.names())
        if (juce::String::fromUTF8(name.c_str()).fromLastOccurrenceOf("/", false, false).equalsIgnoreCase(fileName))
            return &name;
    return nullptr;
}

// A Wwise bank is a list of tagged chunks; its data index starts with the id of the recording.
std::optional<std::uint32_t> firstAudioId(const std::vector<std::uint8_t>& bank)
{
    ByteReader reader(bank);
    while (reader.remaining() >= 8)
    {
        const auto tag = reader.readFixedString(4);
        const auto size = reader.readU32LE();
        if (tag == "DIDX" && size >= 4)
            return reader.readU32LE();
        reader.skip(size);
    }
    return std::nullopt;
}

const std::string* findRecording(PsarcArchive& archive, const std::string& soundBank, bool onlySong)
{
    if (const auto* bank = findFile(archive, juce::String::fromUTF8(soundBank.c_str())))
        if (const auto id = firstAudioId(archive.extract(*bank)))
            if (const auto* recording = findFile(archive, juce::String(*id) + ".wem"))
                return recording;

    // Without a usable bank, the full song is the longest file next to its short preview.
    const std::string* longest = nullptr;
    if (onlySong)
        for (const auto& name : archive.names())
            if (name.ends_with(".wem") && (longest == nullptr || archive.length(name) > archive.length(*longest)))
                longest = &name;
    return longest;
}

// The folder holds nothing but this cache. Oldest files go first; anything still open stays
// because Windows refuses to delete it.
void trimCache(const juce::File& folder, const juce::File& keep)
{
    auto files = folder.findChildFiles(juce::File::findFiles, false, "*.ogg");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b)
    {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });
    juce::int64 total = 0;
    for (const auto& file : files)
    {
        total += file.getSize();
        if (total > kMaxCacheBytes && file != keep)
            file.deleteFile();
    }
}

} // namespace

juce::File prepareSongAudio(PsarcArchive& archive, const juce::File& archiveFile, const std::string& soundBank,
                            bool onlySong)
{
    const auto* recording = findRecording(archive, soundBank, onlySong);
    if (recording == nullptr)
        throw std::runtime_error("This file has no recording to play along with.");

    const auto identity = archiveFile.getFullPathName() + "|" + juce::String(archiveFile.getSize()) + "|"
        + juce::String(archiveFile.getLastModificationTime().toMilliseconds()) + "|" + juce::String(*recording);
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ToanJamDecodedSongs");
    const auto cached = folder.getChildFile(juce::MD5(identity.toUTF8()).toHexString() + ".ogg");
    if (cached.existsAsFile())
    {
        cached.setLastModificationTime(juce::Time::getCurrentTime());
        return cached;
    }

    const auto converted = convertWemToOgg(archive.extract(*recording));
    if (!converted.ok())
        throw std::runtime_error("The recording could not be decoded: " + converted.error);

    // Written beside its final name and then renamed, so a half-written file is never used.
    folder.createDirectory();
    const juce::TemporaryFile partial(cached);
    if (!partial.getFile().replaceWithData(converted.ogg.data(), converted.ogg.size())
        || !partial.overwriteTargetFileWithTemporary())
        throw std::runtime_error("The recording could not be saved to " + folder.getFullPathName().toStdString());
    trimCache(folder, cached);
    return cached;
}

} // namespace toanjam::ingest
