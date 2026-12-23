#include "editor/PaletteComponent.h"

namespace toanjam
{

namespace
{
constexpr int kTabHeight = 34;

juce::CommandID commandFor(EditorController::Dialog dialog)
{
    using Dialog = EditorController::Dialog;
    switch (dialog)
    {
        case Dialog::text: return beatText;
        case Dialog::chord: return beatChord;
        case Dialog::bend: return noteBend;
        case Dialog::tremoloBar: return noteTremoloBar;
        case Dialog::grace: return noteGrace;
        case Dialog::trill: return noteTrill;
        case Dialog::tempo: return measureTempo;
        case Dialog::timeSignature: return measureTime;
        case Dialog::keySignature: return measureKey;
        case Dialog::label: return labelEdit;
        case Dialog::trackProperties:
        case Dialog::newTrack: break;
    }
    return 0;
}
} // namespace

PaletteComponent::PaletteComponent(EditorController& controller, EditorCommands& commands)
{
    pages_[0] = makeMeasurePage(controller, commands);
    pages_[1] = makeBeatPage(controller, commands);
    pages_[2] = makeNotePage(controller, commands);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(8);
    addAndMakeVisible(viewport_);
    showPage(Page::note);
}

PaletteComponent::~PaletteComponent()
{
    viewport_.setViewedComponent(nullptr, false);
}

void PaletteComponent::showPage(Page page)
{
    page_ = page;
    auto& shown = *pages_[static_cast<int>(page)];
    shown.refresh();
    viewport_.setViewedComponent(&shown, false);
    resized();
    repaint();
}

void PaletteComponent::refresh()
{
    pages_[static_cast<int>(page_)]->refresh();
}

juce::Component* PaletteComponent::anchorFor(EditorController::Dialog dialog) const
{
    auto* button = pages_[static_cast<int>(page_)]->buttonFor(commandFor(dialog));
    return button != nullptr && button->isShowing() ? button : nullptr;
}

juce::Rectangle<int> PaletteComponent::tabArea(int index) const
{
    const auto width = getWidth() / 3;
    return { index * width, 0, width, kTabHeight };
}

void PaletteComponent::mouseDown(const juce::MouseEvent& e)
{
    for (int i = 0; i < 3; ++i)
        if (tabArea(i).contains(e.getPosition()))
            showPage(static_cast<Page>(i));
}

void PaletteComponent::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.line);
    g.fillRect(0, kTabHeight - 1, getWidth(), 1);
    g.fillRect(0, 0, 1, getHeight());

    static constexpr const char* names[] { "Measure", "Beat", "Note" };
    for (int i = 0; i < 3; ++i)
    {
        const auto active = i == static_cast<int>(page_);
        g.setColour(active ? palette.text : palette.muted);
        g.setFont(Theme::uiFont(13.0f, active));
        g.drawText(names[i], tabArea(i), juce::Justification::centred);
        if (active)
        {
            g.setColour(palette.accent);
            g.fillRect(tabArea(i).removeFromBottom(2));
        }
    }
}

void PaletteComponent::resized()
{
    viewport_.setBounds(getLocalBounds().withTrimmedTop(kTabHeight).withTrimmedLeft(1));
    auto& shown = *pages_[static_cast<int>(page_)];
    const auto fullWidth = viewport_.getWidth();
    const auto height = shown.contentHeight();
    shown.setSize(height > viewport_.getHeight() ? fullWidth - 8 : fullWidth, height);
}

} // namespace toanjam
