#include "formats/UntrustedText.h"

#include <string_view>

namespace toanjam::formats
{

namespace
{
constexpr int kMaxDepth = 200;
constexpr int kMaxElements = 6000000;

void checkXmlShape(std::string_view text)
{
    auto depth = 0;
    auto elements = 0;
    for (std::size_t i = text.find('<'); i != std::string_view::npos; i = text.find('<', i))
    {
        const auto rest = text.substr(i);
        const auto skipTo = [&](std::string_view terminator)
        {
            const auto end = text.find(terminator, i);
            i = end == std::string_view::npos ? text.size() : end + terminator.size();
        };

        if (rest.starts_with("<!--"))
            skipTo("-->");
        else if (rest.starts_with("<![CDATA["))
            skipTo("]]>");
        else if (rest.starts_with("<!ENTITY"))
            throw FormatError("The file uses XML entities, which are not supported");
        else if (rest.starts_with("<!") || rest.starts_with("<?"))
            ++i; // look inside a DOCTYPE for entities
        else if (rest.starts_with("</"))
        {
            --depth;
            skipTo(">");
        }
        else
        {
            char quote = 0;
            auto end = i + 1;
            for (; end < text.size() && (quote != 0 || text[end] != '>'); ++end)
            {
                if (quote == 0 && (text[end] == '"' || text[end] == '\''))
                    quote = text[end];
                else if (text[end] == quote)
                    quote = 0;
            }
            if (end < text.size() && text[end - 1] != '/' && ++depth > kMaxDepth)
                throw FormatError("The file is damaged");
            if (++elements > kMaxElements)
                throw FormatError("The file is too large");
            i = std::min(end + 1, text.size());
        }
    }
}

void checkJsonShape(std::string_view text)
{
    auto depth = 0;
    auto values = 0;
    auto inString = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto c = text[i];
        if (inString && c == '\\')
            ++i;
        else if (c == '"')
            inString = !inString;
        else if (!inString && (c == '{' || c == '['))
        {
            if (++depth > kMaxDepth)
                throw FormatError("The file is damaged");
        }
        else if (!inString && (c == '}' || c == ']'))
            --depth;
        else if (!inString && c == ',' && ++values > kMaxElements)
            throw FormatError("The file is too large");
    }
}
} // namespace

juce::String textOf(Bytes bytes)
{
    if (bytes.size() > kMaxTextBytes)
        throw FormatError("The file is too large");
    return juce::String::createStringFromData(bytes.data(), static_cast<int>(bytes.size()));
}

std::unique_ptr<juce::XmlElement> parseXml(const juce::String& text)
{
    checkXmlShape(text.toRawUTF8());
    auto xml = juce::XmlDocument(text).getDocumentElement();
    if (xml == nullptr)
        throw FormatError("The file is damaged");
    return xml;
}

juce::var parseJson(const juce::String& text)
{
    checkJsonShape(text.toRawUTF8());
    juce::var result;
    if (juce::JSON::parse(text, result).failed() || !result.isObject())
        throw FormatError("The file is damaged");
    return result;
}

juce::String firstElementText(const juce::String& fragment, const juce::String& tag)
{
    const std::string_view text = fragment.toRawUTF8();
    const auto opening = ("<" + tag).toStdString();
    for (auto from = text.find(opening); from != std::string_view::npos; from = text.find(opening, from))
    {
        from += opening.size();
        if (from >= text.size() || juce::String(" \t\r\n/>").indexOfChar(text[from]) < 0)
            continue; // a longer tag name
        const auto close = text.find('>', from);
        if (close == std::string_view::npos || text[close - 1] == '/')
            break;
        const auto content = text.substr(close + 1);
        constexpr std::string_view cdata = "<![CDATA[";
        if (const auto start = content.find_first_not_of(" \t\r\n");
            start != std::string_view::npos && content.substr(start).starts_with(cdata))
            return juce::String(decodeText(Bytes(reinterpret_cast<const std::uint8_t*>(content.data()) + start + cdata.size(),
                                                 std::min(content.find("]]>"), content.size()) - start - cdata.size())))
                .trim();
        const auto plain = content.substr(0, content.find('<'));
        const auto escaped = juce::String::fromUTF8(plain.data(), static_cast<int>(plain.size()));
        const auto element = juce::parseXML("<text>" + escaped + "</text>");
        return (element != nullptr ? element->getAllSubText() : escaped).trim();
    }
    return {};
}

juce::String childText(const juce::XmlElement& element, juce::StringRef child)
{
    const auto* found = element.getChildByName(child);
    return found != nullptr ? found->getAllSubText().trim() : juce::String();
}

int childInt(const juce::XmlElement& element, juce::StringRef child, int fallback)
{
    const auto text = childText(element, child);
    return text.isEmpty() ? fallback : text.getIntValue();
}

std::vector<int> parseInts(const juce::String& text, const juce::String& separators)
{
    std::vector<int> result;
    for (const auto& token : juce::StringArray::fromTokens(text, separators, {}))
        if (token.isNotEmpty())
            result.push_back(token.getIntValue());
    return result;
}

} // namespace toanjam::formats
