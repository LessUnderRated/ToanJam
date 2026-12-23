#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

#include <JuceHeader.h>

namespace toanjam::formats
{

using Bytes = std::span<const std::uint8_t>;

// Thrown when a file cannot be used at all. The text is shown to the user.
struct FormatError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// Sizes far beyond any real tab, so that a hostile file cannot make us allocate without end.
inline constexpr int kMaxMeasures = 20000;
inline constexpr int kMaxTracks = 256;
inline constexpr std::size_t kMaxTrackMeasures = 1000000;
inline constexpr std::size_t kMaxBeats = 1000000;
inline constexpr std::size_t kMaxFileBytes = 512u << 20;
inline constexpr std::size_t kMaxTextBytes = 64u << 20;

void checkScoreSize(std::int64_t measures, std::int64_t tracks);

// Collects what an import had to drop.
class Warnings
{
public:
    void add(const juce::String& message) { messages_.addIfNotAlreadyThere(message); }
    void lost(const juce::String& feature) { lost_.addIfNotAlreadyThere(feature); }
    juce::StringArray messages() const;

private:
    juce::StringArray messages_;
    juce::StringArray lost_;
};

// Old binary formats never say which encoding they use: UTF-8 when valid, else Windows-1252.
std::string decodeText(Bytes bytes);
std::string encodeWindows1252(const std::string& utf8);

std::string trimmed(const std::string& text);
// Adds "label: text" on its own line, or just the text without a label. Skips empty text.
void appendLine(std::string& target, const std::string& label, const std::string& text);

} // namespace toanjam::formats
