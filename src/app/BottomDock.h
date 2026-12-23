#pragma once

#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "app/Icons.h"

namespace toanjam
{

// Tabbed strip of modules at the bottom of the window. Drag the top edge to resize,
// click the open tab or the chevron to collapse it.
class BottomDock final : public juce::Component
{
public:
    static constexpr int kTabHeight = 30;

    BottomDock();
    ~BottomDock() override;

    void addPage(const juce::String& name, std::unique_ptr<juce::Component> page);
    void showPage(int index);
    int currentPage() const { return current_; }
    int numPages() const { return static_cast<int>(pages_.size()); }
    juce::String pageName(int index) const;

    void setOpen(bool open);
    bool isOpen() const { return open_; }
    void setOpenHeight(int height);
    int openHeight() const { return openHeight_; }
    int preferredHeight() const { return open_ ? openHeight_ : kTabHeight; }

    std::function<void()> onLayoutChanged;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;

private:
    class Tab;
    struct Page
    {
        std::unique_ptr<Tab> tab;
        std::unique_ptr<juce::Component> component;
    };

    void updateVisibility();

    std::vector<Page> pages_;
    IconButton collapseButton_ { Icon::chevronDown, "Collapse the panel" };
    int current_ = 0;
    int openHeight_ = 210;
    int dragStartHeight_ = 0;
    bool open_ = true;
    bool resizing_ = false;
};

} // namespace toanjam
