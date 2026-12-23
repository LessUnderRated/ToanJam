#pragma once

#include <JuceHeader.h>

namespace toanjam
{

struct Palette
{
    juce::Colour background; // canvas behind everything
    juce::Colour surface;    // toolbars and panels
    juce::Colour raised;     // controls
    juce::Colour hover;
    juce::Colour line;
    juce::Colour muted;
    juce::Colour text;
    juce::Colour accent;
    juce::Colour onAccent;
    juce::Colour record;
    juce::Colour highlight = defaultHighlight(); // what was played, soloed channels
    juce::Colour mute = defaultMute();           // muted channels, MIDI

    static juce::Colour defaultAccent() { return juce::Colour(0xff1fcfa8); } // turquoise green
    static juce::Colour defaultHighlight() { return juce::Colour(0xfffdd31b); } // yellow, also the colour of a track that has none of its own
    static juce::Colour defaultMute() { return juce::Colour(0xffe5873d); } // orange

    static juce::Colour inkOn(juce::Colour surface); // for writing
    juce::Colour ofTrack(juce::uint32 argb) const;

    static Palette dark();
    static Palette light();
    // Shades the colour until it stands out from this palette's background.
    void setAccent(juce::Colour colour);
};

class Theme final : public juce::LookAndFeel_V4
{
public:
    explicit Theme(bool dark = true);

    void setDark(bool dark);
    bool isDark() const { return dark_; }
    void setHighlight(juce::Colour colour);
    void setMute(juce::Colour colour);
    void setAccent(juce::Colour colour);
    juce::Colour accent() const { return accent_; } // as chosen, before it was fitted to the palette
    const Palette& palette() const { return palette_; }

    // The palette of the Theme a component is using, or the dark one outside the app.
    static const Palette& of(const juce::Component& component);
    static juce::Font uiFont(float size, bool bold = false);

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;

    int getDefaultMenuBarHeight() override;
    int getSliderThumbRadius(juce::Slider&) override;
    int getTabButtonOverlap(int tabDepth) override;
    int getTabButtonSpaceAroundImage() override;
    int getDefaultScrollbarWidth() override;

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool shouldDrawButtonAsHighlighted,
                          bool shouldDrawButtonAsDown) override;
    void drawTickBox(juce::Graphics&, juce::Component&, float x, float y, float w, float h, bool ticked,
                     bool isEnabled, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                      int buttonW, int buttonH, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;

    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                          float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;

    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int standardHeight, int& width, int& height) override;
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                           const juce::Drawable* icon, const juce::Colour* textColour) override;
    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    void drawMenuBarBackground(juce::Graphics&, int width, int height, bool isMouseOverBar,
                               juce::MenuBarComponent&) override;
    void drawMenuBarItem(juce::Graphics&, int width, int height, int itemIndex, const juce::String& itemText,
                         bool isMouseOverItem, bool isMenuOpen, bool isMouseOverBar,
                         juce::MenuBarComponent&) override;

    void drawTabButton(juce::TabBarButton&, juce::Graphics&, bool isMouseOver, bool isMouseDown) override;
    void drawTabbedButtonBarBackground(juce::TabbedButtonBar&, juce::Graphics&) override;

    void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height,
                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver,
                       bool isMouseDown) override;

    void drawTableHeaderBackground(juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTooltip(juce::Graphics&, const juce::String& text, int width, int height) override;
    void drawGroupComponentOutline(juce::Graphics&, int width, int height, const juce::String& text,
                                   const juce::Justification&, juce::GroupComponent&) override;

private:
    void applyColours();

    bool dark_ = true;
    juce::Colour accent_ = Palette::defaultAccent();
    juce::Colour highlight_ = Palette::defaultHighlight();
    juce::Colour mute_ = Palette::defaultMute();
    Palette palette_;
};

} // namespace toanjam
