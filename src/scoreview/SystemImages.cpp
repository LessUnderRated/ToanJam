#include "scoreview/SystemImages.h"

namespace toanjam
{

void SystemImages::setLook(float pixelsPerSpace, float deviceScale, const ScoreColours& colours)
{
    if (!juce::approximatelyEqual(pixelsPerSpace, pixelsPerSpace_) || !juce::approximatelyEqual(deviceScale, deviceScale_)
        || colours.paper != colours_.paper || colours.note != colours_.note)
        clear();
    pixelsPerSpace_ = pixelsPerSpace;
    deviceScale_ = deviceScale;
    colours_ = colours;
}

const juce::Image& SystemImages::image(const ScoreLayout& layout, int system)
{
    auto& image = images_[system];
    if (image.isValid())
        return image;

    const auto& s = layout.systems[static_cast<std::size_t>(system)];
    const auto scale = pixelsPerSpace_ * deviceScale_;
    image = juce::Image(juce::Image::RGB, juce::roundToInt(std::ceil((s.width + kMargin * 2.0f) * scale)),
                        juce::roundToInt(std::ceil((s.height + kMargin * 2.0f) * scale)), false);
    juce::Graphics g(image);
    g.fillAll(colours_.paper);
    paintSystem(g, s, { kMargin * scale, kMargin * scale }, scale, colours_);
    return image;
}

void SystemImages::draw(juce::Graphics& g, const ScoreLayout& layout, int system, juce::Point<float> position)
{
    const auto& source = image(layout, system);
    const auto margin = kMargin * pixelsPerSpace_;
    // Land on whole device pixels, or every line would blur.
    const auto snapped = [this](float v) { return std::round(v * deviceScale_) / deviceScale_; };
    g.drawImageTransformed(source, juce::AffineTransform::scale(1.0f / deviceScale_)
                                       .translated(snapped(position.x - margin), snapped(position.y - margin)));
}

bool SystemImages::prepareOne(const ScoreLayout& layout, int first, int last)
{
    for (int i = juce::jmax(0, first); i <= juce::jmin(last, static_cast<int>(layout.systems.size()) - 1); ++i)
        if (const auto it = images_.find(i); it == images_.end() || !it->second.isValid())
        {
            image(layout, i);
            return true;
        }
    return false;
}

void SystemImages::keepOnly(int first, int last)
{
    std::erase_if(images_, [&](const auto& entry) { return entry.first < first || entry.first > last; });
}

} // namespace toanjam
