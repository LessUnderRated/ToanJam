#pragma once

#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "score/Score.h"

// Reads and writes tab files. Every function here is free of shared state and may be
// called from any thread. Files are untrusted: damaged ones produce an error, never a crash.
namespace toanjam
{

struct FormatInfo
{
    juce::String name;
    juce::StringArray extensions; // lower case, without the dot
    bool canRead = false;
    bool canWrite = false;
};

const std::vector<FormatInfo>& scoreFormats();
juce::String scoreFilePatterns(bool writable); // "*.gp5;*.mid", for file choosers

struct ImportResult
{
    std::optional<Score> score;
    juce::String error;
    juce::StringArray warnings; // what the file held that a Score cannot
    juce::var extras;           // whatever exportScore was given; projects only
};

// Goes by the content of the file; the extension only settles ambiguous cases.
ImportResult importScore(const juce::File& file);

// The extension of the file picks the format. Projects also store extras, an opaque
// value for the caller's own state such as mixer settings and loops.
juce::Result exportScore(const Score& score, const juce::File& file, const juce::var& extras = {});

struct ScoreMeta
{
    juce::String title;
    juce::String artist;
};

// Fast enough to call for every file in a library: reads no more than it has to.
ScoreMeta readScoreMeta(const juce::File& file);

} // namespace toanjam
