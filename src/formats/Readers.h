#pragma once

#include <optional>

#include "formats/ImportSupport.h"
#include "formats/ScoreFormats.h"

// One reader and writer per file format, used by ScoreFormats.cpp. Readers throw on
// unusable input and leave the final clean-up to importScore.
namespace toanjam::formats
{

struct ImportSource
{
    Bytes bytes;
    juce::File file; // settles ambiguous content, and paths relative to the file
};

// importScore for content already in memory.
ImportResult importFrom(const ImportSource& source);

// Guitar Pro 3, 4 and 5.
bool looksLikeGuitarPro(Bytes bytes);
Score readGuitarPro(Bytes bytes, Warnings& warnings);
ScoreMeta readGuitarProMeta(Bytes start);
juce::MemoryBlock writeGuitarPro5(const Score& score);

// The XML inside Guitar Pro 6, 7 and 8 files. Embedded audio is fetched by its path in the archive.
using AssetLoader = std::function<std::optional<juce::MemoryBlock>(const juce::String& path)>;
Score readGpif(const juce::String& xml, const ImportSource& source, const AssetLoader& loadAsset, Warnings& warnings);
ScoreMeta readGpifMeta(const juce::String& start);

bool looksLikePowerTab(Bytes bytes);
Score readPowerTab(Bytes bytes, Warnings& warnings);
ScoreMeta readPowerTabMeta(Bytes start);

bool looksLikeTuxGuitar(Bytes bytes); // versions 1.0 to 1.5; 2.x is a zip of XML
Score readTuxGuitar(Bytes bytes, Warnings& warnings);
ScoreMeta readTuxGuitarMeta(Bytes start);
Score readTuxGuitarXml(const juce::String& xml, Warnings& warnings);
ScoreMeta readTuxGuitarXmlMeta(const juce::String& start);

bool looksLikeMidi(Bytes bytes);
Score readMidi(Bytes bytes, Warnings& warnings);
ScoreMeta readMidiMeta(Bytes bytes);
juce::MemoryBlock writeMidi(const Score& score);

bool looksLikeMusicXml(const juce::String& start);
Score readMusicXml(const juce::String& xml, Warnings& warnings);
ScoreMeta readMusicXmlMeta(const juce::String& start);
juce::MemoryBlock writeMusicXml(const Score& score);

bool looksLikeProject(const juce::String& start);
Score readProject(const juce::String& json, const juce::File& folder, juce::var& extras, Warnings& warnings);
ScoreMeta readProjectMeta(const juce::String& start);
juce::MemoryBlock writeProject(const Score& score, const juce::File& folder, const juce::var& extras);

} // namespace toanjam::formats
