#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr auto kBlack = 0xff000000;
constexpr auto kRaised = 0xff0c0c0c;
constexpr auto kLine = 0xff242424;
constexpr auto kMuted = 0xff8a8a8a;
constexpr auto kText = 0xffededed;
constexpr auto kWhite = 0xfff4f4f4;
constexpr auto kRecord = 0xffc4453c;

bool hasFlag(const juce::Component& c, const juce::Identifier& name)
{
    return static_cast<bool>(c.getProperties()[name]);
}
} // namespace

Theme::Theme()
    : juce::LookAndFeel_V4({ juce::Colour(kBlack), juce::Colour(kRaised), juce::Colour(kBlack),
                             juce::Colour(kLine), juce::Colour(kText), juce::Colour(kWhite),
                             juce::Colour(kBlack), juce::Colour(kWhite), juce::Colour(kText) })
{
    setColour(juce::ResizableWindow::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::DocumentWindow::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::Label::textColourId, juce::Colour(kText));
    setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);

    setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    setColour(juce::TextButton::buttonOnColourId, juce::Colour(kWhite));
    setColour(juce::TextButton::textColourOffId, juce::Colour(kText));
    setColour(juce::TextButton::textColourOnId, juce::Colour(kBlack));

    setColour(juce::ToggleButton::textColourId, juce::Colour(kText));
    setColour(juce::ToggleButton::tickColourId, juce::Colour(kWhite));
    setColour(juce::ToggleButton::tickDisabledColourId, juce::Colour(kMuted));

    setColour(juce::ComboBox::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::ComboBox::textColourId, juce::Colour(kText));
    setColour(juce::ComboBox::outlineColourId, juce::Colour(kLine));
    setColour(juce::ComboBox::arrowColourId, juce::Colour(kMuted));
    setColour(juce::ComboBox::focusedOutlineColourId, juce::Colour(0xff3a3a3a));
    setColour(juce::ComboBox::buttonColourId, juce::Colour(kBlack));

    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::PopupMenu::textColourId, juce::Colour(kText));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(kWhite));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(kBlack));
    setColour(juce::PopupMenu::headerTextColourId, juce::Colour(kMuted));

    setColour(juce::Slider::backgroundColourId, juce::Colour(0xff1a1a1a));
    setColour(juce::Slider::trackColourId, juce::Colour(kWhite));
    setColour(juce::Slider::thumbColourId, juce::Colour(kWhite));
    setColour(juce::Slider::textBoxTextColourId, juce::Colour(kText));
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(kBlack));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(kLine));

    setColour(juce::TabbedComponent::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::TabbedComponent::outlineColourId, juce::Colour(kLine));
    setColour(juce::TabbedButtonBar::tabOutlineColourId, juce::Colour(kLine));
    setColour(juce::TabbedButtonBar::frontOutlineColourId, juce::Colour(kWhite));
    setColour(juce::TabbedButtonBar::tabTextColourId, juce::Colour(kMuted));
    setColour(juce::TabbedButtonBar::frontTextColourId, juce::Colour(kWhite));

    setColour(juce::ScrollBar::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xff2e2e2e));
    setColour(juce::ScrollBar::trackColourId, juce::Colour(kBlack));

    setColour(juce::AlertWindow::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::AlertWindow::textColourId, juce::Colour(kText));
    setColour(juce::AlertWindow::outlineColourId, juce::Colour(kLine));

    setColour(juce::TextEditor::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::TextEditor::textColourId, juce::Colour(kText));
    setColour(juce::TextEditor::outlineColourId, juce::Colour(kLine));
    setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff3a3a3a));
    setColour(juce::TextEditor::highlightColourId, juce::Colour(kWhite));
    setColour(juce::TextEditor::highlightedTextColourId, juce::Colour(kBlack));
    setColour(juce::CaretComponent::caretColourId, juce::Colour(kWhite));

    setColour(juce::ListBox::backgroundColourId, juce::Colour(kBlack));
    setColour(juce::ListBox::textColourId, juce::Colour(kText));
    setColour(juce::ListBox::outlineColourId, juce::Colour(kLine));
}

juce::Font Theme::uiFont(float size, bool bold)
{
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font Theme::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return uiFont(buttonHeight < 28 ? 11.0f : 12.5f);
}

juce::Font Theme::getComboBoxFont(juce::ComboBox& box)
{
    return uiFont(box.getHeight() < 28 ? 11.0f : 12.5f);
}

juce::Font Theme::getPopupMenuFont()
{
    return uiFont(13.0f);
}

juce::Font Theme::getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&)
{
    return uiFont(13.0f);
}

int Theme::getDefaultMenuBarHeight()
{
    return 28;
}

int Theme::getSliderThumbRadius(juce::Slider&)
{
    return 4;
}

int Theme::getTabButtonOverlap(int)
{
    return 0;
}

int Theme::getTabButtonSpaceAroundImage()
{
    return 0;
}

int Theme::getDefaultScrollbarWidth()
{
    return 8;
}

void Theme::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                              const juce::Colour&, bool shouldDrawButtonAsHighlighted,
                                              bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto media = hasFlag(button, "media");
    const auto radius = media ? juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f : 2.0f;
    const auto emphasis = hasFlag(button, "emphasis") || button.getToggleState();
    const auto record = button.getComponentID() == "record";

    juce::Colour fill = juce::Colours::transparentBlack;
    juce::Colour outline(kLine);

    if (emphasis)
    {
        fill = juce::Colour(kWhite);
        outline = juce::Colour(kWhite);
    }
    else if (record)
    {
        outline = juce::Colour(kRecord).withAlpha(button.getToggleState() ? 1.0f : 0.85f);
        if (shouldDrawButtonAsDown)
            fill = juce::Colour(kRecord).withAlpha(0.18f);
        else if (media)
            fill = juce::Colour(0xff161616);
    }
    else if (shouldDrawButtonAsDown)
    {
        fill = juce::Colour(0xff1a1a1a);
    }
    else if (shouldDrawButtonAsHighlighted)
    {
        fill = juce::Colour(media ? 0xff1c1c1c : 0xff141414);
        outline = juce::Colour(0xff3a3a3a);
    }
    else if (media)
    {
        fill = juce::Colour(0xff161616);
        outline = juce::Colour(0xff3a3a3a);
    }

    g.setColour(fill);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(outline);
    g.drawRoundedRectangle(bounds, radius, 1.0f);
}

void Theme::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                        bool, bool)
{
    const auto emphasis = hasFlag(button, "emphasis") || button.getToggleState();
    auto colour = emphasis ? juce::Colour(kBlack) : button.findColour(juce::TextButton::textColourOffId);
    if (!button.isEnabled())
        colour = colour.withAlpha(0.35f);

    g.setColour(colour);
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.drawText(button.getButtonText(), button.getLocalBounds().reduced(4, 0), juce::Justification::centred, false);
}

void Theme::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool)
{
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto on = button.getToggleState();
    const auto media = hasFlag(button, "media");
    const auto radius = media ? juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f : 2.0f;

    if (media || shouldDrawButtonAsHighlighted || on)
    {
        g.setColour(juce::Colour(on ? 0xff161616 : (media ? 0xff161616 : 0xff101010)));
        g.fillRoundedRectangle(bounds, radius);
    }

    g.setColour(juce::Colour(on ? kWhite : (media ? 0xff3a3a3a : kLine)));
    g.drawRoundedRectangle(bounds, radius, 1.0f);

    g.setColour(on ? juce::Colour(kWhite) : juce::Colour(kMuted));
    g.setFont(uiFont(button.getHeight() < 28 ? 11.0f : 12.0f));
    g.drawText(button.getButtonText(), button.getLocalBounds().reduced(4, 0), juce::Justification::centred, false);
}

void Theme::drawTickBox(juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                                     bool ticked, bool isEnabled, bool, bool)
{
    juce::Rectangle<float> r(x, y, w, h);
    g.setColour(juce::Colour(kLine));
    g.drawRect(r, 1.0f);
    if (ticked)
    {
        g.setColour(juce::Colour(kWhite).withAlpha(isEnabled ? 1.0f : 0.35f));
        g.fillRect(r.reduced(2.5f));
    }
}

void Theme::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int,
                                      juce::ComboBox& box)
{
    juce::Rectangle<float> r(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    const auto radius = (hasFlag(box, "media") || hasFlag(box, "panelSelector"))
                            ? juce::jmin(r.getWidth(), r.getHeight()) * 0.5f
                            : 2.0f;
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, radius);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, radius, 1.0f);

    juce::Path chevron;
    const auto cx = static_cast<float>(width) - 14.0f;
    const auto cy = static_cast<float>(height) * 0.5f;
    chevron.addTriangle(cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
    g.fillPath(chevron);
}

void Theme::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(8, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

void Theme::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float, float, juce::Slider::SliderStyle, juce::Slider& slider)
{
    if (slider.isHorizontal())
    {
        const auto midY = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const auto left = static_cast<float>(x);
        const auto right = static_cast<float>(x + width);
        const auto compact = hasFlag(slider, "compactSeek");
        const auto thickness = compact ? 4.0f : 2.0f;
        auto track = juce::Rectangle<float>(left, midY - thickness * 0.5f, right - left, thickness);
        g.setColour(slider.findColour(juce::Slider::backgroundColourId));
        g.fillRoundedRectangle(track, thickness * 0.5f);
        auto filled = track.withWidth(juce::jmax(thickness, sliderPos - left));
        g.setColour(slider.findColour(juce::Slider::trackColourId));
        g.fillRoundedRectangle(filled, thickness * 0.5f);
        if (compact)
        {
            g.fillEllipse(sliderPos - 5.0f, midY - 5.0f, 10.0f, 10.0f);
        }
        else
        {
            g.fillRect(juce::Rectangle<float>(sliderPos - 1.0f, midY - 6.0f, 2.0f, 12.0f));
        }
        return;
    }

    const auto midX = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
    const auto top = static_cast<float>(y);
    const auto bottom = static_cast<float>(y + height);
    g.setColour(slider.findColour(juce::Slider::backgroundColourId));
    g.fillRect(juce::Rectangle<float>(midX - 1.0f, top, 2.0f, bottom - top));
    g.setColour(slider.findColour(juce::Slider::trackColourId));
    g.fillRect(juce::Rectangle<float>(midX - 1.0f, sliderPos, 2.0f, bottom - sliderPos));
    g.fillRect(juce::Rectangle<float>(midX - 6.0f, sliderPos - 1.0f, 12.0f, 2.0f));
}

void Theme::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    g.fillAll(juce::Colour(kBlack));
    g.setColour(juce::Colour(kLine));
    g.drawRect(0, 0, width, height, 1);
}

void Theme::drawMenuBarBackground(juce::Graphics& g, int width, int height, bool,
                                               juce::MenuBarComponent&)
{
    g.fillAll(juce::Colour(kBlack));
    g.setColour(juce::Colour(kLine));
    g.fillRect(0, height - 1, width, 1);
}

void Theme::drawMenuBarItem(juce::Graphics& g, int width, int height, int, const juce::String& itemText,
                                         bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent&)
{
    const auto active = isMouseOverItem || isMenuOpen;
    if (active)
        g.fillAll(juce::Colour(kWhite));

    g.setFont(uiFont(13.0f));
    g.setColour(active ? juce::Colour(kBlack) : juce::Colour(kText));
    g.drawText(itemText, 0, 0, width, height, juce::Justification::centred, false);
}

void Theme::drawTabButton(juce::TabBarButton& button, juce::Graphics& g, bool isMouseOver, bool)
{
    auto area = button.getActiveArea();
    const auto selected = button.getToggleState();
    g.setColour(juce::Colour(kBlack));
    g.fillRect(area);

    g.setFont(uiFont(12.0f));
    g.setColour(selected ? juce::Colour(kWhite) : (isMouseOver ? juce::Colour(kText) : juce::Colour(kMuted)));
    g.drawText(button.getButtonText(), area, juce::Justification::centred, false);

    if (selected)
    {
        g.setColour(juce::Colour(kWhite));
        g.fillRect(area.removeFromTop(1));
    }
}

void Theme::drawTabbedButtonBarBackground(juce::TabbedButtonBar& bar, juce::Graphics& g)
{
    g.fillAll(juce::Colour(kBlack));
    g.setColour(juce::Colour(kLine));
    g.fillRect(0, 0, bar.getWidth(), 1);
}

void Theme::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver,
                                       bool)
{
    g.setColour(juce::Colour(kBlack));
    g.fillRect(x, y, width, height);

    juce::Rectangle<int> thumb;
    if (isScrollbarVertical)
        thumb = { x + 2, thumbStartPosition, width - 4, thumbSize };
    else
        thumb = { thumbStartPosition, y + 2, thumbSize, height - 4 };

    g.setColour(juce::Colour(isMouseOver ? 0xff3a3a3a : 0xff2a2a2a));
    g.fillRoundedRectangle(thumb.toFloat(), 2.0f);
}

} // namespace toanjam
