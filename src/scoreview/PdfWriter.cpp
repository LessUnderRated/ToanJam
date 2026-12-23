#include "scoreview/PdfWriter.h"

namespace toanjam
{

namespace
{
void number(juce::OutputStream& out, float value, int decimals = 2)
{
    out << juce::String(value, decimals).trimCharactersAtEnd("0").trimCharactersAtEnd(".") << ' ';
}

void matrix(juce::OutputStream& out, const juce::AffineTransform& t)
{
    for (const auto value : { t.mat00, t.mat10, t.mat01, t.mat11, t.mat02, t.mat12 })
        number(out, value, 4);
    out << "cm\n";
}

void outline(juce::OutputStream& out, const juce::Path& path, int decimals)
{
    const auto point = [&](float x, float y) { number(out, x, decimals); number(out, y, decimals); };
    auto x = 0.0f, y = 0.0f;
    for (juce::Path::Iterator i(path); i.next();)
        switch (i.elementType)
        {
            case juce::Path::Iterator::startNewSubPath:
                point(x = i.x1, y = i.y1);
                out << "m\n";
                break;
            case juce::Path::Iterator::lineTo:
                point(x = i.x1, y = i.y1);
                out << "l\n";
                break;
            case juce::Path::Iterator::quadraticTo: // PDF only has cubic curves
                point(x + (i.x1 - x) * 2.0f / 3.0f, y + (i.y1 - y) * 2.0f / 3.0f);
                point(i.x2 + (i.x1 - i.x2) * 2.0f / 3.0f, i.y2 + (i.y1 - i.y2) * 2.0f / 3.0f);
                point(x = i.x2, y = i.y2);
                out << "c\n";
                break;
            case juce::Path::Iterator::cubicTo:
                point(i.x1, i.y1);
                point(i.x2, i.y2);
                point(x = i.x3, y = i.y3);
                out << "c\n";
                break;
            case juce::Path::Iterator::closePath:
                out << "h\n";
                break;
        }
    out << (path.isUsingNonZeroWinding() ? "f\n" : "f*\n");
}

juce::MemoryBlock deflated(const juce::MemoryBlock& data)
{
    juce::MemoryOutputStream packed;
    {
        juce::GZIPCompressorOutputStream zip(packed, 9);
        zip.write(data.getData(), data.getSize());
    }
    return packed.getMemoryBlock();
}
} // namespace

void PdfWriter::beginPage(float width, float height)
{
    auto page = std::make_unique<Page>();
    page->width = width;
    page->height = height;
    // PDF counts up from the bottom of the page.
    matrix(page->content, { 1.0f, 0.0f, 0.0f, 0.0f, -1.0f, height });
    pages_.push_back(std::move(page));
}

void PdfWriter::setColour(juce::Colour colour)
{
    auto& page = *pages_.back();
    if (colour == page.colour)
        return;
    page.colour = colour;
    for (const auto value : { colour.getFloatRed(), colour.getFloatGreen(), colour.getFloatBlue() })
        number(page.content, value, 3);
    page.content << "rg\n";
}

void PdfWriter::fillPath(const juce::Path& path, const juce::AffineTransform& transform, juce::Colour colour)
{
    setColour(colour);
    auto placed = path;
    placed.applyTransform(transform);
    outline(pages_.back()->content, placed, 3);
}

void PdfWriter::fillRect(juce::Rectangle<float> area, juce::Colour colour)
{
    setColour(colour);
    auto& out = pages_.back()->content;
    for (const auto value : { area.getX(), area.getY(), area.getWidth(), area.getHeight() })
        number(out, value, 3);
    out << "re f\n";
}

void PdfWriter::fillSymbol(int symbol, const juce::Path& path, const juce::AffineTransform& transform, juce::Colour colour)
{
    setColour(colour);
    symbols_.emplace(symbol, path);
    auto& out = pages_.back()->content;
    out << "q\n";
    matrix(out, transform);
    out << "/S" << symbol << " Do\nQ\n";
}

bool PdfWriter::write(juce::OutputStream& out) const
{
    // Objects: 1 catalogue, 2 page tree, 3 resources, then the symbols, then two per page.
    std::vector<juce::int64> offsets;
    const auto begin = out.getPosition();
    const auto object = [&]
    {
        offsets.push_back(out.getPosition() - begin);
        out << static_cast<int>(offsets.size()) << " 0 obj\n";
    };
    const auto stream = [&](const juce::String& entries, const juce::MemoryBlock& content)
    {
        const auto packed = deflated(content);
        out << "<< " << entries << "/Filter /FlateDecode /Length " << static_cast<int>(packed.getSize()) << " >>\nstream\n";
        out.write(packed.getData(), packed.getSize());
        out << "\nendstream\nendobj\n";
    };

    const auto firstPage = 4 + static_cast<int>(symbols_.size());
    out << "%PDF-1.4\n%\xe2\xe3\xcf\xd3\n";
    object();
    out << "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
    object();
    out << "<< /Type /Pages /Count " << static_cast<int>(pages_.size()) << " /Kids [";
    for (std::size_t i = 0; i < pages_.size(); ++i)
        out << firstPage + static_cast<int>(i) * 2 << " 0 R ";
    out << "] >>\nendobj\n";
    object();
    out << "<< /XObject <<";
    auto id = 4;
    for (const auto& [symbol, path] : symbols_)
        out << " /S" << symbol << ' ' << id++ << " 0 R";
    out << " >> >>\nendobj\n";

    for (const auto& [symbol, path] : symbols_)
    {
        const auto bounds = path.getBounds().expanded(0.1f);
        juce::MemoryOutputStream content, entries;
        outline(content, path, 4);
        entries << "/Type /XObject /Subtype /Form /BBox [ ";
        for (const auto value : { bounds.getX(), bounds.getY(), bounds.getRight(), bounds.getBottom() })
            number(entries, value);
        entries << "] ";
        object();
        stream(entries.toString(), content.getMemoryBlock());
    }
    for (const auto& page : pages_)
    {
        object();
        out << "<< /Type /Page /Parent 2 0 R /Resources 3 0 R /MediaBox [ 0 0 ";
        number(out, page->width);
        number(out, page->height);
        out << "] /Contents " << static_cast<int>(offsets.size()) + 1 << " 0 R >>\nendobj\n";
        object();
        stream({}, page->content.getMemoryBlock());
    }

    const auto table = out.getPosition() - begin;
    out << "xref\n0 " << static_cast<int>(offsets.size()) + 1 << "\n0000000000 65535 f \n";
    for (const auto offset : offsets)
        out << juce::String(offset).paddedLeft('0', 10) << " 00000 n \n";
    out << "trailer\n<< /Size " << static_cast<int>(offsets.size()) + 1 << " /Root 1 0 R >>\nstartxref\n"
        << juce::String(table) << "\n%%EOF\n";
    out.flush();
    return true;
}

} // namespace toanjam
