#include "app/Theme.h"

namespace toanjam
{

namespace
{
bool hasFlag(const juce::Component& c, const juce::Identifier& name)
{
    return static_cast<bool>(c.getProperties()[name]);
}
} // namespace

const juce::Colour Palette::kDefaultAccent { 0xff1fcfa8 };
const juce::Colour Palette::kDefaultHighlight { 0xfffdd31b };
const juce::Colour Palette::kDefaultMute { 0xffe5873d };

namespace
{
// Contrast ratio as WCAG defines it.
float contrastBetween(juce::Colour a, juce::Colour b)
{
    const auto light = [](juce::Colour c)
    {
        const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear(c.getFloatRed()) + 0.7152f * linear(c.getFloatGreen()) + 0.0722f * linear(c.getFloatBlue());
    };
    const auto la = light(a), lb = light(b);
    return (juce::jmax(la, lb) + 0.05f) / (juce::jmin(la, lb) + 0.05f);
}
} // namespace

void Palette::setAccent(juce::Colour colour)
{
    constexpr float kLeastContrast = 5.0f;
    accent = colour.withAlpha(1.0f);
    const auto towards = contrastBetween(background, juce::Colours::white) > contrastBetween(background, juce::Colours::black)
                             ? juce::Colours::white : juce::Colours::black;
    for (int i = 0; i < 20 && contrastBetween(accent, background) < kLeastContrast; ++i)
        accent = accent.interpolatedWith(towards, 0.1f);
    onAccent = inkOn(accent);
}

juce::Colour Palette::inkOn(juce::Colour surface)
{
    const juce::Colour ink(0xff04121f);
    return contrastBetween(surface, ink) >= contrastBetween(surface, juce::Colours::white) ? ink : juce::Colours::white;
}

juce::Colour Palette::ofTrack(juce::uint32 argb) const
{
    const auto colour = juce::Colour(argb).withAlpha(1.0f);
    return colour == kDefaultHighlight ? highlight : colour;
}

Palette Palette::dark()
{
    return { juce::Colour(0xff08090b), juce::Colour(0xff111317), juce::Colour(0xff1b1e24),
             juce::Colour(0xff262a32), juce::Colour(0xff2a2e36), juce::Colour(0xff8b929e),
             juce::Colour(0xffeceef1), juce::Colour(0xff1fcfa8), juce::Colour(0xff04121f),
             juce::Colour(0xffe5484d) };
}

Palette Palette::light()
{
    return { juce::Colour(0xfff4f5f7), juce::Colour(0xffffffff), juce::Colour(0xffeceef1),
             juce::Colour(0xffe0e3e8), juce::Colour(0xffd3d7de), juce::Colour(0xff626a76),
             juce::Colour(0xff16181d), juce::Colour(0xff0a7f68), juce::Colour(0xffffffff),
             juce::Colour(0xffc9333a) };
}

Theme::Theme(bool dark)
{
    setDark(dark);
}

void Theme::setDark(bool dark)
{
    dark_ = dark;
    palette_ = dark ? Palette::dark() : Palette::light();
    palette_.setAccent(accent_);
    palette_.highlight = highlight_;
    palette_.mute = mute_;
    applyColours();
}

void Theme::setHighlight(juce::Colour colour)
{
    highlight_ = colour.withAlpha(1.0f);
    setDark(dark_);
}

void Theme::setMute(juce::Colour colour)
{
    mute_ = colour.withAlpha(1.0f);
    setDark(dark_);
}

void Theme::setAccent(juce::Colour colour)
{
    accent_ = colour;
    setDark(dark_);
}

const Palette& Theme::of(const juce::Component& component)
{
    static const auto fallback = Palette::dark();
    const auto* theme = dynamic_cast<const Theme*>(&component.getLookAndFeel());
    return theme != nullptr ? theme->palette_ : fallback;
}

void Theme::applyColours()
{
    const auto& p = palette_;
    setColourScheme({ p.background, p.surface, p.surface, p.line, p.text, p.raised, p.onAccent, p.accent, p.text });
    setColour(juce::ResizableWindow::backgroundColourId, p.background);
    setColour(juce::DocumentWindow::backgroundColourId, p.background);
    setColour(juce::Label::textColourId, p.text);
    setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);

    setColour(juce::TextButton::buttonColourId, p.raised);
    setColour(juce::TextButton::buttonOnColourId, p.accent);
    setColour(juce::TextButton::textColourOffId, p.text);
    setColour(juce::TextButton::textColourOnId, p.onAccent);

    setColour(juce::ToggleButton::textColourId, p.text);
    setColour(juce::ToggleButton::tickColourId, p.accent);
    setColour(juce::ToggleButton::tickDisabledColourId, p.muted);

    setColour(juce::ComboBox::backgroundColourId, p.raised);
    setColour(juce::ComboBox::textColourId, p.text);
    setColour(juce::ComboBox::outlineColourId, p.line);
    setColour(juce::ComboBox::arrowColourId, p.muted);
    setColour(juce::ComboBox::focusedOutlineColourId, p.accent);
    setColour(juce::ComboBox::buttonColourId, p.raised);

    setColour(juce::PopupMenu::backgroundColourId, p.surface);
    setColour(juce::PopupMenu::textColourId, p.text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, p.accent);
    setColour(juce::PopupMenu::highlightedTextColourId, p.onAccent);
    setColour(juce::PopupMenu::headerTextColourId, p.muted);

    setColour(juce::Slider::backgroundColourId, p.line);
    setColour(juce::Slider::trackColourId, p.accent);
    setColour(juce::Slider::thumbColourId, p.accent);
    setColour(juce::Slider::textBoxTextColourId, p.text);
    setColour(juce::Slider::textBoxBackgroundColourId, p.background);
    setColour(juce::Slider::textBoxOutlineColourId, p.line);

    setColour(juce::TabbedComponent::backgroundColourId, p.background);
    setColour(juce::TabbedComponent::outlineColourId, p.line);
    setColour(juce::TabbedButtonBar::tabOutlineColourId, p.line);
    setColour(juce::TabbedButtonBar::frontOutlineColourId, p.accent);
    setColour(juce::TabbedButtonBar::tabTextColourId, p.muted);
    setColour(juce::TabbedButtonBar::frontTextColourId, p.accent);

    setColour(juce::ScrollBar::backgroundColourId, p.background);
    setColour(juce::ScrollBar::thumbColourId, p.hover);
    setColour(juce::ScrollBar::trackColourId, p.background);

    setColour(juce::AlertWindow::backgroundColourId, p.surface);
    setColour(juce::AlertWindow::textColourId, p.text);
    setColour(juce::AlertWindow::outlineColourId, p.line);

    setColour(juce::TextEditor::backgroundColourId, p.background);
    setColour(juce::TextEditor::textColourId, p.text);
    setColour(juce::TextEditor::outlineColourId, p.line);
    setColour(juce::TextEditor::focusedOutlineColourId, p.accent);
    setColour(juce::TextEditor::highlightColourId, p.accent);
    setColour(juce::TextEditor::highlightedTextColourId, p.onAccent);
    setColour(juce::CaretComponent::caretColourId, p.accent);

    setColour(juce::ListBox::backgroundColourId, p.background);
    setColour(juce::TableHeaderComponent::backgroundColourId, p.surface);
    setColour(juce::TableHeaderComponent::textColourId, p.muted);
    setColour(juce::TableHeaderComponent::outlineColourId, p.line);
    setColour(juce::TableHeaderComponent::highlightColourId, p.hover);
    setColour(juce::TooltipWindow::textColourId, p.text);
    setColour(juce::ListBox::textColourId, p.text);
    setColour(juce::ListBox::outlineColourId, p.line);
}

juce::Font Theme::uiFont(float size, bool bold)
{
#if JUCE_WINDOWS
    // Segoe UI draws smaller than the default face at the same nominal size.
    return juce::Font(juce::FontOptions("Segoe UI", size * 1.18f, bold ? juce::Font::bold : juce::Font::plain));
#else
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
#endif
}

juce::Font Theme::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return uiFont(buttonHeight < 22 ? 12.0f : 13.0f);
}

juce::Font Theme::getComboBoxFont(juce::ComboBox& box)
{
    return uiFont(box.getHeight() < 22 ? 12.0f : 14.0f);
}

juce::Font Theme::getPopupMenuFont()
{
    return uiFont(17.0f);
}

juce::Font Theme::getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&)
{
    return uiFont(16.0f);
}

int Theme::getDefaultMenuBarHeight()
{
    return 30;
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

void Theme::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                 bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto fill = button.getToggleState() ? palette_.accent : button.findColour(juce::TextButton::buttonColourId);
    if (shouldDrawButtonAsDown)
        fill = fill.interpolatedWith(palette_.text, 0.16f);
    else if (shouldDrawButtonAsHighlighted)
        fill = fill.interpolatedWith(palette_.text, 0.08f);

    // Connected edges are squared off so button groups read as one control.
    const auto bounds = button.getLocalBounds().toFloat();
    constexpr float radius = 5.0f;
    const auto left = button.isConnectedOnLeft();
    const auto right = button.isConnectedOnRight();
    juce::Path shape;
    shape.addRoundedRectangle(bounds.getX(), bounds.getY(), bounds.getWidth() - (right ? 1.0f : 0.0f), bounds.getHeight(),
                              radius, radius, !left, !right, !left, !right);
    g.setColour(fill.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    g.fillPath(shape);
}

void Theme::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto id = button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId;
    g.setColour(button.findColour(id).withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.4f));
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(6, 0), juce::Justification::centred, 1);
}

// A sliding switch with its label to the left of it.
void Theme::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted, bool)
{
    const auto on = button.getToggleState();
    const auto alpha = button.isEnabled() ? 1.0f : 0.4f;
    auto area = button.getLocalBounds().toFloat();
    const auto track = area.removeFromRight(30.0f).withSizeKeepingCentre(28.0f, 16.0f);
    g.setColour((on ? palette_.accent : palette_.hover)
                    .interpolatedWith(palette_.text, shouldDrawButtonAsHighlighted ? 0.12f : 0.0f)
                    .withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(track, 8.0f);
    g.setColour((on ? palette_.onAccent : palette_.muted).withMultipliedAlpha(alpha));
    g.fillEllipse((on ? track.withLeft(track.getRight() - 16.0f) : track.withWidth(16.0f)).reduced(3.0f));

    g.setColour(palette_.text.withMultipliedAlpha(alpha));
    g.setFont(uiFont(13.0f));
    g.drawFittedText(button.getButtonText(), area.toNearestInt().withTrimmedRight(8), juce::Justification::centredLeft, 1);
}

void Theme::drawTickBox(juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                                     bool ticked, bool isEnabled, bool, bool)
{
    juce::Rectangle<float> r(x, y, w, h);
    g.setColour(palette_.line);
    g.drawRect(r, 1.0f);
    if (ticked)
    {
        g.setColour(palette_.accent.withAlpha(isEnabled ? 1.0f : 0.35f));
        g.fillRect(r.reduced(2.5f));
    }
}

void Theme::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int,
                                      juce::ComboBox& box)
{
    juce::Rectangle<float> r(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    g.setColour(box.isMouseOver(true) && box.isEnabled() ? palette_.hover
                                                         : box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 5.0f);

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

void Theme::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int standardHeight, int& width, int& height)
{
    LookAndFeel_V4::getIdealPopupMenuItemSize(text, isSeparator, standardHeight, width, height);
    if (!isSeparator)
        height = juce::jmax(height, 30);
}

// JUCE writes shortcuts too small to read.
void Theme::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                              bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                              const juce::Drawable* icon, const juce::Colour* textColour)
{
    LookAndFeel_V4::drawPopupMenuItem(g, area, isSeparator, isActive, isHighlighted, isTicked, hasSubMenu, text, {}, icon, textColour);
    if (isSeparator || shortcut.isEmpty())
        return;
    const auto colour = isHighlighted && isActive ? palette_.onAccent : palette_.muted;
    g.setColour(colour.withMultipliedAlpha(isActive ? 1.0f : 0.5f));
    g.setFont(uiFont(15.0f));
    g.drawText(shortcut, area.withTrimmedRight(10), juce::Justification::centredRight, true);
}

void Theme::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    g.fillAll(palette_.surface);
    g.setColour(palette_.line);
    g.drawRect(0, 0, width, height, 1);
}

void Theme::drawMenuBarBackground(juce::Graphics& g, int width, int height, bool,
                                               juce::MenuBarComponent&)
{
    g.fillAll(palette_.surface);
    g.setColour(palette_.line);
    g.fillRect(0, height - 1, width, 1);
}

void Theme::drawMenuBarItem(juce::Graphics& g, int width, int height, int, const juce::String& itemText,
                                         bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent&)
{
    const auto active = isMouseOverItem || isMenuOpen;
    if (active)
        g.fillAll(palette_.hover);

    g.setFont(uiFont(16.0f));
    g.setColour(palette_.text);
    g.drawText(itemText, 0, 0, width, height, juce::Justification::centred, false);
}

void Theme::drawTabButton(juce::TabBarButton& button, juce::Graphics& g, bool isMouseOver, bool)
{
    auto area = button.getActiveArea();
    const auto selected = button.getToggleState();
    g.setColour(palette_.background);
    g.fillRect(area);

    g.setFont(uiFont(12.0f));
    g.setColour(selected ? palette_.accent : (isMouseOver ? palette_.text : palette_.muted));
    g.drawText(button.getButtonText(), area, juce::Justification::centred, false);

    if (selected)
    {
        g.setColour(palette_.accent);
        g.fillRect(area.removeFromTop(1));
    }
}

void Theme::drawTabbedButtonBarBackground(juce::TabbedButtonBar& bar, juce::Graphics& g)
{
    g.fillAll(palette_.background);
    g.setColour(palette_.line);
    g.fillRect(0, 0, bar.getWidth(), 1);
}

void Theme::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver,
                                       bool)
{
    g.setColour(palette_.background);
    g.fillRect(x, y, width, height);

    juce::Rectangle<int> thumb;
    if (isScrollbarVertical)
        thumb = { x + 2, thumbStartPosition, width - 4, thumbSize };
    else
        thumb = { thumbStartPosition, y + 2, thumbSize, height - 4 };

    g.setColour(isMouseOver ? palette_.muted : palette_.hover);
    g.fillRoundedRectangle(thumb.toFloat(), 2.0f);
}

void Theme::drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& header)
{
    g.fillAll(palette_.surface);
    g.setColour(palette_.line);
    g.fillRect(0, header.getHeight() - 1, header.getWidth(), 1);
}

void Theme::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height)
{
    g.fillAll(palette_.raised);
    g.setColour(palette_.line);
    g.drawRect(0, 0, width, height);
    g.setColour(palette_.text);
    g.setFont(uiFont(13.0f));
    g.drawFittedText(text, 6, 0, width - 12, height, juce::Justification::centredLeft, 3);
}

void Theme::drawGroupComponentOutline(juce::Graphics& g, int width, int, const juce::String& text,
                                      const juce::Justification&, juce::GroupComponent&)
{
    g.setFont(uiFont(13.0f, true));
    g.setColour(palette_.text);
    g.drawText(text, 0, 0, width, 20, juce::Justification::centredLeft);
    g.setColour(palette_.line);
    g.fillRect(0, 22, width, 1);
}

} // namespace toanjam
