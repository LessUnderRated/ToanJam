#pragma once

#include "editor/EditorCommands.h"
#include "editor/EditorPanels.h"

namespace toanjam
{

// A column of palette controls, each bound to an editor command.
class PalettePage : public juce::Component
{
public:
    PalettePage(EditorController& controller, EditorCommands& commands);

    virtual void refresh();
    int contentHeight();
    // The button that asks for something, so its form can point at it.
    PaletteButton* buttonFor(juce::CommandID id) const;

    void paint(juce::Graphics& g) override;
    void resized() override;

protected:
    PaletteButton& command(juce::CommandID id, const juce::String& text);
    PaletteButton& glyph(juce::CommandID id, char32_t code, float pixelsPerSpace);
    // Opens one of the menus' submenus; lit while any of its choices but the first is on.
    PaletteButton& choices(const juce::String& text, CommandMenu menu, const juce::String& submenu);
    PaletteButton& action(const juce::String& text, std::function<void()> onClick);

    void section(const juce::String& title);
    void row(const std::vector<PaletteButton*>& buttons, int height = 30);
    void value(const juce::String& label, PaletteButton& button);
    void block(juce::Component& component, int height);

    EditorController& controller_;
    EditorCommands& commands_;

private:
    struct Row
    {
        juce::String title; // of a section, or the label of a value
        std::vector<PaletteButton*> buttons;
        juce::Component* component = nullptr;
        int height = 0;
        int y = 0;
    };

    PaletteButton& own(std::unique_ptr<PaletteButton> button);

    std::vector<std::unique_ptr<PaletteButton>> buttons_;
    std::map<juce::CommandID, PaletteButton*> byCommand_;
    std::vector<Row> rows_;
};

} // namespace toanjam
