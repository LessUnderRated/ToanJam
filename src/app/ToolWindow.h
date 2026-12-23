#pragma once

#include <JuceHeader.h>

#include "app/FileAssociation.h"
#include "app/Theme.h"

namespace toanjam
{

// Floating window for one tool. It stays above the main window, closes with Escape and
// passes other keys on, so playback shortcuts keep working while it is open.
class ToolWindow final : public juce::DocumentWindow
{
public:
    ToolWindow(const juce::String& name, std::unique_ptr<juce::Component> content, juce::KeyListener* shortcuts,
               juce::Component& owner)
        : DocumentWindow(name, Theme::of(owner).surface, closeButton)
    {
        const auto width = content->getWidth();
        const auto height = content->getHeight();
        setUsingNativeTitleBar(true);
        setContentOwned(content.release(), true);
        setResizable(true, false);
        setResizeLimits(width * 2 / 3, height * 2 / 3, width * 2, height * 2);
        centreAroundComponent(&owner, getWidth(), getHeight());
        addKeyListener(shortcuts);
        addToDesktop(getDesktopWindowStyleFlags(), nullptr);
        setAlwaysOnTop(true);
        applyTitleBarTheme(*this, Theme::of(owner).background.getBrightness() < 0.5f);
    }

    void closeButtonPressed() override { setVisible(false); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey)
            return DocumentWindow::keyPressed(key);
        setVisible(false);
        return true;
    }
};

} // namespace toanjam
