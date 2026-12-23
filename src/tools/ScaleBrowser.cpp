#include "tools/ScaleBrowser.h"

#include <algorithm>

#include "app/Theme.h"
#include "modules/ScaleBox.h"
#include "tools/Tunings.h"

namespace toanjam
{

namespace
{
constexpr int kTrackTuningId = 1;
constexpr int kWholeNeckId = 1;
constexpr double kStepSec = 0.28;
} // namespace

ScaleBrowser::ScaleBrowser(SongDocument& document) : document_(document)
{
    fillRootBox(rootBox_);
    fillScaleBox(scaleBox_, false);
    rootBox_.setTitle("Root");
    scaleBox_.setTitle("Scale");
    tuningBox_.setTitle("Tuning");
    positionBox_.setTitle("Position");
    tuningBox_.addItem("Track tuning", kTrackTuningId);
    tuningBox_.addSeparator();
    for (const auto& tuning : commonTunings())
        tuningBox_.addItem(tuning.name, tuningBox_.getNumItems() + kTrackTuningId);

    const auto& shared = settings_->values();
    rootBox_.setSelectedId(shared.scaleRoot + 1, juce::dontSendNotification);
    scaleBox_.setSelectedId(juce::jmax(0, shared.scaleType) + 1, juce::dontSendNotification);
    tuningBox_.setSelectedId(kTrackTuningId, juce::dontSendNotification);
    intervals_.setToggleState(shared.labels == NoteLabels::intervals, juce::dontSendNotification);

    rootBox_.onChange = scaleBox_.onChange = tuningBox_.onChange = [this] { trackChanged(); };
    positionBox_.onChange = [this] { setPosition(positionBox_.getSelectedId() - kWholeNeckId - 1); };
    previous_.onClick = [this] { step(-1); };
    next_.onClick = [this] { step(1); };
    intervals_.onClick = [this] { refresh(); };
    playButton_.onClick = [this] { if (onPreview) onPreview(preview()); };
    printButton_.onClick = [this] { if (onPrint) onPrint(renderPage()); };

    for (auto* child : std::initializer_list<juce::Component*> { &rootBox_, &scaleBox_, &tuningBox_, &positionBox_, &previous_,
                                                                &next_, &intervals_, &playButton_, &printButton_, &neckView_ })
        addAndMakeVisible(*child);
    document_.addListener(this);
    trackChanged();
}

ScaleBrowser::~ScaleBrowser()
{
    document_.removeListener(this);
}

theory::Scale ScaleBrowser::scale() const
{
    return { rootBox_.getSelectedId() - 1, theory::scaleLibrary()[static_cast<std::size_t>(scaleBox_.getSelectedId() - 1)] };
}

void ScaleBrowser::setScale(int rootPitchClass, int scaleIndex)
{
    rootBox_.setSelectedId(rootPitchClass + 1, juce::dontSendNotification);
    scaleBox_.setSelectedId(scaleIndex + 1, juce::dontSendNotification);
    trackChanged();
}

void ScaleBrowser::setPosition(int index)
{
    position_ = juce::jlimit(-1, static_cast<int>(positions_.size()) - 1, index);
    refresh();
}

void ScaleBrowser::step(int direction)
{
    // Runs from the whole neck through every position and round again.
    const auto count = static_cast<int>(positions_.size()) + 1;
    setPosition((position_ + 1 + direction + count) % count - 1);
}

void ScaleBrowser::trackChanged()
{
    neck_ = {};
    if (const auto id = tuningBox_.getSelectedId(); id > kTrackTuningId)
    {
        neck_.tuning = commonTunings()[static_cast<std::size_t>(id - kTrackTuningId - 1)].pitches;
    }
    else
    {
        const auto score = document_.score();
        const auto index = document_.activeTrackIndex();
        if (index < score->tracks.size() && !score->tracks[index].percussion && !score->tracks[index].tuningMidi.empty())
            neck_ = neckOf(score->tracks[index]);
    }

    positions_ = theory::scalePositions(scale(), neck_.openPitches(), neck_.lastFret());
    positionBox_.clear(juce::dontSendNotification);
    positionBox_.addItem("Whole neck", kWholeNeckId);
    for (std::size_t i = 0; i < positions_.size(); ++i)
        positionBox_.addItem("Position " + juce::String(i + 1) + ", fret " + juce::String(juce::jmax(0, positions_[i].lowestFret())),
                             static_cast<int>(i) + kWholeNeckId + 1);
    position_ = juce::jmin(position_, static_cast<int>(positions_.size()) - 1);
    refresh();
}

juce::String ScaleBrowser::labelFor(int pitch) const
{
    const auto current = scale();
    return intervals_.getToggleState() ? juce::String(current.intervalOf(pitch)->name()) : juce::String(current.spell(pitch)->text());
}

std::vector<NeckView::Mark> ScaleBrowser::marksFor(const std::optional<theory::ScalePosition>& position, bool paper) const
{
    const auto current = scale();
    const auto accent = Theme::of(*this).accent;
    std::vector<NeckView::Mark> marks;
    for (int s = 0; s < neck_.strings(); ++s)
        for (int fret = 0; fret <= neck_.lastFret(); ++fret)
        {
            const auto pitch = neck_.pitch(s, fret);
            const auto interval = current.intervalOf(pitch);
            if (!interval)
                continue;
            const auto root = interval->semitones == 0;
            auto inside = true;
            if (position)
            {
                const auto& frets = position->frets[static_cast<std::size_t>(s)];
                inside = std::find(frets.begin(), frets.end(), fret) != frets.end();
            }
            if (paper)
                marks.push_back({ { s, fret }, labelFor(pitch), root ? juce::Colours::black : juce::Colours::white,
                                  root ? juce::Colours::white : juce::Colours::black, false });
            else if (inside)
                marks.push_back({ { s, fret }, labelFor(pitch), root ? accent : juce::Colour(0xffe2dccf),
                                  root ? Theme::of(*this).onAccent : juce::Colour(0xff241c16), false });
            else
                marks.push_back({ { s, fret }, {}, root ? accent.withMultipliedSaturation(0.7f).withMultipliedBrightness(0.55f) : juce::Colour(0xff5a4c41), juce::Colours::transparentBlack, true });
        }
    return marks;
}

void ScaleBrowser::refresh()
{
    positionBox_.setSelectedId(position_ + kWholeNeckId + 1, juce::dontSendNotification);
    const auto position = position_ >= 0 ? std::optional(positions_[static_cast<std::size_t>(position_)]) : std::nullopt;
    neckView_.setNeck(neck_);
    neckView_.setLeftHanded(settings_->values().leftHanded);
    neckView_.setMiddleCOctave(settings_->values().middleCOctave);
    neckView_.setScaleMarks(marksFor(position, false));
    repaint(titleArea_);
}

Preview ScaleBrowser::preview() const
{
    // Up and back down: the position on show, or one octave from the root.
    std::vector<int> pitches;
    if (position_ >= 0)
    {
        const auto& position = positions_[static_cast<std::size_t>(position_)];
        for (int s = 0; s < neck_.strings(); ++s)
            for (const auto fret : position.frets[static_cast<std::size_t>(s)])
                pitches.push_back(neck_.pitch(s, fret));
    }
    else
    {
        const auto current = scale();
        auto root = neck_.pitch(0, 0);
        while (theory::pitchClassOf(root) != current.rootPitchClass())
            ++root;
        for (const auto interval : current.type->intervals)
            pitches.push_back(root + interval.semitones);
        pitches.push_back(root + 12);
    }

    Preview notes;
    const auto add = [&](int pitch) { notes.push_back({ pitch, static_cast<double>(notes.size()) * kStepSec, kStepSec }); };
    for (const auto pitch : pitches)
        add(pitch);
    for (auto it = pitches.rbegin(); it != pitches.rend(); ++it)
        if (it != pitches.rbegin())
            add(*it);
    return notes;
}

juce::String ScaleBrowser::notesText() const
{
    juce::StringArray names;
    const auto current = scale();
    for (const auto interval : current.type->intervals)
        names.add((current.root + interval).text());
    return names.joinIntoString("  ");
}

juce::String ScaleBrowser::formulaText() const
{
    juce::StringArray names;
    for (const auto interval : scale().type->intervals)
        names.add(interval.name());
    return names.joinIntoString("  ");
}

FretDiagram ScaleBrowser::diagramFor(const theory::ScalePosition& position) const
{
    FretDiagram diagram;
    diagram.strings = neck_.strings();
    diagram.leftHanded = settings_->values().leftHanded;
    diagram.firstFret = juce::jmax(1, position.lowestFret());
    diagram.frets = juce::jmax(4, position.highestFret() - diagram.firstFret + 1);
    diagram.open.resize(static_cast<std::size_t>(neck_.strings()));
    for (int s = 0; s < neck_.strings(); ++s)
        for (const auto fret : position.frets[static_cast<std::size_t>(s)])
        {
            const auto pitch = neck_.pitch(s, fret);
            if (fret == 0)
                diagram.open[static_cast<std::size_t>(s)] = true;
            else
                diagram.dots.push_back({ s, fret, labelFor(pitch), theory::pitchClassOf(pitch) == scale().rootPitchClass() });
        }
    return diagram;
}

juce::Image ScaleBrowser::renderPage(int widthPixels) const
{
    // Laid out for a page 1100 units wide with the proportions of A4 on its side.
    constexpr auto pageWidth = 1100.0f;
    constexpr auto pageHeight = 778.0f;
    const auto zoom = static_cast<float>(widthPixels) / pageWidth;
    juce::Image page(juce::Image::RGB, widthPixels, juce::roundToInt(pageHeight * zoom), true, juce::SoftwareImageType());
    juce::Graphics g(page);
    g.fillAll(juce::Colours::white);
    g.addTransform(juce::AffineTransform::scale(zoom));

    auto area = juce::Rectangle<float>(pageWidth, pageHeight).reduced(44.0f, 36.0f);
    g.setColour(juce::Colours::black);
    g.setFont(Theme::uiFont(34.0f, true));
    g.drawText(scale().name(), area.removeFromTop(42.0f), juce::Justification::centredLeft, false);
    g.setFont(Theme::uiFont(18.0f));
    auto line = area.removeFromTop(26.0f);
    g.drawText(notesText(), line, juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(0xff555555));
    line = area.removeFromTop(24.0f);
    g.drawText(formulaText(), line, juce::Justification::centredLeft, false);
    const auto tuning = tuningBox_.getSelectedId() == kTrackTuningId ? juce::String("Tuning") : tuningBox_.getText();
    juce::StringArray strings;
    for (int s = 0; s < neck_.strings(); ++s)
        strings.add(theory::spellInKey(theory::pitchClassOf(neck_.pitch(s, 0)), 0).text());
    g.drawText(tuning + ": " + strings.joinIntoString(" ") + (neck_.capo > 0 ? "   Capo " + juce::String(neck_.capo) : juce::String()),
               line, juce::Justification::centredRight, false);
    area.removeFromTop(16.0f);

    NeckView neck(NeckView::Look::paper);
    neck.setNeck(neck_);
    neck.setLeftHanded(settings_->values().leftHanded);
    neck.setMiddleCOctave(settings_->values().middleCOctave);
    neck.setSize(juce::roundToInt(area.getWidth()), juce::jmin(230, 26 * neck_.strings() + 30));
    neck.setScaleMarks(marksFor(std::nullopt, true));
    g.drawImage(neck.createComponentSnapshot(neck.getLocalBounds(), true, zoom),
                area.removeFromTop(static_cast<float>(neck.getHeight())));
    area.removeFromTop(18.0f);

    // As many columns as make the diagrams largest.
    const auto count = juce::jmax(1, static_cast<int>(positions_.size()));
    auto columns = 1;
    auto largest = 0.0f;
    for (int candidate = 1; candidate <= count; ++candidate)
    {
        const auto wide = area.getWidth() / static_cast<float>(candidate) / static_cast<float>(neck_.strings() + 2);
        const auto high = area.getHeight() / static_cast<float>((count + candidate - 1) / candidate) / 8.0f;
        if (juce::jmin(wide, high) > largest)
        {
            largest = juce::jmin(wide, high);
            columns = candidate;
        }
    }
    const auto rows = (count + columns - 1) / columns;
    const auto cellWidth = area.getWidth() / static_cast<float>(columns);
    const auto cellHeight = area.getHeight() / static_cast<float>(juce::jmax(1, rows));
    for (std::size_t i = 0; i < positions_.size(); ++i)
    {
        const auto column = static_cast<int>(i) % columns;
        const auto row = static_cast<int>(i) / columns;
        auto cell = juce::Rectangle<float>(area.getX() + cellWidth * static_cast<float>(column),
                                           area.getY() + cellHeight * static_cast<float>(row), cellWidth, cellHeight);
        g.setColour(juce::Colours::black);
        g.setFont(Theme::uiFont(15.0f, true));
        g.drawText("Position " + juce::String(i + 1), cell.removeFromTop(20.0f), juce::Justification::centred, false);
        drawFretDiagram(g, cell.reduced(4.0f), diagramFor(positions_[i]), DiagramColours::forPaper());
    }
    return page;
}

void ScaleBrowser::resized()
{
    auto area = getLocalBounds().reduced(16, 12);
    auto row = area.removeFromTop(26);
    const auto place = [&row](juce::Component& component, int width, int gap)
    {
        component.setBounds(row.removeFromLeft(width));
        row.removeFromLeft(gap);
    };
    printButton_.setBounds(row.removeFromRight(64));
    row.removeFromRight(8);
    playButton_.setBounds(row.removeFromRight(64));
    row.removeFromRight(16);
    constexpr auto comfortable = 750;
    const auto squeeze = juce::jlimit(0, 40, (comfortable - row.getWidth()) / 3);
    place(rootBox_, 78, 8);
    place(scaleBox_, 176 - squeeze, 16);
    place(tuningBox_, 150 - squeeze, 16);
    place(previous_, 26, 2);
    place(positionBox_, 140 - squeeze, 2);
    place(next_, 26, 16);
    intervals_.setBounds(row.removeFromLeft(juce::jmin(94, row.getWidth())));

    area.removeFromTop(14);
    titleArea_ = area.removeFromTop(48);
    area.removeFromTop(4);
    neckView_.setBounds(area.withTrimmedLeft(-6));
}

void ScaleBrowser::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    auto title = titleArea_;
    const auto name = juce::String(scale().name());
    g.setColour(palette.text);
    g.setFont(Theme::uiFont(24.0f, true));
    g.drawText(name, title.removeFromLeft(juce::jmin(titleArea_.getWidth() / 2,
                                                     juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name)) + 28)),
               juce::Justification::centredLeft, true);
    g.setFont(Theme::uiFont(15.0f));
    g.drawText(notesText(), title.removeFromTop(title.getHeight() / 2), juce::Justification::bottomLeft, true);
    g.setColour(palette.muted);
    g.drawText(formulaText(), title, juce::Justification::topLeft, true);
}

} // namespace toanjam
