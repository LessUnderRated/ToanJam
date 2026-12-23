#include "editor/CurveEditor.h"

#include <algorithm>

#include "scoreview/BendCurve.h"

namespace toanjam
{

namespace
{
constexpr int kColumns = 12;        // time grid
constexpr float kPitchStep = 0.5f;  // quarter tones, in semitones
constexpr int kLabelWidth = 34;

struct Preset
{
    const char* name;
    std::vector<CurvePoint> shape; // 1 = the chosen amount
};

const std::vector<Preset>& presetsFor(CurveEditor::Kind kind)
{
    static const std::vector<Preset> bends {
        { "Bend", { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 1.0f } } },
        { "Bend and release", { { 0.0f, 0.0f }, { 0.25f, 1.0f }, { 0.5f, 1.0f }, { 0.75f, 0.0f }, { 1.0f, 0.0f } } },
        { "Bend, release, bend", { { 0.0f, 0.0f }, { 0.17f, 1.0f }, { 0.33f, 1.0f }, { 0.5f, 0.0f }, { 0.67f, 0.0f }, { 0.83f, 1.0f }, { 1.0f, 1.0f } } },
        { "Pre-bend", { { 0.0f, 1.0f }, { 1.0f, 1.0f } } },
        { "Pre-bend and release", { { 0.0f, 1.0f }, { 0.42f, 1.0f }, { 0.75f, 0.0f }, { 1.0f, 0.0f } } },
    };
    static const std::vector<Preset> bars {
        { "Dip", { { 0.0f, 0.0f }, { 0.5f, -1.0f }, { 1.0f, 0.0f } } },
        { "Dive", { { 0.0f, 0.0f }, { 0.75f, -1.0f }, { 1.0f, -1.0f } } },
        { "Scoop up to pitch", { { 0.0f, -1.0f }, { 0.75f, 0.0f }, { 1.0f, 0.0f } } },
        { "Raise and return", { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } } },
        { "Hold low, then return", { { 0.0f, 0.0f }, { 0.17f, -1.0f }, { 0.75f, -1.0f }, { 1.0f, 0.0f } } },
    };
    return kind == CurveEditor::Kind::bend ? bends : bars;
}

void drawShape(juce::Graphics& g, juce::Rectangle<float> area, const std::vector<CurvePoint>& shape)
{
    auto low = 0.0f, high = 0.0f;
    for (const auto& point : shape)
    {
        low = juce::jmin(low, point.semitones);
        high = juce::jmax(high, point.semitones);
    }
    const auto box = area.reduced(7.0f, 7.0f);
    juce::Path line;
    for (std::size_t i = 0; i < shape.size(); ++i)
    {
        const juce::Point<float> at(box.getX() + box.getWidth() * shape[i].position,
                                    box.getBottom() - box.getHeight() * (shape[i].semitones - low) / juce::jmax(0.1f, high - low));
        i == 0 ? line.startNewSubPath(at) : line.lineTo(at);
    }
    g.strokePath(line, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace

CurveEditor::CurveEditor(Kind kind, std::vector<CurvePoint> curve)
    : kind_(kind), curve_(std::move(curve))
{
    if (kind == Kind::tremoloBar)
    {
        lowest_ = -10.0f;
        highest_ = 4.0f;
    }

    for (const auto& preset : presetsFor(kind))
    {
        auto button = std::make_unique<PaletteButton>();
        button->setTooltip(preset.name);
        button->setDrawing([&preset](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour) { drawShape(g, area, preset.shape); });
        button->onClick = [this, &preset]
        {
            const auto size = curve_.empty() ? 2.0f : juce::jmax(kPitchStep, amount());
            curve_ = preset.shape;
            for (auto& point : curve_)
                point.semitones = juce::jlimit(lowest_, highest_, point.semitones * size);
            changed();
        };
        addAndMakeVisible(*button);
        presets_.push_back(std::move(button));
    }
    const auto sizes = kind == Kind::bend ? std::vector<float> { 0.5f, 1.0f, 2.0f, 3.0f, 4.0f } : std::vector<float> { 1.0f, 2.0f, 4.0f, 6.0f, 10.0f };
    for (const auto size : sizes)
    {
        const auto wholeTone = kind == Kind::tremoloBar && juce::approximatelyEqual(size, 2.0f);
        auto button = std::make_unique<PaletteButton>(wholeTone ? juce::String("1") : bendAmount(size));
        button->onClick = [this, size] { setAmount(size); };
        button->isOn = [this, size] { return !curve_.empty() && std::abs(amount() - size) < 0.1f; };
        addAndMakeVisible(*button);
        amounts_.push_back(std::move(button));
    }
    off_.isOn = [this] { return curve_.empty(); };
    off_.onClick = [this] { curve_.clear(); changed(); };
    addAndMakeVisible(off_);
    for (auto* row : { &presets_, &amounts_ })
        for (std::size_t i = 0; i < row->size(); ++i)
            (*row)[i]->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0)
                                         | (i + 1 < row->size() ? juce::Button::ConnectedOnRight : 0));
    for (auto& button : amounts_)
        button->refresh();
    off_.refresh();
    setSize(320, 292);
}

float CurveEditor::amount() const
{
    auto size = 0.0f;
    for (const auto& point : curve_)
        size = juce::jmax(size, std::abs(point.semitones));
    return size;
}

void CurveEditor::setAmount(float semitones)
{
    const auto size = amount();
    if (size < 0.1f)
    {
        curve_ = presetsFor(kind_).front().shape;
        for (auto& point : curve_)
            point.semitones *= semitones;
    }
    else
    {
        for (auto& point : curve_)
            point.semitones = juce::jlimit(lowest_, highest_, std::round(point.semitones * semitones / size / kPitchStep) * kPitchStep);
    }
    changed();
}

void CurveEditor::changed()
{
    for (auto& button : amounts_)
        button->refresh();
    off_.refresh();
    repaint();
    if (onChange)
        onChange(curve_);
}

juce::Rectangle<float> CurveEditor::graph() const
{
    return getLocalBounds().withTrimmedTop(46).withTrimmedBottom(42).withTrimmedLeft(kLabelWidth).withTrimmedRight(12)
        .reduced(0, 8).toFloat();
}

juce::Point<float> CurveEditor::toGraph(const CurvePoint& point) const
{
    const auto area = graph();
    return { area.getX() + area.getWidth() * point.position,
             area.getBottom() - area.getHeight() * (point.semitones - lowest_) / (highest_ - lowest_) };
}

CurvePoint CurveEditor::fromGraph(juce::Point<float> position) const
{
    const auto area = graph();
    const auto x = (position.x - area.getX()) / area.getWidth();
    const auto y = lowest_ + (area.getBottom() - position.y) / area.getHeight() * (highest_ - lowest_);
    return { juce::jlimit(0.0f, 1.0f, std::round(x * kColumns) / kColumns),
             juce::jlimit(lowest_, highest_, std::round(y / kPitchStep) * kPitchStep) };
}

int CurveEditor::pointNear(juce::Point<float> position) const
{
    auto best = -1;
    auto distance = 10.0f;
    for (std::size_t i = 0; i < curve_.size(); ++i)
        if (const auto d = toGraph(curve_[i]).getDistanceFrom(position); d < distance)
        {
            distance = d;
            best = static_cast<int>(i);
        }
    return best;
}

void CurveEditor::mouseDown(const juce::MouseEvent& e)
{
    dragged_ = -1;
    if (!graph().expanded(10.0f).contains(e.position))
        return;
    dragged_ = pointNear(e.position);
    if (dragged_ >= 0)
        return;

    const auto added = fromGraph(e.position);
    if (curve_.empty())
        curve_ = { { 0.0f, 0.0f }, { 1.0f, 0.0f } };
    const auto it = std::find_if(curve_.begin(), curve_.end(), [&](const CurvePoint& p) { return p.position >= added.position - 0.01f; });
    dragged_ = static_cast<int>(it - curve_.begin());
    if (it != curve_.end() && std::abs(it->position - added.position) < 0.01f)
        *it = added;
    else
        curve_.insert(it, added);
    changed();
}

void CurveEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (dragged_ < 0)
        return;
    auto point = fromGraph(e.position);
    const auto index = static_cast<std::size_t>(dragged_);
    // The ends stay at the start and end of the note, the rest between their neighbours.
    if (index == 0 || index + 1 == curve_.size())
        point.position = curve_[index].position;
    else
        point.position = juce::jlimit(curve_[index - 1].position + 1.0f / kColumns, curve_[index + 1].position - 1.0f / kColumns, point.position);
    if (juce::approximatelyEqual(point.position, curve_[index].position) && juce::approximatelyEqual(point.semitones, curve_[index].semitones))
        return;
    curve_[index] = point;
    changed();
}

void CurveEditor::mouseUp(const juce::MouseEvent&)
{
    dragged_ = -1;
}

void CurveEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto index = pointNear(e.position);
    if (index <= 0 || index + 1 >= static_cast<int>(curve_.size()))
        return;
    curve_.erase(curve_.begin() + index);
    dragged_ = -1;
    changed();
}

void CurveEditor::mouseMove(const juce::MouseEvent& e)
{
    if (const auto near = pointNear(e.position); near != hovered_)
    {
        hovered_ = near;
        repaint();
    }
}

void CurveEditor::resized()
{
    auto area = getLocalBounds().reduced(8, 6);
    const auto spread = [](juce::Rectangle<int> row, const std::vector<std::unique_ptr<PaletteButton>>& buttons)
    {
        const auto count = static_cast<int>(buttons.size());
        for (int i = 0; i < count; ++i)
            buttons[static_cast<std::size_t>(i)]->setBounds(row.getX() + row.getWidth() * i / count, row.getY(),
                                                            row.getWidth() / count - 1, row.getHeight());
    };
    spread(area.removeFromTop(38), presets_);
    auto bottom = area.removeFromBottom(30);
    off_.setBounds(bottom.removeFromRight(56));
    bottom.removeFromRight(8);
    spread(bottom, amounts_);
}

void CurveEditor::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto area = graph();
    g.setColour(palette.background);
    g.fillRoundedRectangle(area.expanded(6.0f), 4.0f);

    g.setFont(Theme::uiFont(10.5f));
    for (auto pitch = std::ceil(lowest_); pitch <= highest_; pitch += 1.0f)
    {
        const auto y = toGraph({ 0.0f, pitch }).y;
        const auto whole = std::fmod(std::abs(pitch), 2.0f) < 0.1f;
        g.setColour(pitch == 0.0f ? palette.muted : palette.line.withMultipliedAlpha(whole ? 1.0f : 0.5f));
        g.fillRect(area.getX(), std::round(y), area.getWidth(), 1.0f);
        if (!whole || (kind_ == Kind::tremoloBar && std::fmod(std::abs(pitch), 4.0f) > 0.1f && pitch != 2.0f))
            continue;
        const auto tones = juce::roundToInt(pitch / 2.0f);
        g.setColour(palette.muted);
        g.drawText(tones == 0 ? juce::String("0") : juce::String(tones), 0, juce::roundToInt(y) - 7, kLabelWidth - 10, 14,
                   juce::Justification::centredRight);
    }
    g.setColour(palette.line.withMultipliedAlpha(0.6f));
    for (int column = 0; column <= kColumns; column += 3)
        g.fillRect(std::round(area.getX() + area.getWidth() * static_cast<float>(column) / kColumns), area.getY(), 1.0f, area.getHeight());

    if (curve_.empty())
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(12.5f));
        g.drawText("Pick a shape above, or click to draw one", area, juce::Justification::centred);
        return;
    }

    juce::Path line;
    for (std::size_t i = 0; i < curve_.size(); ++i)
        i == 0 ? line.startNewSubPath(toGraph(curve_[i])) : line.lineTo(toGraph(curve_[i]));
    auto under = line;
    under.lineTo(area.getRight(), toGraph({ 1.0f, 0.0f }).y);
    under.lineTo(area.getX(), toGraph({ 0.0f, 0.0f }).y);
    under.closeSubPath();
    g.setColour(palette.accent.withAlpha(0.16f));
    g.fillPath(under);
    g.setColour(palette.accent);
    g.strokePath(line, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved));
    for (std::size_t i = 0; i < curve_.size(); ++i)
    {
        const auto active = static_cast<int>(i) == dragged_ || static_cast<int>(i) == hovered_;
        const auto radius = active ? 6.0f : 4.5f;
        const auto at = toGraph(curve_[i]);
        g.setColour(palette.accent);
        g.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(at));
        g.setColour(palette.background);
        g.fillEllipse(juce::Rectangle<float>(radius, radius).withCentre(at));
    }
}

} // namespace toanjam
