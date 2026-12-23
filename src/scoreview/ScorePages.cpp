#include "scoreview/ScorePages.h"

#include "scoreview/MusicFont.h"
#include "scoreview/PdfWriter.h"
#include "scoreview/Pitch.h"
#include "scoreview/StaffCanvas.h"

namespace toanjam
{

namespace
{
constexpr float kSpace = 4.7f;    // staff space in points: a staff a little under 7 mm tall
constexpr float kMargin = 40.0f;  // points
constexpr float kFooter = 22.0f;
constexpr float kLoosestGap = 3.0f; // extra staff spaces between systems to fill a page

void addToPdf(PdfWriter& pdf, const SystemLayout& system, juce::Point<float> origin, float space, const ScoreColours& colours)
{
    const auto place = juce::AffineTransform::scale(space).translated(origin.x, origin.y);
    for (const auto& item : system.items)
    {
        const auto colour = colours.of(item.ink);
        if (std::holds_alternative<DrawItem::Box>(item.shape))
        {
            pdf.fillRect(item.bounds.transformedBy(place), colour);
        }
        else if (const auto* glyph = std::get_if<DrawItem::Glyph>(&item.shape))
        {
            pdf.fillSymbol(static_cast<int>(glyph->code), musicGlyph(glyph->code).path,
                           juce::AffineTransform::scale(glyph->scale).translated(item.at).followedBy(place), colour);
        }
        else if (const auto* text = std::get_if<DrawItem::Text>(&item.shape))
        {
            // Outlines are taken at a large size, where hinting no longer distorts them, and
            // stored once per character of each face.
            constexpr auto em = 20.0f;
            constexpr auto firstCharacterSymbol = 0x200000;
            const auto& style = text->style;
            const auto face = (style.bold ? 1 : 0) + (style.italic ? 2 : 0) + 1;
            juce::GlyphArrangement line;
            line.addLineOfText(scoreFont({ 1.0f, style.bold, style.italic }, em), text->text, 0.0f, 0.0f);
            for (int i = 0; i < line.getNumGlyphs(); ++i)
            {
                const auto& letter = line.getGlyph(i);
                if (letter.isWhitespace())
                    continue;
                juce::Path outline;
                letter.createPath(outline);
                outline.applyTransform(juce::AffineTransform::translation(-letter.getLeft(), 0.0f));
                pdf.fillSymbol(firstCharacterSymbol * face + static_cast<int>(letter.getCharacter()), outline,
                               juce::AffineTransform::translation(letter.getLeft(), 0.0f)
                                   .scaled(style.size / em)
                                   .translated(item.at)
                                   .followedBy(place), colour);
            }
        }
        else
        {
            pdf.fillPath(std::get<juce::Path>(item.shape), place, colour);
        }
    }
}
} // namespace

ScorePages::ScorePages(const Score& score, std::size_t trackIndex, LayoutOptions options, PageSize size)
    : size_(size)
{
    options.width = (size.width - kMargin * 2.0f) / kSpace;
    options.markIrregular = false;
    options.activeVoice = -1;
    layout_ = layoutScore(score, trackIndex, options);
    // A measure too dense for the page makes the music smaller rather than running off it.
    space_ = kSpace * juce::jmin(1.0f, options.width / juce::jmax(1.0f, layout_.width));
    heading_ = heading(score, trackIndex);

    // Fill each page with whole systems, then spread them over the space that is left.
    const auto bottom = size.height - kMargin - kFooter;
    auto y = kMargin + heading_.height * kSpace;
    Page page { 0, -1, y };
    const auto finish = [&](bool full)
    {
        const auto gaps = page.lastSystem - page.firstSystem;
        if (full && gaps > 0)
        {
            const auto extra = juce::jmin(kLoosestGap, (bottom - y) / space_ / static_cast<float>(gaps));
            for (int i = page.firstSystem + 1; i <= page.lastSystem; ++i)
                layout_.systems[static_cast<std::size_t>(i)].y += extra * static_cast<float>(i - page.firstSystem);
        }
        pages_.push_back(page);
    };
    for (int i = 0; i < static_cast<int>(layout_.systems.size()); ++i)
    {
        auto& system = layout_.systems[static_cast<std::size_t>(i)];
        const auto gap = i > page.firstSystem
                           ? system.y - layout_.systems[static_cast<std::size_t>(i - 1)].y
                                 - layout_.systems[static_cast<std::size_t>(i - 1)].height
                           : 0.0f;
        if (i > page.firstSystem && y + (gap + system.height) * space_ > bottom)
        {
            finish(true);
            page = { i, i, kMargin };
            y = kMargin + system.height * space_;
            continue;
        }
        page.lastSystem = i;
        y += (gap + system.height) * space_;
    }
    finish(false);

    const auto title = juce::String::fromUTF8(score.title.c_str());
    for (int i = 0; i < count(); ++i)
    {
        StaffCanvas canvas(options.width, 0.0f);
        const TextStyle style { 1.7f };
        const auto number = juce::String(i + 1) + " / " + juce::String(count());
        canvas.text(title, 0.0f, 0.0f, style, Ink::measureNumber, Role::text);
        canvas.text(number, options.width - textWidth(number, style), 0.0f, style, Ink::measureNumber, Role::text);
        SystemLayout footer;
        footer.items = std::move(canvas.items);
        footers_.push_back(std::move(footer));
    }
}

SystemLayout ScorePages::heading(const Score& score, std::size_t trackIndex) const
{
    const auto width = layout_.options.width;
    StaffCanvas canvas(width, 0.0f);
    SystemLayout block;
    const auto centred = [&](const juce::String& text, const TextStyle& style, float baseline)
    {
        if (text.isNotEmpty())
            canvas.text(text, (width - textWidth(text, style)) * 0.5f, baseline, style, Ink::note, Role::text);
    };
    centred(juce::String::fromUTF8(score.title.c_str()), { 4.6f, true }, 3.6f);
    centred(juce::String::fromUTF8(score.artist.c_str()), { 2.6f }, 7.0f);
    if (trackIndex < score.tracks.size())
    {
        const auto& track = score.tracks[trackIndex];
        const TextStyle style { 2.0f };
        const auto tuning = tuningText(track);
        canvas.text(juce::String::fromUTF8(track.name.c_str()), 0.0f, 9.6f, style, Ink::note, Role::text);
        canvas.text(tuning, width - textWidth(tuning, style), 9.6f, style, Ink::note, Role::text);
    }
    block.items = std::move(canvas.items);
    block.height = 12.5f;
    return block;
}

template <typename Draw>
void ScorePages::eachSystem(int index, Draw draw) const
{
    const auto& page = pages_[static_cast<std::size_t>(index)];
    if (index == 0)
        draw(heading_, juce::Point<float>(kMargin, kMargin), kSpace);
    for (int i = page.firstSystem; i <= page.lastSystem; ++i)
    {
        const auto& system = layout_.systems[static_cast<std::size_t>(i)];
        const auto offset = system.y - layout_.systems[static_cast<std::size_t>(page.firstSystem)].y;
        draw(system, juce::Point<float>(kMargin, page.top + offset * space_), space_);
    }
    draw(footers_[static_cast<std::size_t>(index)], juce::Point<float>(kMargin, size_.height - kMargin), kSpace);
}

void ScorePages::render(juce::Graphics& g, int page) const
{
    const auto colours = ScoreColours::print();
    g.fillAll(colours.paper);
    const auto device = g.getInternalContext().getPhysicalPixelScaleFactor();
    eachSystem(page, [&](const SystemLayout& system, juce::Point<float> origin, float space)
               { paintSystem(g, system, origin, space, colours, device); });
}

juce::Image ScorePages::image(int page, float dotsPerInch) const
{
    const auto scale = dotsPerInch / 72.0f;
    juce::Image picture(juce::Image::RGB, juce::roundToInt(size_.width * scale), juce::roundToInt(size_.height * scale),
                        false, juce::SoftwareImageType());
    juce::Graphics g(picture);
    g.addTransform(juce::AffineTransform::scale(scale));
    render(g, page);
    return picture;
}

bool ScorePages::writePdf(const juce::File& file) const
{
    PdfWriter pdf;
    const auto colours = ScoreColours::print();
    for (int i = 0; i < count(); ++i)
    {
        pdf.beginPage(size_.width, size_.height);
        eachSystem(i, [&](const SystemLayout& system, juce::Point<float> origin, float space)
                   { addToPdf(pdf, system, origin, space, colours); });
    }

    juce::TemporaryFile temporary(file);
    {
        juce::FileOutputStream out(temporary.getFile());
        if (out.failedToOpen() || !pdf.write(out) || out.getStatus().failed())
            return false;
    }
    return temporary.overwriteTargetFileWithTemporary();
}

void renderScorePages(const Score& score, std::size_t trackIndex, PageSize size,
                      const std::function<juce::Graphics&(int page)>& nextPage, LayoutOptions options)
{
    const ScorePages pages(score, trackIndex, options, size);
    for (int i = 0; i < pages.count(); ++i)
        pages.render(nextPage(i), i);
}

} // namespace toanjam
