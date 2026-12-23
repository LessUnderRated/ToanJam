#include "app/BottomDock.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kGripHeight = 5;
constexpr int kMinOpenHeight = 150;
constexpr int kMaxOpenHeight = 420;
}

class BottomDock::Tab final : public juce::Button
{
public:
    explicit Tab(const juce::String& name) : juce::Button(name) {}

    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto& palette = Theme::of(*this);
        const auto on = getToggleState();
        g.setColour(on || highlighted ? palette.text : palette.muted);
        g.setFont(Theme::uiFont(13.0f));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred);
        if (on)
        {
            g.setColour(palette.accent);
            g.fillRect(getLocalBounds().removeFromTop(2).reduced(8, 0));
        }
    }
};

BottomDock::BottomDock()
{
    collapseButton_.onClick = [this] { setOpen(!open_); };
    addAndMakeVisible(collapseButton_);
}

BottomDock::~BottomDock() = default;

void BottomDock::addPage(const juce::String& name, std::unique_ptr<juce::Component> component)
{
    const auto index = numPages();
    Page page { std::make_unique<Tab>(name), std::move(component) };
    page.tab->onClick = [this, index]
    {
        if (open_ && index == current_)
            setOpen(false);
        else
            showPage(index);
    };
    addAndMakeVisible(*page.tab);
    addChildComponent(*page.component);
    pages_.push_back(std::move(page));
    updateVisibility();
    resized();
}

juce::String BottomDock::pageName(int index) const
{
    return pages_[static_cast<std::size_t>(index)].tab->getName();
}

void BottomDock::showPage(int index)
{
    current_ = juce::jlimit(0, juce::jmax(0, numPages() - 1), index);
    setOpen(true);
}

void BottomDock::setOpen(bool open)
{
    open_ = open;
    updateVisibility();
    if (onLayoutChanged)
        onLayoutChanged();
}

void BottomDock::setOpenHeight(int height)
{
    openHeight_ = juce::jlimit(kMinOpenHeight, kMaxOpenHeight, height);
    if (onLayoutChanged)
        onLayoutChanged();
}

void BottomDock::updateVisibility()
{
    for (int i = 0; i < numPages(); ++i)
    {
        auto& page = pages_[static_cast<std::size_t>(i)];
        page.tab->setToggleState(open_ && i == current_, juce::dontSendNotification);
        page.component->setVisible(open_ && i == current_);
    }
    collapseButton_.setIcon(open_ ? Icon::chevronDown : Icon::chevronUp);
}

void BottomDock::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.line);
    g.fillRect(0, 0, getWidth(), 1);
}

void BottomDock::resized()
{
    auto area = getLocalBounds();
    auto tabs = area.removeFromTop(kTabHeight);
    collapseButton_.setBounds(tabs.removeFromRight(36).reduced(4, 3));
    tabs.removeFromLeft(6);
    for (auto& page : pages_)
    {
        const auto width = juce::roundToInt(
            juce::GlyphArrangement::getStringWidth(Theme::uiFont(13.0f), page.tab->getButtonText())) + 26;
        page.tab->setBounds(tabs.removeFromLeft(width).withTrimmedTop(1));
        if (open_)
            page.component->setBounds(area);
    }
}

void BottomDock::mouseMove(const juce::MouseEvent& event)
{
    setMouseCursor(open_ && event.y < kGripHeight ? juce::MouseCursor::UpDownResizeCursor
                                                  : juce::MouseCursor::NormalCursor);
}

void BottomDock::mouseDown(const juce::MouseEvent& event)
{
    resizing_ = open_ && event.y < kGripHeight;
    dragStartHeight_ = openHeight_;
}

void BottomDock::mouseDrag(const juce::MouseEvent& event)
{
    if (resizing_)
        setOpenHeight(dragStartHeight_ - (event.getScreenY() - event.getMouseDownScreenY()));
}

} // namespace toanjam
