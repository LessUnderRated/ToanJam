#include "editor/EditorPanels.h"

namespace toanjam
{

namespace
{
constexpr int kPadding = 10;
constexpr int kRow = 30;
constexpr int kHeading = 18;

std::vector<PaletteButton*> pointers(const std::vector<std::unique_ptr<PaletteButton>>& buttons)
{
    std::vector<PaletteButton*> result;
    for (const auto& button : buttons)
        result.push_back(button.get());
    return result;
}

void drawHeading(juce::Graphics& g, const juce::Component& owner, const juce::String& text, int y)
{
    g.setColour(Theme::of(owner).muted);
    g.setFont(Theme::uiFont(11.5f));
    g.drawText(text, kPadding, y, owner.getWidth() - kPadding * 2, kHeading, juce::Justification::centredLeft);
}
} // namespace

void layOutSegments(juce::Rectangle<int> row, const std::vector<PaletteButton*>& buttons)
{
    const auto count = static_cast<int>(buttons.size());
    for (int i = 0; i < count; ++i)
    {
        const auto left = row.getX() + row.getWidth() * i / count, right = row.getX() + row.getWidth() * (i + 1) / count;
        buttons[static_cast<std::size_t>(i)]->setBounds(left, row.getY(), right - left, row.getHeight());
        buttons[static_cast<std::size_t>(i)]->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0)
                                                                | (i + 1 < count ? juce::Button::ConnectedOnRight : 0));
    }
}

Stepper::Stepper(int minimum, int maximum, int value)
    : minimum_(minimum), maximum_(maximum), value_(juce::jlimit(minimum, maximum, value))
{
    less_.onClick = [this] { setValue(value_ - 1, true); };
    more_.onClick = [this] { setValue(value_ + 1, true); };
    less_.setRepeatSpeed(400, 80);
    more_.setRepeatSpeed(400, 80);
    less_.setConnectedEdges(juce::Button::ConnectedOnRight);
    more_.setConnectedEdges(juce::Button::ConnectedOnLeft);
    addAndMakeVisible(less_);
    addAndMakeVisible(more_);
}

void Stepper::setValue(int value, bool notify)
{
    value = juce::jlimit(minimum_, maximum_, value);
    if (value == value_)
        return;
    value_ = value;
    repaint();
    if (notify && onChange)
        onChange(value_);
}

void Stepper::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.setColour(palette.raised.withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f));
    g.fillRect(getLocalBounds().withTrimmedLeft(less_.getWidth()).withTrimmedRight(more_.getWidth() + 1));
    g.setColour(palette.text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.4f));
    g.setFont(Theme::uiFont(13.0f));
    g.drawText(describe ? describe(value_) : juce::String(value_), getLocalBounds().reduced(less_.getWidth(), 0),
               juce::Justification::centred);
}

void Stepper::resized()
{
    const auto width = juce::jmin(26, getWidth() / 3);
    less_.setBounds(0, 0, width, getHeight());
    more_.setBounds(getWidth() - width, 0, width, getHeight());
}

void Stepper::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (isEnabled() && std::abs(wheel.deltaY) > 0.001f)
        setValue(value_ + (wheel.deltaY > 0.0f ? 1 : -1), true);
}

TextPrompt::TextPrompt(const juce::String& title, const juce::String& initial, const juce::String& allowedCharacters)
    : title_(title)
{
    editor_.setFont(Theme::uiFont(14.0f));
    editor_.setText(initial, false);
    if (allowedCharacters.isNotEmpty())
        editor_.setInputRestrictions(12, allowedCharacters);
    editor_.setSelectAllWhenFocused(true);
    editor_.onReturnKey = [this] { accept(); };
    ok_.onClick = [this] { accept(); };
    addAndMakeVisible(editor_);
    addAndMakeVisible(ok_);
    setSize(280, kPadding + kHeading + 4 + kRow + kPadding);
}

void TextPrompt::accept()
{
    const auto text = editor_.getText();
    const auto callback = onAccept;
    // Closing the call-out deletes this form.
    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
        box->dismiss();
    if (callback)
        callback(text);
}

void TextPrompt::paint(juce::Graphics& g)
{
    drawHeading(g, *this, title_, kPadding);
}

void TextPrompt::resized()
{
    auto row = getLocalBounds().reduced(kPadding).removeFromBottom(kRow);
    ok_.setBounds(row.removeFromRight(64));
    row.removeFromRight(6);
    editor_.setBounds(row);
    editor_.setIndents(8, (kRow - 18) / 2);
}

void TextPrompt::visibilityChanged()
{
    if (isShowing())
        editor_.grabKeyboardFocus();
}

void TextPrompt::parentHierarchyChanged()
{
    visibilityChanged();
}

TimeSignaturePanel::TimeSignaturePanel(int numerator, int denominator)
    : numerator_(numerator), denominator_(denominator), upper_(1, 32, numerator), lower_(0, 5, 0)
{
    static constexpr std::pair<int, int> usual[] { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 },
                                                   { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
    for (const auto [n, d] : usual)
    {
        auto button = std::make_unique<PaletteButton>(juce::String(n) + "/" + juce::String(d));
        button->onClick = [this, n = n, d = d] { choose(n, d); };
        button->isOn = [this, n = n, d = d] { return numerator_ == n && denominator_ == d; };
        button->refresh();
        addAndMakeVisible(*button);
        common_.push_back(std::move(button));
    }
    lower_.describe = [](int power) { return juce::String(1 << power); };
    lower_.setValue(juce::roundToInt(std::log2(juce::jmax(1, denominator))), false);
    upper_.onChange = [this](int value) { choose(value, denominator_); };
    lower_.onChange = [this](int power) { choose(numerator_, 1 << power); };
    addAndMakeVisible(upper_);
    addAndMakeVisible(lower_);
    setSize(300, kPadding * 2 + kRow * 2 + 6 + kHeading + 8 + kRow);
}

void TimeSignaturePanel::choose(int numerator, int denominator)
{
    numerator_ = numerator;
    denominator_ = denominator;
    upper_.setValue(numerator, false);
    lower_.setValue(juce::roundToInt(std::log2(denominator)), false);
    for (auto& button : common_)
        button->refresh();
    if (onChange)
        onChange(numerator, denominator);
}

void TimeSignaturePanel::paint(juce::Graphics& g)
{
    drawHeading(g, *this, "Any other", kPadding + kRow * 2 + 12);
    g.setColour(Theme::of(*this).muted);
    g.setFont(Theme::uiFont(16.0f));
    g.drawText("/", getLocalBounds().reduced(kPadding).removeFromBottom(kRow), juce::Justification::centred);
}

void TimeSignaturePanel::resized()
{
    auto area = getLocalBounds().reduced(kPadding);
    const auto all = pointers(common_);
    layOutSegments(area.removeFromTop(kRow), { all.begin(), all.begin() + 6 });
    area.removeFromTop(6);
    layOutSegments(area.removeFromTop(kRow), { all.begin() + 6, all.end() });
    auto row = area.removeFromBottom(kRow);
    upper_.setBounds(row.removeFromLeft((row.getWidth() - 20) / 2));
    row.removeFromLeft(20);
    lower_.setBounds(row);
}

GracePanel::GracePanel(const std::optional<GraceNote>& grace, int fret)
    : grace_(grace), fret_(0, 36, grace ? grace->fret : juce::jmax(0, fret - 2))
{
    next_.fret = fret_.value();
    if (grace)
        next_ = *grace;
    off_.isOn = [this] { return !grace_; };
    before_.isOn = [this] { return grace_ && !grace_->onBeat; };
    on_.isOn = [this] { return grace_ && grace_->onBeat; };
    plain_.isOn = [this] { return grace_ && !grace_->hammer && grace_->slide == SlideType::none; };
    hammer_.isOn = [this] { return grace_ && grace_->hammer; };
    slide_.isOn = [this] { return grace_ && grace_->slide != SlideType::none; };
    dead_.isOn = [this] { return grace_ && grace_->dead; };

    off_.onClick = [this]
    {
        grace_.reset();
        refresh();
        if (onChange)
            onChange(grace_);
    };
    before_.onClick = [this] { change([](GraceNote& g) { g.onBeat = false; }); };
    on_.onClick = [this] { change([](GraceNote& g) { g.onBeat = true; }); };
    plain_.onClick = [this] { change([](GraceNote& g) { g.hammer = false; g.slide = SlideType::none; }); };
    hammer_.onClick = [this] { change([](GraceNote& g) { g.hammer = true; g.slide = SlideType::none; }); };
    slide_.onClick = [this] { change([](GraceNote& g) { g.hammer = false; g.slide = SlideType::shift; }); };
    dead_.onClick = [this] { change([](GraceNote& g) { g.dead = !g.dead; }); };
    fret_.onChange = [this](int value) { change([value](GraceNote& g) { g.fret = value; }); };
    fret_.describe = [](int value) { return "Fret " + juce::String(value); };
    for (auto* button : { &off_, &before_, &on_, &plain_, &hammer_, &slide_, &dead_ })
        addAndMakeVisible(button);
    addAndMakeVisible(fret_);
    refresh();
    setSize(300, kPadding * 2 + kRow * 3 + 16);
}

void GracePanel::change(const std::function<void(GraceNote&)>& apply)
{
    if (!grace_)
        grace_ = next_;
    apply(*grace_);
    next_ = *grace_;
    refresh();
    if (onChange)
        onChange(grace_);
}

void GracePanel::refresh()
{
    for (auto* button : { &off_, &before_, &on_, &plain_, &hammer_, &slide_, &dead_ })
        button->refresh();
}

void GracePanel::resized()
{
    auto area = getLocalBounds().reduced(kPadding);
    auto top = area.removeFromTop(kRow);
    off_.setBounds(top.removeFromLeft(48));
    top.removeFromLeft(8);
    layOutSegments(top, { &before_, &on_ });
    area.removeFromTop(8);
    layOutSegments(area.removeFromTop(kRow), { &plain_, &hammer_, &slide_ });
    area.removeFromTop(8);
    auto bottom = area.removeFromTop(kRow);
    dead_.setBounds(bottom.removeFromRight(64));
    bottom.removeFromRight(8);
    fret_.setBounds(bottom);
}

TrillPanel::TrillPanel(int fretsAbove, int denominator)
    : frets_(fretsAbove), denominator_(denominator)
{
    for (int frets = 0; frets <= 5; ++frets)
    {
        auto button = std::make_unique<PaletteButton>(frets == 0 ? juce::String("Off") : "+" + juce::String(frets));
        button->onClick = [this, frets] { frets_ = frets; changed(); };
        button->isOn = [this, frets] { return frets_ == frets; };
        addAndMakeVisible(*button);
        intervals_.push_back(std::move(button));
    }
    for (const auto value : { 16, 32, 64 })
    {
        auto button = std::make_unique<PaletteButton>(value == 16 ? "16ths" : value == 32 ? "32nds" : "64ths");
        button->onClick = [this, value] { denominator_ = value; changed(); };
        button->isOn = [this, value] { return denominator_ == value; };
        addAndMakeVisible(*button);
        speeds_.push_back(std::move(button));
    }
    for (auto* row : { &intervals_, &speeds_ })
        for (auto& button : *row)
            button->refresh();
    setSize(280, kPadding * 2 + (kHeading + 4 + kRow) * 2 + 6);
}

void TrillPanel::changed()
{
    for (auto* row : { &intervals_, &speeds_ })
        for (auto& button : *row)
            button->refresh();
    if (onChange)
        onChange(frets_, denominator_);
}

void TrillPanel::paint(juce::Graphics& g)
{
    drawHeading(g, *this, "Frets above the note", kPadding);
    drawHeading(g, *this, "Speed", kPadding + kHeading + 4 + kRow + 6);
}

void TrillPanel::resized()
{
    auto area = getLocalBounds().reduced(kPadding);
    area.removeFromTop(kHeading + 4);
    layOutSegments(area.removeFromTop(kRow), pointers(intervals_));
    area.removeFromTop(6 + kHeading + 4);
    layOutSegments(area.removeFromTop(kRow), pointers(speeds_));
}

} // namespace toanjam
