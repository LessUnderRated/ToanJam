#pragma once

#include <memory>

#include "formats/ImportSupport.h"

// XML and JSON from files we did not write. JUCE's parsers recurse per nesting level, so
// the depth is checked before they see the text.
namespace toanjam::formats
{

juce::String textOf(Bytes bytes);

std::unique_ptr<juce::XmlElement> parseXml(const juce::String& text);
juce::var parseJson(const juce::String& text);

// The text of the first <tag> in an XML fragment, which may be cut off anywhere.
juce::String firstElementText(const juce::String& fragment, const juce::String& tag);

// Trimmed text of a child element, empty if there is none.
juce::String childText(const juce::XmlElement& element, juce::StringRef child);
int childInt(const juce::XmlElement& element, juce::StringRef child, int fallback = 0);

std::vector<int> parseInts(const juce::String& text, const juce::String& separators = " \t\r\n");

} // namespace toanjam::formats
