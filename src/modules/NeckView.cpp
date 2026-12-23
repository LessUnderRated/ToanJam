#include "modules/NeckView.h"

#include <algorithm>
#include <cmath>

#include "app/Theme.h"
#include "theory/Notes.h"

namespace toanjam
{

namespace
{
constexpr float kNameWidth = 30.0f;
constexpr float kFretNumberHeight = 16.0f;
constexpr float kMaxStringSpacing = 34.0f;
constexpr float kNutWidth = 5.0f;

// Part of the way from true fret spacing to even spacing, so the top frets stay clickable.
constexpr float kEvenness = 0.3f;

bool hasInlay(int fret)
{
    const auto place = fret % 12;
    return fret > 0 && (place == 0 || place == 3 || place == 5 || place == 7 || place == 9);
}
} // namespace

float NeckGeometry::wireX(int fret) const
{
    const auto end = 1.0 - std::pow(2.0, -lastFret / 12.0);
    const auto real = static_cast<float>((1.0 - std::pow(2.0, -fret / 12.0)) / end);
    const auto even = static_cast<float>(fret) / static_cast<float>(lastFret);
    const auto distance = (real + (even - real) * kEvenness) * board.getWidth();
    return leftHanded ? board.getRight() - distance : board.getX() + distance;
}

float NeckGeometry::noteX(int fret) const
{
    if (fret <= 0)
        return leftHanded ? board.getRight() + openWidth * 0.5f : board.getX() - openWidth * 0.5f;
    return (wireX(fret - 1) + wireX(fret)) * 0.5f;
}

float NeckGeometry::stringY(int string) const
{
    return board.getBottom() - (static_cast<float>(string) + 0.5f) * stringSpacing();
}

std::optional<StringFret> NeckGeometry::hit(juce::Point<float> point) const
{
    const auto string = static_cast<int>(std::floor((board.getBottom() - point.y) / stringSpacing()));
    if (string < 0 || string >= strings)
        return std::nullopt;

    const auto distance = leftHanded ? board.getRight() - point.x : point.x - board.getX();
    if (distance < -openWidth || distance > board.getWidth())
        return std::nullopt;
    if (distance < 0.0f)
        return StringFret { string, 0 };
    for (int fret = 1; fret <= lastFret; ++fret)
        if (distance <= std::abs(wireX(fret) - wireX(0)))
            return StringFret { string, fret };
    return StringFret { string, lastFret };
}

// Wood, frets, inlays, strings, capo and tuning. Rendered once per size.
class NeckView::Board final : public juce::Component
{
public:
    explicit Board(const NeckView& owner) : owner_(owner)
    {
        setInterceptsMouseClicks(false, false);
        setBufferedToImage(true);
    }

    void paint(juce::Graphics& g) override
    {
        const auto paper = owner_.look_ == Look::paper;
        const auto& palette = Theme::of(*this);
        const auto& geometry = owner_.geometry_;
        const auto board = geometry.board;
        if (board.isEmpty())
            return;

        if (paper)
        {
            g.setColour(juce::Colours::black);
            g.drawRect(board, 1.0f);
        }
        else
        {
            g.setGradientFill({ juce::Colour(0xff35251e), 0.0f, board.getY(), juce::Colour(0xff241812), 0.0f,
                                board.getBottom(), false });
            g.fillRect(board);
            juce::Random grain(7);
            for (auto y = board.getY() + 2.0f; y < board.getBottom(); y += 1.5f + grain.nextFloat() * 4.0f)
            {
                g.setColour((grain.nextBool() ? juce::Colours::black : juce::Colour(0xff6b4a3a))
                                .withAlpha(0.05f + grain.nextFloat() * 0.08f));
                g.fillRect(board.getX(), y, board.getWidth(), 1.0f);
            }
        }

        const auto dot = juce::jlimit(3.0f, 5.0f, geometry.stringSpacing() * 0.22f);
        for (int fret = 1; fret <= geometry.lastFret; ++fret)
        {
            const auto x = geometry.wireX(fret);
            if (hasInlay(fret))
            {
                g.setColour(paper ? juce::Colours::black.withAlpha(0.25f) : juce::Colour(0xffd9d2c2).withAlpha(0.75f));
                const auto spread = fret % 12 == 0 ? board.getHeight() / 6.0f : 0.0f;
                for (const auto side : { -1.0f, 1.0f })
                    if (spread > 0.0f || side > 0.0f)
                        g.fillEllipse(juce::Rectangle<float>(dot * 2.0f, dot * 2.0f)
                                          .withCentre({ geometry.noteX(fret), board.getCentreY() + spread * side }));
            }
            if (paper)
            {
                g.setColour(juce::Colours::black.withAlpha(0.6f));
                g.fillRect(x - 0.5f, board.getY(), 1.0f, board.getHeight());
            }
            else
            {
                g.setColour(juce::Colours::black.withAlpha(0.35f));
                g.fillRect(x + 1.0f, board.getY(), 1.5f, board.getHeight());
                g.setGradientFill({ juce::Colour(0xff77716a), x - 1.0f, 0.0f, juce::Colour(0xffb0aa9e), x + 0.4f, 0.0f, false });
                g.fillRect(x - 1.0f, board.getY(), 2.0f, board.getHeight());
            }
        }

        const auto nutX = geometry.leftHanded ? board.getRight() : board.getX() - kNutWidth;
        g.setColour(paper ? juce::Colours::black : juce::Colour(0xffe4ddcb));
        g.fillRect(nutX, board.getY(), paper ? 3.0f : kNutWidth, board.getHeight());

        const auto plain = juce::Colour(paper ? 0xff000000 : 0xffcfcac0);
        const auto wound = juce::Colour(paper ? 0xff000000 : 0xffb09f84);
        for (int s = 0; s < geometry.strings; ++s)
        {
            const auto pitch = owner_.neck_.tuning[static_cast<std::size_t>(s)];
            const auto thickness = juce::jlimit(1.0f, 3.2f, 1.0f + static_cast<float>(62 - pitch) * 0.07f);
            const auto y = geometry.stringY(s);
            const auto from = geometry.leftHanded ? board.getX() : board.getX() - kNutWidth;
            const auto width = board.getWidth() + kNutWidth;
            if (!paper)
            {
                g.setColour(juce::Colours::black.withAlpha(0.45f));
                g.fillRect(from, y + thickness * 0.5f, width, 1.5f);
            }
            g.setColour(pitch < 55 ? wound : plain);
            g.fillRect(from, y - thickness * 0.5f, width, thickness);
        }

        if (const auto capo = owner_.neck_.capo; capo > 0)
        {
            const auto x = geometry.noteX(capo);
            const auto bar = juce::Rectangle<float>(juce::jmin(12.0f, std::abs(geometry.wireX(capo) - geometry.wireX(capo - 1)) * 0.5f),
                                                    board.getHeight() + 6.0f).withCentre({ x, board.getCentreY() });
            g.setColour(juce::Colour(paper ? 0xff000000 : 0xff0d0e10));
            g.fillRoundedRectangle(bar, 4.0f);
            g.setColour(juce::Colour(0xff6d747f));
            g.drawRoundedRectangle(bar, 4.0f, 1.0f);
        }

        const auto ink = paper ? juce::Colours::black : palette.muted;
        g.setColour(ink);
        g.setFont(Theme::uiFont(juce::jlimit(10.0f, 13.0f, geometry.stringSpacing() * 0.85f)));
        for (int s = 0; s < geometry.strings; ++s)
        {
            const auto open = owner_.neck_.pitch(s, 0);
            const auto name = juce::String(theory::pitchName(open, 0, owner_.middleCOctave_));
            const auto area = juce::Rectangle<float>(kNameWidth, geometry.stringSpacing())
                                  .withCentre({ geometry.leftHanded ? static_cast<float>(getWidth()) - kNameWidth * 0.5f - 2.0f
                                                                    : kNameWidth * 0.5f + 2.0f, geometry.stringY(s) });
            g.drawText(name, area, juce::Justification::centred, false);
        }

        if (static_cast<float>(getHeight()) - board.getBottom() >= kFretNumberHeight - 1.0f)
        {
            g.setFont(Theme::uiFont(11.0f));
            const auto capo = owner_.neck_.capo;
            for (int fret = capo + 1; fret <= geometry.lastFret; ++fret)
                if (hasInlay(fret))
                    g.drawText(juce::String(fret - capo),
                               juce::Rectangle<float>(24.0f, kFretNumberHeight)
                                   .withCentre({ geometry.noteX(fret), board.getBottom() + kFretNumberHeight * 0.55f }),
                               juce::Justification::centred, false);
        }
    }

private:
    const NeckView& owner_;
};

NeckView::NeckView(Look look) : look_(look), board_(std::make_unique<Board>(*this))
{
    addAndMakeVisible(*board_);
}

NeckView::~NeckView() = default;

void NeckView::setNeck(const theory::Neck& neck, int lastFret)
{
    if (neck == neck_ && lastFret == geometry_.lastFret && geometry_.strings == neck.strings())
        return;
    neck_ = neck;
    geometry_.lastFret = lastFret;
    layout();
}

void NeckView::setLeftHanded(bool leftHanded)
{
    if (std::exchange(geometry_.leftHanded, leftHanded) != leftHanded)
        layout();
}

void NeckView::setMiddleCOctave(int octave)
{
    if (std::exchange(middleCOctave_, octave) != octave)
        board_->repaint();
}

void NeckView::layout()
{
    geometry_.strings = juce::jmax(1, neck_.strings());
    auto area = getLocalBounds().toFloat();
    const auto numbers = area.getHeight() >= 100.0f;
    const auto strings = static_cast<float>(geometry_.strings);
    const auto spare = area.getHeight() - (numbers ? kFretNumberHeight : 0.0f) - 6.0f;
    const auto height = juce::jmin(spare, strings * kMaxStringSpacing);
    geometry_.openWidth = juce::jlimit(20.0f, 32.0f, height / strings + 6.0f);

    area = area.withSizeKeepingCentre(area.getWidth(), height + (numbers ? kFretNumberHeight : 0.0f)).withHeight(height);
    const auto nutSide = kNameWidth + 4.0f + geometry_.openWidth + kNutWidth;
    geometry_.board = geometry_.leftHanded ? area.withTrimmedRight(nutSide).withTrimmedLeft(8.0f)
                                           : area.withTrimmedLeft(nutSide).withTrimmedRight(8.0f);
    geometry_.openWidth += kNutWidth;
    board_->setBounds(getLocalBounds());
    board_->repaint();
    repaint();
}

void NeckView::resized()
{
    layout();
}

juce::Rectangle<float> NeckView::markBounds(const Mark& mark) const
{
    const auto spacing = geometry_.stringSpacing();
    const auto height = juce::jmin(mark.small ? 20.0f : 24.0f, spacing * (mark.small ? 0.8f : 0.96f));
    const auto physical = mark.position.fret + neck_.capo;
    const auto space = physical == 0 ? geometry_.openWidth
                                     : std::abs(geometry_.wireX(physical) - geometry_.wireX(physical - 1));
    const auto textWidth = juce::GlyphArrangement::getStringWidth(Theme::uiFont(height * 0.72f, true), mark.text) + height * 0.5f;
    const auto width = juce::jlimit(height, juce::jmax(height, space - 3.0f), textWidth);
    return juce::Rectangle<float>(width, height).withCentre({ physicalNoteX(mark.position.fret), geometry_.stringY(mark.position.stringIndex) });
}

float NeckView::physicalNoteX(int fret) const
{
    return geometry_.noteX(fret + neck_.capo); // an open string sounds from the capo
}

void NeckView::setScaleMarks(std::vector<Mark> marks)
{
    if (marks == scaleMarks_)
        return;
    scaleMarks_ = std::move(marks);
    repaint();
}

void NeckView::setNotes(std::vector<Mark> notes)
{
    const auto repaintMissing = [this](const std::vector<Mark>& from, const std::vector<Mark>& in)
    {
        for (const auto& mark : from)
            if (std::find(in.begin(), in.end(), mark) == in.end())
                repaint(markBounds(mark).expanded(3.0f).toNearestIntEdges());
    };
    repaintMissing(notes_, notes);
    repaintMissing(notes, notes_);
    notes_ = std::move(notes);
}

void NeckView::drawMark(juce::Graphics& g, const Mark& mark) const
{
    if (mark.position.stringIndex >= geometry_.strings || mark.position.fret + neck_.capo > geometry_.lastFret)
        return;
    const auto bounds = markBounds(mark);
    if (!g.clipRegionIntersects(bounds.expanded(3.0f).toNearestIntEdges()))
        return;
    const auto corner = bounds.getHeight() * 0.5f;
    if (look_ == Look::wood)
    {
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.fillRoundedRectangle(bounds.expanded(mark.small ? 1.0f : 1.5f), corner + 1.5f);
    }
    g.setColour(mark.fill);
    g.fillRoundedRectangle(bounds, corner);
    if (look_ == Look::paper)
    {
        g.setColour(juce::Colours::black);
        g.drawRoundedRectangle(bounds.reduced(0.5f), corner, 1.0f);
    }
    if (bounds.getHeight() < 8.0f)
        return;
    g.setColour(mark.ink);
    g.setFont(Theme::uiFont(bounds.getHeight() * 0.72f, true));
    g.drawText(mark.text, bounds, juce::Justification::centred, false);
}

void NeckView::paintOverChildren(juce::Graphics& g)
{
    for (const auto& mark : scaleMarks_)
        drawMark(g, mark);
    for (const auto& mark : notes_)
        drawMark(g, mark);
    if (hover_)
    {
        const auto bounds = markBounds({ *hover_, {}, {}, {} }).expanded(2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.drawRoundedRectangle(bounds, bounds.getHeight() * 0.5f, 1.5f);
    }
}

void NeckView::setHover(std::optional<StringFret> position)
{
    if (position == hover_)
        return;
    for (const auto& changed : { hover_, position })
        if (changed)
            repaint(markBounds({ *changed, {}, {}, {} }).expanded(4.0f).toNearestIntEdges());
    hover_ = position;
}

std::optional<StringFret> NeckView::positionAt(juce::Point<float> point) const
{
    auto position = geometry_.hit(point);
    if (position)
        position->fret = juce::jmax(0, position->fret - neck_.capo);
    return position;
}

void NeckView::mouseMove(const juce::MouseEvent& event)
{
    if (onClick)
        setHover(positionAt(event.position));
}

void NeckView::mouseExit(const juce::MouseEvent&)
{
    setHover(std::nullopt);
}

void NeckView::mouseDown(const juce::MouseEvent& event)
{
    if (const auto position = positionAt(event.position); position && onClick)
        onClick(*position);
}

} // namespace toanjam
