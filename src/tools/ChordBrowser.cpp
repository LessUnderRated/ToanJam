#include "tools/ChordBrowser.h"

#include <algorithm>

#include "app/Theme.h"
#include "modules/ScaleBox.h"
#include "tools/FretDiagram.h"

namespace toanjam
{

namespace
{
constexpr int kLastShapeFret = 17;
constexpr double kStrumSec = 0.035;
constexpr double kRingSec = 1.6;
} // namespace

// Every voicing as a chord diagram, wrapped into as many rows as it takes.
class ChordBrowser::VoicingList final : public juce::Component
{
public:
    std::function<void(int)> onChoose;
    std::function<void()> onDoubleClick;

    void setVoicings(std::vector<theory::Voicing> voicings, const theory::Chord& chord, const std::vector<int>& openPitches, bool leftHanded)
    {
        voicings_ = std::move(voicings);
        diagrams_.clear();
        for (const auto& voicing : voicings_)
        {
            diagrams_.push_back(makeDiagram(voicing, chord, openPitches));
            diagrams_.back().leftHanded = leftHanded;
        }
        chosen_ = -1;
        hover_ = -1;
        fit(getWidth());
        repaint();
    }

    const std::vector<theory::Voicing>& voicings() const { return voicings_; }

    void setChosen(int index)
    {
        chosen_ = index;
        repaint();
    }

    // Takes a width and grows as tall as the cards need.
    void fit(int width)
    {
        const auto strings = diagrams_.empty() ? 6 : diagrams_.front().strings;
        const auto cardWidth = 74 + 7 * strings;
        columns_ = juce::jmax(1, width / cardWidth);
        const auto rows = (static_cast<int>(diagrams_.size()) + columns_ - 1) / columns_;
        setSize(width, juce::jmax(1, rows * kCardHeight));
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = Theme::of(*this);
        const DiagramColours colours { palette.text, palette.muted.withAlpha(0.6f), palette.text, palette.background,
                                       palette.accent, palette.onAccent };
        for (int i = 0; i < static_cast<int>(diagrams_.size()); ++i)
        {
            const auto card = cardArea(i);
            if (!g.clipRegionIntersects(card.toNearestIntEdges()))
                continue;
            g.setColour(i == chosen_ ? palette.hover : (i == hover_ ? palette.raised : palette.background));
            g.fillRoundedRectangle(card, 6.0f);
            if (i == chosen_)
            {
                g.setColour(palette.accent);
                g.drawRoundedRectangle(card.reduced(0.75f), 6.0f, 1.5f);
            }
            drawFretDiagram(g, card.reduced(6.0f, 5.0f), diagrams_[static_cast<std::size_t>(i)], colours);
        }
    }

    void mouseMove(const juce::MouseEvent& event) override { setHover(cardAt(event.position)); }
    void mouseExit(const juce::MouseEvent&) override { setHover(-1); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (const auto index = cardAt(event.position); index >= 0)
            onChoose(index);
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (cardAt(event.position) >= 0)
            onDoubleClick();
    }

private:
    static constexpr int kCardHeight = 142;

    juce::Rectangle<float> cardArea(int index) const
    {
        const auto width = static_cast<float>(getWidth()) / static_cast<float>(columns_);
        return juce::Rectangle<float>(width * static_cast<float>(index % columns_), static_cast<float>(index / columns_ * kCardHeight),
                                      width, static_cast<float>(kCardHeight)).withTrimmedRight(8.0f).withTrimmedBottom(8.0f);
    }

    int cardAt(juce::Point<float> point) const
    {
        for (int i = 0; i < static_cast<int>(diagrams_.size()); ++i)
            if (cardArea(i).contains(point))
                return i;
        return -1;
    }

    void setHover(int index)
    {
        for (const auto changed : { std::exchange(hover_, index), index })
            if (changed >= 0)
                repaint(cardArea(changed).toNearestIntEdges());
    }

    std::vector<theory::Voicing> voicings_;
    std::vector<FretDiagram> diagrams_;
    int columns_ = 1;
    int chosen_ = -1;
    int hover_ = -1;
};

ChordBrowser::ChordBrowser(SongDocument& document) : document_(document), list_(std::make_unique<VoicingList>())
{
    fillRootBox(rootBox_);
    rootBox_.setTitle("Root");
    typeBox_.setTitle("Chord type");
    const auto& library = theory::chordLibrary();
    for (std::size_t i = 0; i < library.size(); ++i)
        typeBox_.addItem(library[i].symbol.empty() ? library[i].name : library[i].name + "  (" + library[i].symbol + ")", static_cast<int>(i) + 1);
    rootBox_.setSelectedId(1, juce::dontSendNotification);
    typeBox_.setSelectedId(1, juce::dontSendNotification);
    rootBox_.onChange = typeBox_.onChange = [this]
    {
        lookUp();
        chooseVoicing(0);
    };

    clearButton_.setTooltip("Empty the neck to click a shape of your own");
    clearButton_.onClick = [this] { setShape(std::vector<int>(shape_.size(), -1)); };
    playButton_.onClick = [this]
    {
        Preview notes;
        for (std::size_t s = 0; s < shape_.size(); ++s)
            if (shape_[s] >= 0)
                notes.push_back({ neck_.pitch(static_cast<int>(s), shape_[s]), static_cast<double>(notes.size()) * kStrumSec, kRingSec });
        if (onPreview && !notes.empty())
            onPreview(notes);
    };
    insertButton_.onClick = [this] { if (onInsert) onInsert(scoreChord()); };
    list_->onChoose = [this](int index) { chooseVoicing(index); };
    list_->onDoubleClick = [this] { insertButton_.triggerClick(); };
    neckView_.onClick = [this](StringFret position) { toggleFret(position); };

    viewport_.setViewedComponent(list_.get(), false);
    viewport_.setScrollBarsShown(true, false);
    for (auto* child : std::initializer_list<juce::Component*> { &rootBox_, &typeBox_, &clearButton_, &playButton_, &insertButton_, &neckView_, &viewport_ })
        addAndMakeVisible(*child);
    document_.addListener(this);
    trackChanged();
}

ChordBrowser::~ChordBrowser()
{
    document_.removeListener(this);
}

theory::Chord ChordBrowser::chosenChord() const
{
    return { rootBox_.getSelectedId() - 1, theory::chordLibrary()[static_cast<std::size_t>(typeBox_.getSelectedId() - 1)] };
}

void ChordBrowser::setChord(int rootPitchClass, int chordIndex)
{
    rootBox_.setSelectedId(rootPitchClass + 1, juce::dontSendNotification);
    typeBox_.setSelectedId(chordIndex + 1, juce::dontSendNotification);
    lookUp();
    chooseVoicing(0);
}

void ChordBrowser::trackChanged()
{
    auto neck = theory::Neck {};
    const auto score = document_.score();
    if (const auto index = document_.activeTrackIndex(); index < score->tracks.size() && !score->tracks[index].percussion
                                                         && !score->tracks[index].tuningMidi.empty())
        neck = neckOf(score->tracks[index]);
    if (neck == neck_ && !shape_.empty())
        return;
    neck_ = neck;
    lookUp();
    chooseVoicing(0);
}

void ChordBrowser::lookUp()
{
    const auto open = neck_.openPitches();
    const auto chord = chosenChord();
    theory::VoicingOptions options;
    options.lastFret = juce::jmin(15, neck_.lastFret());
    options.maxCount = 32;
    list_->setVoicings(theory::findVoicings(chord, open, options), chord, open, settings_->values().leftHanded);
    viewport_.setViewPosition(0, 0);
}

void ChordBrowser::chooseVoicing(int index)
{
    const auto& voicings = list_->voicings();
    shape_ = index < static_cast<int>(voicings.size()) ? voicings[static_cast<std::size_t>(index)].frets
                                                       : std::vector<int>(static_cast<std::size_t>(neck_.strings()), -1);
    shapeChanged();
    // The name the user picked wins over other readings of the same notes.
    const auto chosen = chosenChord();
    std::stable_partition(names_.begin(), names_.end(), [&](const theory::Chord& c)
    { return c.type == chosen.type && c.root.pitchClass() == chosen.root.pitchClass(); });
    if (!names_.empty())
        names_.front().root = chosen.root;
    list_->setChosen(voicings.empty() ? -1 : index);
}

void ChordBrowser::setShape(std::vector<int> frets)
{
    shape_ = std::move(frets);
    shape_.resize(static_cast<std::size_t>(neck_.strings()), -1);
    shapeChanged();
    if (names_.empty())
    {
        list_->setChosen(-1);
        return;
    }

    // Show the other ways to play what was clicked.
    const auto& match = names_.front();
    rootBox_.setSelectedId(match.root.pitchClass() + 1, juce::dontSendNotification);
    typeBox_.setSelectedId(theory::chordIndex(match.type->symbol) + 1, juce::dontSendNotification);
    lookUp();
    const auto& voicings = list_->voicings();
    const auto same = std::find_if(voicings.begin(), voicings.end(), [&](const theory::Voicing& v) { return v.frets == shape_; });
    list_->setChosen(same != voicings.end() ? static_cast<int>(same - voicings.begin()) : -1);
}

void ChordBrowser::toggleFret(StringFret position)
{
    auto frets = shape_;
    auto& fret = frets[static_cast<std::size_t>(position.stringIndex)];
    fret = fret == position.fret ? -1 : position.fret;
    setShape(std::move(frets));
}

void ChordBrowser::shapeChanged()
{
    std::vector<int> pitches;
    for (std::size_t s = 0; s < shape_.size(); ++s)
        if (shape_[s] >= 0)
            pitches.push_back(neck_.pitch(static_cast<int>(s), shape_[s]));

    const auto score = document_.score();
    const auto measure = static_cast<std::size_t>(document_.cursor().measure);
    names_ = theory::detectChords(pitches, measure < score->measures.size() ? score->measures[measure].keySignature : 0);

    const auto accent = Theme::of(*this).accent;
    std::vector<NeckView::Mark> marks;
    for (std::size_t s = 0; s < shape_.size(); ++s)
        if (shape_[s] >= 0)
        {
            const auto pitch = neck_.pitch(static_cast<int>(s), shape_[s]);
            const auto root = !names_.empty() && names_.front().root.pitchClass() == theory::pitchClassOf(pitch);
            const auto name = names_.empty() ? theory::spellInKey(theory::pitchClassOf(pitch), 0) : names_.front().spell(pitch);
            marks.push_back({ { static_cast<int>(s), shape_[s] }, name.text(), root ? accent : juce::Colour(0xffe2dccf),
                              root ? Theme::of(*this).onAccent : juce::Colour(0xff241c16) });
        }
    neckView_.setNeck(neck_, kLastShapeFret);
    neckView_.setLeftHanded(settings_->values().leftHanded);
    neckView_.setMiddleCOctave(settings_->values().middleCOctave);
    neckView_.setNotes(std::move(marks));
    playButton_.setEnabled(!pitches.empty());
    insertButton_.setEnabled(!pitches.empty());
    repaint(titleArea_);
}

juce::String ChordBrowser::chordName() const
{
    return names_.empty() ? juce::String() : juce::String(names_.front().name());
}

ScoreChord ChordBrowser::scoreChord() const
{
    ScoreChord chord;
    chord.name = chordName().toStdString();
    chord.frets = shape_;
    chord.fingers.assign(shape_.size(), -1);
    theory::Voicing voicing;
    voicing.frets = shape_;
    chord.baseFret = voicing.firstDiagramFret();
    if (const auto fingering = theory::fingerShape(shape_))
        for (std::size_t s = 0; s < shape_.size(); ++s)
            chord.fingers[s] = fingering->fingers[s] > 0 ? fingering->fingers[s] : -1; // 0 would mean the thumb
    return chord;
}

void ChordBrowser::resized()
{
    auto area = getLocalBounds().reduced(16, 12);
    auto row = area.removeFromTop(26);
    insertButton_.setBounds(row.removeFromRight(124));
    row.removeFromRight(8);
    playButton_.setBounds(row.removeFromRight(64));
    row.removeFromRight(8);
    clearButton_.setBounds(row.removeFromRight(64));
    row.removeFromRight(16);
    rootBox_.setBounds(row.removeFromLeft(78));
    row.removeFromLeft(8);
    typeBox_.setBounds(row.removeFromLeft(juce::jmin(240, row.getWidth())));

    area.removeFromTop(12);
    titleArea_ = area.removeFromTop(40);
    area.removeFromTop(4);
    neckView_.setBounds(area.removeFromTop(juce::jlimit(120, 24 * juce::jmax(4, neck_.strings()) + 24, area.getHeight() * 2 / 5)).withTrimmedLeft(-6));
    area.removeFromTop(12);
    viewport_.setBounds(area);
    list_->fit(area.getWidth() - viewport_.getScrollBarThickness());
}

void ChordBrowser::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    auto title = titleArea_;
    const auto empty = std::all_of(shape_.begin(), shape_.end(), [](int fret) { return fret < 0; });
    if (names_.empty())
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(16.0f));
        g.drawText(empty ? "Click notes on the neck to name a chord" : "No common name for these notes", title, juce::Justification::centredLeft, true);
        return;
    }

    g.setColour(palette.text);
    g.setFont(Theme::uiFont(28.0f, true));
    const auto width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), chordName());
    g.drawText(chordName(), title.removeFromLeft(juce::roundToInt(width) + 24), juce::Justification::centredLeft, false);

    juce::StringArray tones;
    for (const auto interval : names_.front().type->intervals)
        tones.add((names_.front().root + interval).text() + " (" + interval.name() + ")");
    juce::StringArray others;
    for (std::size_t i = 1; i < names_.size() && i < 5; ++i)
        others.add(names_[i].name());
    g.setFont(Theme::uiFont(14.0f));
    g.drawText(tones.joinIntoString("   "), title.removeFromTop(title.getHeight() / 2),
               others.isEmpty() ? juce::Justification::centredLeft : juce::Justification::bottomLeft, true);
    g.setColour(palette.muted);
    if (!others.isEmpty())
        g.drawText("Also " + others.joinIntoString(", "), title, juce::Justification::topLeft, true);
}

} // namespace toanjam
