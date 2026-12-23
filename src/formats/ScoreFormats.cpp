#include "formats/ScoreFormats.h"

#include "formats/Archives.h"
#include "formats/Readers.h"
#include "formats/ScoreTools.h"
#include "formats/UntrustedText.h"

namespace toanjam
{

using namespace formats;

namespace
{
constexpr const char* kGpifPath = "Content/score.gpif";
constexpr const char* kGpxGpifPath = "score.gpif";
constexpr const char* kTuxGuitarPath = "content.xml";
constexpr std::size_t kStartBytes = 64u << 10; // titles always sit near the start of a file

Bytes asBytes(const juce::MemoryBlock& block) { return { static_cast<const std::uint8_t*>(block.getData()), block.getSize() }; }

bool isZip(Bytes bytes) { return bytes.size() > 4 && bytes[0] == 'P' && bytes[1] == 'K' && bytes[2] == 3; }

juce::String startOf(Bytes bytes) { return textOf(bytes.first(std::min(bytes.size(), kStartBytes))); }

// A compressed MusicXML file names its score in META-INF/container.xml.
juce::String musicXmlPathIn(const ZipArchive& zip)
{
    constexpr const char* container = "META-INF/container.xml";
    if (zip.contains(container))
    {
        const auto path = textOf(asBytes(zip.readStart(container, kStartBytes)))
                              .fromFirstOccurrenceOf("full-path=\"", false, false).upToFirstOccurrenceOf("\"", false, false);
        if (zip.contains(path))
            return path;
    }
    const auto musicXml = zip.findBySuffix(".musicxml");
    return musicXml.isNotEmpty() ? musicXml : zip.findBySuffix(".xml");
}

juce::String readTextIn(const ZipArchive& zip, const juce::String& path)
{
    const auto content = zip.read(path, kMaxTextBytes);
    return content ? textOf(asBytes(*content)) : juce::String();
}

Score readZip(const ImportSource& source, Warnings& warnings)
{
    const ZipArchive zip(std::make_unique<juce::MemoryInputStream>(source.bytes.data(), source.bytes.size(), false));
    if (zip.contains(kGpifPath))
    {
        // Recordings hardly compress, so one that claims to be far larger than the file is not real.
        const auto loadAsset = [&](const juce::String& path) { return zip.read(path, source.bytes.size() * 4 + kStartBytes); };
        return readGpif(readTextIn(zip, kGpifPath), source, loadAsset, warnings);
    }
    if (zip.contains(kTuxGuitarPath))
        return readTuxGuitarXml(readTextIn(zip, kTuxGuitarPath), warnings);
    if (const auto path = musicXmlPathIn(zip); path.isNotEmpty())
        return readMusicXml(readTextIn(zip, path), warnings);
    throw FormatError("The file holds no score");
}

Score readAny(const ImportSource& source, juce::var& extras, Warnings& warnings)
{
    const auto bytes = source.bytes;
    if (isZip(bytes))
        return readZip(source, warnings);
    if (looksLikeGpx(bytes))
        return readGpif(textOf(asBytes(extractFromGpx(bytes, kGpxGpifPath))), source,
                        [](const juce::String&) { return std::nullopt; }, warnings);
    if (looksLikeGuitarPro(bytes))
        return readGuitarPro(bytes, warnings);
    if (looksLikePowerTab(bytes))
        return readPowerTab(bytes, warnings);
    if (looksLikeTuxGuitar(bytes))
        return readTuxGuitar(bytes, warnings);
    if (looksLikeMidi(bytes))
        return readMidi(bytes, warnings);

    const auto start = startOf(bytes);
    if (looksLikeMusicXml(start) || source.file.hasFileExtension("musicxml"))
        return readMusicXml(textOf(bytes), warnings);
    if (looksLikeProject(start) || source.file.hasFileExtension("toanjam"))
        return readProject(textOf(bytes), source.file.getParentDirectory(), extras, warnings);
    throw FormatError("This is not a tab file ToanJam can read");
}

ScoreMeta readMetaFrom(const juce::File& file)
{
    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return {};
    juce::MemoryBlock block;
    stream.readIntoMemoryBlock(block, static_cast<juce::ssize_t>(kStartBytes));
    const auto bytes = asBytes(block);

    if (isZip(bytes))
    {
        const ZipArchive zip(std::make_unique<juce::FileInputStream>(file));
        const auto startIn = [&](const juce::String& path) { return textOf(asBytes(zip.readStart(path, kStartBytes))); };
        if (zip.contains(kGpifPath))
            return readGpifMeta(startIn(kGpifPath));
        if (zip.contains(kTuxGuitarPath))
            return readTuxGuitarXmlMeta(startIn(kTuxGuitarPath));
        const auto path = musicXmlPathIn(zip);
        return path.isNotEmpty() ? readMusicXmlMeta(startIn(path)) : ScoreMeta();
    }
    if (looksLikeGpx(bytes) || looksLikeMidi(bytes))
    {
        // Compressed as a whole, or with its texts anywhere; both are small.
        juce::MemoryBlock whole;
        if (file.getSize() > static_cast<juce::int64>(kMaxTextBytes) || !file.loadFileAsData(whole))
            return {};
        return looksLikeMidi(bytes) ? readMidiMeta(asBytes(whole))
                                    : readGpifMeta(startOf(asBytes(extractFromGpx(asBytes(whole), kGpxGpifPath))));
    }
    if (looksLikeGuitarPro(bytes))
        return readGuitarProMeta(bytes);
    if (looksLikePowerTab(bytes))
        return readPowerTabMeta(bytes);
    if (looksLikeTuxGuitar(bytes))
        return readTuxGuitarMeta(bytes);
    const auto start = startOf(bytes);
    if (looksLikeMusicXml(start))
        return readMusicXmlMeta(start);
    return looksLikeProject(start) ? readProjectMeta(start) : ScoreMeta();
}
} // namespace

const std::vector<FormatInfo>& scoreFormats()
{
    static const std::vector<FormatInfo> formats {
        { "ToanJam project", { "toanjam" }, true, true },
        { "Guitar Pro 5", { "gp5" }, true, true },
        { "Guitar Pro 3 and 4", { "gp3", "gp4" }, true, false },
        { "Guitar Pro 6 to 8", { "gpx", "gp" }, true, false },
        { "MusicXML", { "musicxml", "xml" }, true, true },
        { "Compressed MusicXML", { "mxl" }, true, false },
        { "MIDI", { "mid", "midi" }, true, true },
        { "Power Tab", { "ptb" }, true, false },
        { "TuxGuitar", { "tg" }, true, false },
    };
    return formats;
}

juce::String scoreFilePatterns(bool writable)
{
    juce::StringArray patterns;
    for (const auto& format : scoreFormats())
        if (writable ? format.canWrite : format.canRead)
            for (const auto& extension : format.extensions)
                patterns.add("*." + extension);
    return patterns.joinIntoString(";");
}

ImportResult formats::importFrom(const ImportSource& source)
{
    ImportResult result;
    try
    {
        Warnings warnings;
        auto score = readAny(source, result.extras, warnings);
        tidyScore(score, warnings);
        reportUnevenMeasures(score, warnings);
        result.warnings = warnings.messages();
        result.score = std::move(score);
    }
    catch (const FormatError& error)
    {
        result.error = error.what();
    }
    catch (const std::exception&)
    {
        result.error = "The file is damaged or incomplete";
    }
    return result;
}

ImportResult importScore(const juce::File& file)
{
    ImportResult result;
    juce::MemoryBlock content;
    if (file.getSize() > static_cast<juce::int64>(kMaxFileBytes))
        result.error = "The file is too large";
    else if (!file.existsAsFile() || !file.loadFileAsData(content))
        result.error = "The file could not be opened";
    else
        result = importFrom({ asBytes(content), file });
    return result;
}

juce::Result exportScore(const Score& score, const juce::File& file, const juce::var& extras)
{
    try
    {
        // The writers rely on the same guarantees the readers give.
        auto tidy = score;
        Warnings ignored;
        tidyScore(tidy, ignored);

        juce::MemoryBlock content;
        if (file.hasFileExtension("toanjam"))
            content = writeProject(tidy, file.getParentDirectory(), extras);
        else if (file.hasFileExtension("gp5"))
            content = writeGuitarPro5(tidy);
        else if (file.hasFileExtension("mid;midi"))
            content = writeMidi(tidy);
        else if (file.hasFileExtension("musicxml;xml"))
            content = writeMusicXml(tidy);
        else
            return juce::Result::fail("Files of this type cannot be written");
        if (!file.replaceWithData(content.getData(), content.getSize()))
            return juce::Result::fail("The file could not be written");
        return juce::Result::ok();
    }
    catch (const std::exception& error)
    {
        return juce::Result::fail(error.what());
    }
}

ScoreMeta readScoreMeta(const juce::File& file)
{
    try
    {
        return readMetaFrom(file);
    }
    catch (const std::exception&)
    {
        return {};
    }
}

} // namespace toanjam
