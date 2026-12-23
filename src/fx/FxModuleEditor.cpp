#include "fx/FxModuleEditor.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kGap = 4;
constexpr int kHeadingWidth = 176;
constexpr int kTallHeight = 190; // from here on the picture goes on top
constexpr int kControlRow = 118;
constexpr int kLoadWidth = 104;
} // namespace

FxModuleEditor::FxModuleEditor(FxSession& session) : session_(session)
{
    load_.onClick = [this]
    {
        if (onLoadImpulse)
            onLoadImpulse();
    };
    addChildComponent(load_);
    addChildComponent(picture_);
    show(FxModule::amp);
}

void FxModuleEditor::show(FxModule module)
{
    if (module != module_ || controls_.empty())
    {
        module_ = module;
        controls_.clear();
        for (const auto param : paramsOf(module))
            addAndMakeVisible(*controls_.emplace_back(std::make_unique<FxControl>(session_, param)));
        load_.setVisible(module == FxModule::cabinet);
        resized();
    }
    refresh();
}

void FxModuleEditor::refresh()
{
    for (auto& control : controls_)
        control->refresh();
    const auto& settings = session_.settings();
    load_.setTooltip(session_.chain()->isImpulseMissing()
                         ? settings.cabinetFile + " is not there any more, so a built-in cabinet plays instead. Load it again"
                         : juce::String("Use an impulse response of your own (a WAV file). You can also drop one here"));
    picture_.show(module_, settings, bpm_, session_.library().impulseFolder().getChildFile(settings.cabinetFile));
    repaint();
}

void FxModuleEditor::setBpm(double bpm)
{
    if (std::exchange(bpm_, bpm) != bpm)
        refresh();
}

void FxModuleEditor::resized()
{
    auto area = getLocalBounds();
    const auto tall = area.getHeight() >= kTallHeight;
    heading_ = {};
    auto picture = juce::Rectangle<int>();
    if (tall)
    {
        auto top = area.removeFromTop(juce::jmax(area.getHeight() - kControlRow, area.getHeight() / 2)).withTrimmedBottom(8);
        heading_ = top.removeFromLeft(kHeadingWidth);
        picture = top;
    }

    const auto rowHeight = area.getHeight();
    auto wanted = module_ == FxModule::cabinet ? kLoadWidth + kGap : 0;
    for (const auto& control : controls_)
        wanted += FxControl::widthFor(control->param(), rowHeight) + kGap;

    if (!tall && rowHeight >= FxControl::kStackedHeight)
    {
        // The controls come first; the picture and then the heading take what is left.
        auto spare = area.getWidth() - wanted;
        if (spare >= 160)
        {
            picture = area.removeFromRight(juce::jmin(spare - kGap * 2, rowHeight * 4, 420));
            area.removeFromRight(kGap * 2);
            spare -= picture.getWidth() + kGap * 2;
        }
        if (spare >= kHeadingWidth)
            heading_ = area.removeFromLeft(kHeadingWidth);
    }
    picture_.setVisible(!picture.isEmpty());
    picture_.setBounds(picture);

    const auto shrink = juce::jmin(1.0, static_cast<double>(area.getWidth()) / juce::jmax(1, wanted));
    for (auto& control : controls_)
    {
        const auto width = juce::roundToInt(FxControl::widthFor(control->param(), rowHeight) * shrink);
        control->setBounds(area.removeFromLeft(width));
        area.removeFromLeft(juce::roundToInt(kGap * shrink));
        if (control->param() == FxParam::cabModel)
        {
            const auto column = area.removeFromLeft(kLoadWidth);
            const auto* list = control->getChildComponent(0);
            load_.setBounds(column.getX(), control->getY() + list->getY(), column.getWidth() - 8, list->getHeight());
        }
    }
}

void FxModuleEditor::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    if (!heading_.isEmpty())
    {
        auto area = heading_.withTrimmedRight(16);
        const auto& info = infoFor(module_);
        const auto block = area.withSizeKeepingCentre(area.getWidth(), juce::jmin(area.getHeight(), 76));
        area = getHeight() >= kTallHeight ? area.withTrimmedTop(4) : block;
        g.setColour(palette.text);
        g.setFont(Theme::uiFont(15.0f, true));
        g.drawText(juce::String(info.title) + (session_.settings().isOn(module_) ? "" : " (off)"), area.removeFromTop(22), juce::Justification::centredLeft, false);
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(12.0f));
        g.drawFittedText(info.help, area.withHeight(juce::jmin(area.getHeight(), 54)), juce::Justification::topLeft, 3, 1.0f);
    }
    if (module_ == FxModule::cabinet && session_.settings().choice<CabModel>(FxParam::cabModel) == CabModel::ownFile)
    {
        const auto& file = session_.settings().cabinetFile;
        const auto missing = session_.chain()->isImpulseMissing();
        const auto offset = controls_.front()->getHeight() >= FxControl::kStackedHeight ? load_.getHeight() + 2 : -16; // level with the other names
        g.setColour(missing ? palette.record : palette.muted);
        g.setFont(Theme::uiFont(11.5f));
        g.drawText(file.isEmpty() ? juce::String("No file yet") : missing ? juce::String("File missing") : file,
                   load_.getBounds().translated(0, offset).withHeight(16).withWidth(kLoadWidth), juce::Justification::centredLeft, true);
    }
}

} // namespace toanjam
