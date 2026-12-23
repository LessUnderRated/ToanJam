#include "formats/ImportSupport.h"

#include <array>

namespace toanjam::formats
{

namespace
{
// Windows-1252 0x80-0x9f; everything else matches Latin-1.
constexpr std::array<std::uint16_t, 32> kWindows1252 {
    0x20ac, 0x81,   0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8d,
    0x017d, 0x8f,   0x90,   0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a,
    0x0153, 0x9d,   0x017e, 0x0178
};
} // namespace

void checkScoreSize(std::int64_t measures, std::int64_t tracks)
{
    if (measures < 0 || tracks < 0)
        throw FormatError("The file is damaged");
    if (measures > kMaxMeasures || tracks > kMaxTracks
        || static_cast<std::size_t>(measures * tracks) > kMaxTrackMeasures)
        throw FormatError("The file is damaged or far too large");
}

juce::StringArray Warnings::messages() const
{
    auto result = messages_;
    if (!lost_.isEmpty())
        result.add("Not kept: " + lost_.joinIntoString(", "));
    return result;
}

std::string decodeText(Bytes bytes)
{
    const auto* raw = reinterpret_cast<const char*>(bytes.data());
    if (bytes.empty())
        return {};
    if (juce::CharPointer_UTF8::isValidString(raw, static_cast<int>(bytes.size())))
        return { raw, bytes.size() };

    juce::String text;
    for (const auto byte : bytes)
        text << static_cast<juce::juce_wchar>(byte >= 0x80 && byte < 0xa0 ? kWindows1252[byte - 0x80] : byte);
    return text.toStdString();
}

std::string encodeWindows1252(const std::string& utf8)
{
    std::string result;
    const auto text = juce::String::fromUTF8(utf8.data(), static_cast<int>(utf8.size()));
    for (auto p = text.getCharPointer(); !p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (c < 0x80 || (c >= 0xa0 && c < 0x100))
        {
            result.push_back(static_cast<char>(c));
            continue;
        }
        const auto found = std::find(kWindows1252.begin(), kWindows1252.end(), static_cast<std::uint32_t>(c));
        result.push_back(found == kWindows1252.end() ? '?' : static_cast<char>(0x80 + (found - kWindows1252.begin())));
    }
    return result;
}

std::string trimmed(const std::string& text)
{
    const auto isSpace = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    const auto first = std::find_if_not(text.begin(), text.end(), isSpace);
    const auto last = std::find_if_not(text.rbegin(), text.rend(), isSpace).base();
    return first < last ? std::string(first, last) : std::string();
}

void appendLine(std::string& target, const std::string& label, const std::string& text)
{
    const auto line = trimmed(text);
    if (line.empty())
        return;
    if (!target.empty())
        target += '\n';
    target += label.empty() ? line : label + ": " + line;
}

} // namespace toanjam::formats
