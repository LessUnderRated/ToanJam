#include "scoreview/MusicFont.h"

#include <unordered_map>

namespace toanjam
{

namespace
{
struct Range
{
    char32_t first, last;
};

constexpr Range kUsed[] = {
    { 0xe050, 0xe08a }, { 0xe0a0, 0xe0be }, { 0xe0d8, 0xe0dd }, { 0xe0f5, 0xe0f6 }, { 0xe1e7, 0xe1e7 },
    { 0xe220, 0xe222 }, { 0xe240, 0xe247 }, { 0xe260, 0xe264 }, { 0xe4a0, 0xe4ad }, { 0xe4e3, 0xe4e9 },
    { 0xe520, 0xe530 }, { 0xe566, 0xe566 }, { 0xe610, 0xe612 }, { 0xe843, 0xe844 }, { 0xe85a, 0xe85a },
    { 0xe880, 0xe88a }, { 0xeaa4, 0xeaa4 }, { 0xeab0, 0xeab0 }, { 0xeca2, 0xecb7 }
};

// Every outline is read up front, so the typeface does not have to outlive JUCE's shutdown.
struct GlyphTable
{
    GlyphTable()
    {
        const auto face = juce::Typeface::createSystemTypefaceFor(BinaryData::Bravura_otf, BinaryData::Bravura_otfSize);
        if (face == nullptr)
            return;

        for (const auto& range : kUsed)
            for (auto code = range.first; code <= range.last; ++code)
                if (const auto index = face->getNominalGlyphForCodepoint(static_cast<juce::juce_wchar>(code)))
                {
                    MusicGlyph glyph;
                    face->getOutlineForGlyph(static_cast<int>(*index), glyph.path);
                    glyph.path.applyTransform(juce::AffineTransform::scale(4.0f)); // an em is a staff
                    glyph.bounds = glyph.path.getBounds();
                    glyphs.emplace(code, std::move(glyph));
                }
    }

    MusicGlyph missing; // also makes Path's leak counter outlive this table
    std::unordered_map<char32_t, MusicGlyph> glyphs;
};
} // namespace

const MusicGlyph& musicGlyph(char32_t code)
{
    static const GlyphTable table;
    const auto it = table.glyphs.find(code);
    jassert(it != table.glyphs.end());
    return it != table.glyphs.end() ? it->second : table.missing;
}

} // namespace toanjam
