#pragma once

#include "scoreview/ScorePainter.h"

namespace toanjam
{

struct PageSize
{
    float width = 595.28f; // points; A4
    float height = 841.89f;

    static PageSize a4() { return {}; }
    static PageSize letter() { return { 612.0f, 792.0f }; }
};

// One track set in black on white pages.
//
// JUCE has no printer support, so printing goes through writePdf(): a vector PDF opens in
// the system's own viewer, which brings the print dialog, page ranges and preview with it and
// stays sharp at any resolution. render() draws the same pages into any Graphics, for previews
// and pictures.
class ScorePages
{
public:
    ScorePages(const Score& score, std::size_t trackIndex, LayoutOptions options, PageSize size = {});

    int count() const { return static_cast<int>(pages_.size()); }
    // Draws a page in points, top left at the origin; scale the Graphics for more pixels.
    void render(juce::Graphics& g, int page) const;
    juce::Image image(int page, float dotsPerInch) const;
    bool writePdf(const juce::File& file) const;

private:
    struct Page
    {
        int firstSystem = 0, lastSystem = -1;
        float top = 0.0f; // points from the page edge to the first system
    };

    SystemLayout heading(const Score& score, std::size_t trackIndex) const;
    template <typename Draw>
    void eachSystem(int page, Draw draw) const;

    PageSize size_;
    float space_ = 0.0f; // staff space of the music, in points
    ScoreLayout layout_;
    SystemLayout heading_;
    std::vector<SystemLayout> footers_;
    std::vector<Page> pages_;
};

// Draws every page of a track, one after the other: nextPage() supplies the Graphics for each.
void renderScorePages(const Score& score, std::size_t trackIndex, PageSize size,
                      const std::function<juce::Graphics&(int page)>& nextPage, LayoutOptions options = {});

} // namespace toanjam
