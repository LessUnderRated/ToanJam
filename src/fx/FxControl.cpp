#include "fx/FxControl.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kLineHeight = 16;
constexpr int kListHeight = 26;
constexpr int kLargestDial = 76;
} // namespace

class FxControl::Dial final : public juce::Slider
{
public:
    explicit Dial(FxParam param) : param_(param)
    {
        const auto& info = infoFor(param);
        setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        juce::NormalisableRange<double> range(info.low, info.high);
        range.setSkewForCentre(info.centre);
        setNormalisableRange(range);
        setDoubleClickReturnValue(true, info.initial);
        setMouseDragSensitivity(180);
        setTitle(info.name);
        setTooltip(info.help);
        setWantsKeyboardFocus(true);
        textFromValueFunction = [param](double value) { return textFor(param, static_cast<float>(value)); };
        valueFromTextFunction = [param](const juce::String& text) { return static_cast<double>(valueFromText(param, text).value_or(infoFor(param).initial)); };
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const auto size = static_cast<float>(juce::jmin(getWidth(), getHeight()));
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(size, size).reduced(3.0f);
        const auto centre = area.getCentre();
        const auto radius = area.getWidth() * 0.5f;
        constexpr auto sweep = juce::MathConstants<float>::pi * 0.75f;
        const auto angleOf = [&](double value) { return static_cast<float>(valueToProportionOfLength(value) * 2.0 - 1.0) * sweep; };
        const auto angle = angleOf(getValue());
        const auto alpha = isEnabled() ? 1.0f : 0.35f;

        const auto arc = [&](float from, float to, juce::Colour colour)
        {
            juce::Path path;
            path.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from, to, true);
            g.setColour(colour.withMultipliedAlpha(alpha));
            g.strokePath(path, juce::PathStrokeType(size > 48.0f ? 3.5f : 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        arc(-sweep, sweep, palette.line.interpolatedWith(palette.muted, 0.25f));
        // Gains fill from 0 dB, everything else from the left.
        const auto& info = infoFor(param_);
        const auto from = info.low < 0.0f && info.high > 0.0f ? angleOf(0.0) : -sweep;
        if (std::abs(angle - from) > 0.02f)
            arc(juce::jmin(from, angle), juce::jmax(from, angle), palette.accent);

        const auto face = area.reduced(size > 48.0f ? 6.0f : 4.5f);
        g.setColour((isMouseOverOrDragging() ? palette.hover : palette.raised).withMultipliedAlpha(alpha));
        g.fillEllipse(face);
        if (hasKeyboardFocus(false))
        {
            g.setColour(palette.accent);
            g.drawEllipse(face, 1.5f);
        }
        g.setColour(palette.text.withMultipliedAlpha(alpha));
        g.drawLine({ centre.getPointOnCircumference(radius * 0.3f, angle), centre.getPointOnCircumference(face.getWidth() * 0.5f - 2.0f, angle) }, 2.0f);
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    const FxParam param_;
};

class FxControl::ValueLabel final : public juce::Label
{
public:
    ValueLabel()
    {
        setEditable(true, true, false);
        setMinimumHorizontalScale(0.85f);
        setBorderSize({});
        setTooltip("Click to type a value");
    }

    juce::TextEditor* createEditorComponent() override
    {
        auto* field = juce::Label::createEditorComponent();
        field->setJustification(getJustificationType());
        return field;
    }
};

FxControl::FxControl(FxSession& session, FxParam param) : session_(session), param_(param)
{
    const auto& info = infoFor(param);
    if (info.isChoice())
    {
        list_ = std::make_unique<juce::ComboBox>();
        for (std::size_t i = 0; i < info.choices.size(); ++i)
            list_->addItem(info.choices[i], static_cast<int>(i) + 1);
        list_->setTitle(info.name);
        list_->setTooltip(info.help);
        list_->setScrollWheelEnabled(true);
        list_->onChange = [this] { session_.set(param_, static_cast<float>(list_->getSelectedItemIndex())); };
        addAndMakeVisible(*list_);
    }
    else
    {
        dial_ = std::make_unique<Dial>(param);
        value_ = std::make_unique<ValueLabel>();
        dial_->onValueChange = [this] { session_.set(param_, static_cast<float>(dial_->getValue())); };
        value_->onTextChange = [this]
        {
            if (const auto typed = valueFromText(param_, value_->getText()))
                session_.set(param_, *typed);
            refresh();
        };
        addAndMakeVisible(*dial_);
        addAndMakeVisible(*value_);
    }
    refresh();
}

FxControl::~FxControl() = default;

int FxControl::widthFor(FxParam param, int height)
{
    if (infoFor(param).isChoice())
        return 136;
    if (height < kStackedHeight)
        return 112;
    return juce::jlimit(72, 112, height - 8);
}

void FxControl::refresh()
{
    const auto value = session_.settings()[param_];
    const auto used = hasEffect(param_, session_.settings());
    if (used != isEnabled())
    {
        setEnabled(used);
        repaint();
    }
    if (list_ != nullptr)
    {
        list_->setSelectedItemIndex(juce::roundToInt(value), juce::dontSendNotification);
        return;
    }
    dial_->setValue(value, juce::dontSendNotification);
    value_->setText(textFor(param_, value), juce::dontSendNotification);
}

void FxControl::resized()
{
    auto area = getLocalBounds();
    const auto stacked = getHeight() >= kStackedHeight;
    if (list_ != nullptr)
    {
        // The list stands where the dials beside it have their middle.
        area.reduce(4, 0);
        if (stacked)
        {
            const auto dials = area.withTrimmedBottom(2 * kLineHeight);
            const auto dialHeight = juce::jmin(kLargestDial, dials.getHeight());
            list_->setBounds(dials.withSizeKeepingCentre(area.getWidth(), juce::jmin(kListHeight, dialHeight)));
            name_ = list_->getBounds().translated(0, list_->getHeight() + 2).withHeight(kLineHeight);
        }
        else
        {
            const auto block = area.withSizeKeepingCentre(area.getWidth(), juce::jmin(kListHeight + kLineHeight, area.getHeight()));
            name_ = block.withHeight(kLineHeight);
            list_->setBounds(block.withTrimmedTop(kLineHeight));
        }
        return;
    }

    if (stacked)
    {
        const auto size = juce::jmin(kLargestDial, area.getHeight() - 2 * kLineHeight, area.getWidth());
        auto block = area.withSizeKeepingCentre(area.getWidth(), size + 2 * kLineHeight);
        dial_->setBounds(block.removeFromTop(size).withSizeKeepingCentre(size, size));
        name_ = block.removeFromTop(kLineHeight);
        value_->setBounds(block.withSizeKeepingCentre(juce::jmin(72, block.getWidth()), kLineHeight));
        value_->setJustificationType(juce::Justification::centred);
    }
    else
    {
        const auto size = juce::jmin(40, area.getHeight());
        dial_->setBounds(area.removeFromLeft(size + 2).withSizeKeepingCentre(size, size));
        area.removeFromLeft(6);
        const auto text = area.withSizeKeepingCentre(area.getWidth(), 2 * kLineHeight);
        name_ = text.withHeight(kLineHeight);
        value_->setBounds(text.withTrimmedTop(kLineHeight));
        value_->setJustificationType(juce::Justification::centredLeft);
    }
    value_->setFont(Theme::uiFont(12.0f));
}

void FxControl::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto beside = getHeight() < kStackedHeight;
    g.setColour(palette.muted.withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
    g.setFont(Theme::uiFont(11.5f));
    g.drawText(infoFor(param_).name, name_, beside ? juce::Justification::centredLeft : juce::Justification::centred, false);
}

} // namespace toanjam
