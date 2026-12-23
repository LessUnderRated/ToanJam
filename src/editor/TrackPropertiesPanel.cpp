#include "editor/TrackPropertiesPanel.h"

#include "scoreview/Pitch.h"

namespace toanjam
{

namespace
{
constexpr int kDrumsItem = 1000;
constexpr int kRow = 30;
constexpr int kCaption = 20;
constexpr int kPitchRow = 26;

struct Tuning
{
    const char* name;
    std::vector<int> midi; // low to high
};

const std::vector<Tuning>& tunings()
{
    static const std::vector<Tuning> all {
        { "Standard", { 40, 45, 50, 55, 59, 64 } },
        { "Half step down", { 39, 44, 49, 54, 58, 63 } },
        { "Whole step down", { 38, 43, 48, 53, 57, 62 } },
        { "Drop D", { 38, 45, 50, 55, 59, 64 } },
        { "Drop C sharp", { 37, 44, 49, 54, 58, 63 } },
        { "Drop C", { 36, 43, 48, 53, 57, 62 } },
        { "Drop B", { 35, 42, 47, 52, 56, 61 } },
        { "DADGAD", { 38, 45, 50, 55, 57, 62 } },
        { "Open D", { 38, 45, 50, 54, 57, 62 } },
        { "Open G", { 38, 43, 50, 55, 59, 62 } },
        { "Open E", { 40, 47, 52, 56, 59, 64 } },
        { "Bass standard", { 28, 33, 38, 43 } },
        { "Bass half step down", { 27, 32, 37, 42 } },
        { "Bass drop D", { 26, 33, 38, 43 } },
        { "Ukulele", { 67, 60, 64, 69 } },
        { "5 string bass", { 23, 28, 33, 38, 43 } },
        { "5 string bass, high C", { 28, 33, 38, 43, 48 } },
        { "Banjo, open G", { 67, 50, 55, 59, 62 } },
        { "6 string bass", { 23, 28, 33, 38, 43, 48 } },
        { "7 string standard", { 35, 40, 45, 50, 55, 59, 64 } },
        { "7 string, drop A", { 33, 40, 45, 50, 55, 59, 64 } },
        { "8 string standard", { 30, 35, 40, 45, 50, 55, 59, 64 } },
        { "8 string, drop E", { 28, 35, 40, 45, 50, 55, 59, 64 } },
    };
    return all;
}

constexpr std::uint32_t kColours[] { 0xfffdd31b, 0xffff8a3d, 0xffe5484d, 0xffe93d82, 0xffa66bf0, 0xff5b7cfa,
                                     0xff3d9bff, 0xff22b8cf, 0xff2ebd85, 0xff8bc34a, 0xffb08968, 0xff9aa4b2 };
} // namespace

TrackPropertiesPanel::TrackPropertiesPanel(const juce::String& title, const juce::String& acceptText, edits::TrackProperties properties)
    : title_(title), properties_(std::move(properties)),
      strings_(4, 8, static_cast<int>(properties_.tuningMidi.size())), capo_(0, 12, properties_.capo), accept_(acceptText)
{
    setWantsKeyboardFocus(true);
    name_.setFont(Theme::uiFont(14.0f));
    name_.setIndents(8, 6);
    name_.setText(juce::String::fromUTF8(properties_.name.c_str()), false);
    name_.onReturnKey = [this] { accept_.triggerClick(); };
    name_.onEscapeKey = [this] { cancel_.triggerClick(); };
    addAndMakeVisible(name_);

    static constexpr const char* families[] { "Piano", "Chromatic percussion", "Organ", "Guitar", "Bass", "Strings",
                                              "Ensemble", "Brass", "Reed", "Pipe", "Synth lead", "Synth pad",
                                              "Synth effects", "World", "Percussive", "Sound effects" };
    auto& list = *instrument_.getRootMenu();
    list.addItem(kDrumsItem, "Drum kit");
    for (int family = 0; family < 16; ++family)
    {
        juce::PopupMenu programs;
        for (int program = family * 8; program < family * 8 + 8; ++program)
            programs.addItem(program + 1, juce::MidiMessage::getGMInstrumentName(program));
        list.addSubMenu(families[family], programs);
    }
    instrument_.setSelectedId(properties_.percussion ? kDrumsItem : properties_.midiProgram + 1, juce::dontSendNotification);
    instrument_.onChange = [this]
    {
        const auto id = instrument_.getSelectedId();
        const auto wasBass = !properties_.percussion && properties_.midiProgram / 8 == 4;
        properties_.percussion = id == kDrumsItem;
        if (id != kDrumsItem && id > 0)
            properties_.midiProgram = id - 1;
        // Switching to or from a bass brings the tuning and clef that go with it.
        const auto isBass = !properties_.percussion && properties_.midiProgram / 8 == 4;
        if (isBass != wasBass)
        {
            properties_.tuningMidi = isBass ? std::vector<int> { 28, 33, 38, 43 } : std::vector<int> { 40, 45, 50, 55, 59, 64 };
            properties_.clef = isBass ? Clef::bass : Clef::treble;
            clef_.setSelectedId(static_cast<int>(properties_.clef) + 1, juce::dontSendNotification);
            strings_.setValue(static_cast<int>(properties_.tuningMidi.size()), false);
            rebuildStrings();
        }
        for (juce::Component* control : { static_cast<juce::Component*>(&clef_), static_cast<juce::Component*>(&tuning_),
                                          static_cast<juce::Component*>(&capo_) })
            control->setEnabled(!properties_.percussion);
        for (auto& pitch : pitches_)
            pitch->setEnabled(!properties_.percussion);
        repaint();
    };
    addAndMakeVisible(instrument_);

    clef_.addItemList({ "Treble", "Bass", "Alto", "Tenor" }, 1);
    clef_.setSelectedId(juce::jmin(4, static_cast<int>(properties_.clef) + 1), juce::dontSendNotification);
    clef_.onChange = [this] { properties_.clef = static_cast<Clef>(clef_.getSelectedId() - 1); };
    addAndMakeVisible(clef_);

    strings_.onChange = [this](int count) { setStringCount(count); };
    capo_.onChange = [this](int fret) { properties_.capo = fret; };
    capo_.describe = [](int fret) { return fret == 0 ? juce::String("None") : "Fret " + juce::String(fret); };
    addAndMakeVisible(strings_);
    addAndMakeVisible(capo_);
    tuning_.onChange = [this] { applyPreset(tuning_.getSelectedId() - 1); };
    addAndMakeVisible(tuning_);

    accept_.setToggleState(true, juce::dontSendNotification);
    accept_.onClick = [this]
    {
        properties_.name = name_.getText().trim().toStdString();
        if (properties_.name.empty())
            properties_.name = "Track";
        if (const auto accept = onAccept)
            accept(properties_);
    };
    cancel_.onClick = [this] { if (const auto cancel = onCancel) cancel(); };
    addAndMakeVisible(accept_);
    addAndMakeVisible(cancel_);

    rebuildStrings();
    setSize(560, 408);
    instrument_.onChange();
}

void TrackPropertiesPanel::setStringCount(int count)
{
    auto& tuning = properties_.tuningMidi;
    const auto bass = !tuning.empty() && tuning.back() < 50;
    while (static_cast<int>(tuning.size()) > count)
        tuning.erase(tuning.begin());
    while (static_cast<int>(tuning.size()) < count)
    {
        // Extra strings go below, a fourth apart; a six string bass gets its high C.
        if (bass && tuning.size() == 5)
            tuning.push_back(tuning.back() + 5);
        else
            tuning.insert(tuning.begin(), juce::jmax(0, tuning.empty() ? 40 : tuning.front() - 5));
    }
    strings_.setValue(count, false);
    rebuildStrings();
}

void TrackPropertiesPanel::applyPreset(int index)
{
    if (index < 0 || index >= static_cast<int>(tunings().size()))
        return;
    properties_.tuningMidi = tunings()[static_cast<std::size_t>(index)].midi;
    rebuildStrings();
}

void TrackPropertiesPanel::rebuildStrings()
{
    pitches_.clear();
    const auto count = properties_.tuningMidi.size();
    for (std::size_t row = 0; row < count; ++row)
    {
        const auto string = count - 1 - row;
        auto pitch = std::make_unique<Stepper>(12, 88, properties_.tuningMidi[string]);
        pitch->describe = [](int midi) { return pitchName(midi); };
        pitch->onChange = [this, string](int midi)
        {
            properties_.tuningMidi[string] = midi;
            updatePresets();
        };
        pitch->setEnabled(!properties_.percussion);
        addAndMakeVisible(*pitch);
        pitches_.push_back(std::move(pitch));
    }
    updatePresets();
    resized();
    repaint();
}

void TrackPropertiesPanel::updatePresets()
{
    tuning_.clear(juce::dontSendNotification);
    auto selected = 0;
    for (std::size_t i = 0; i < tunings().size(); ++i)
        if (tunings()[i].midi.size() == properties_.tuningMidi.size())
        {
            tuning_.addItem(tunings()[i].name, static_cast<int>(i) + 1);
            if (tunings()[i].midi == properties_.tuningMidi)
                selected = static_cast<int>(i) + 1;
        }
    tuning_.setTextWhenNothingSelected("Custom");
    tuning_.setSelectedId(selected, juce::dontSendNotification);
}

juce::Rectangle<int> TrackPropertiesPanel::swatch(int index) const
{
    const auto size = 24, gap = (swatches_.getWidth() - size * 6) / 5;
    return { swatches_.getX() + index % 6 * (size + gap), swatches_.getY() + index / 6 * (size + 6), size, size };
}

void TrackPropertiesPanel::mouseDown(const juce::MouseEvent& e)
{
    for (int i = 0; i < static_cast<int>(std::size(kColours)); ++i)
        if (swatch(i).expanded(2).contains(e.getPosition()))
        {
            properties_.colourArgb = kColours[i];
            repaint();
        }
}

bool TrackPropertiesPanel::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        cancel_.triggerClick();
    else if (key == juce::KeyPress::returnKey)
        accept_.triggerClick();
    else
        return false;
    return true;
}

void TrackPropertiesPanel::resized()
{
    captions_.clear();
    auto area = getLocalBounds().reduced(24, 18);
    area.removeFromTop(38); // title
    auto buttons = area.removeFromBottom(32);
    accept_.setBounds(buttons.removeFromRight(110));
    buttons.removeFromRight(8);
    cancel_.setBounds(buttons.removeFromRight(90));
    area.removeFromBottom(16);

    auto right = area.removeFromRight(200);
    area.removeFromRight(28);
    const auto field = [this](juce::Rectangle<int>& column, const char* caption, int height)
    {
        captions_.push_back({ caption, column.removeFromTop(kCaption) });
        const auto place = column.removeFromTop(height);
        column.removeFromTop(10);
        return place;
    };
    name_.setBounds(field(area, "Name", kRow));
    instrument_.setBounds(field(area, "Instrument", kRow));
    swatches_ = field(area, "Colour", 54);
    auto pair = field(area, "Clef", kRow);
    captions_.push_back({ "Capo", captions_.back().area.withTrimmedLeft(pair.getWidth() / 2 + 6) });
    clef_.setBounds(pair.removeFromLeft(pair.getWidth() / 2 - 6));
    capo_.setBounds(pair.withTrimmedLeft(12));

    strings_.setBounds(field(right, "Strings", kRow));
    tuning_.setBounds(field(right, "Tuning", kRow));
    for (auto& pitch : pitches_)
        pitch->setBounds(right.removeFromTop(kPitchRow).withTrimmedLeft(26).withTrimmedBottom(3));
}

void TrackPropertiesPanel::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.setColour(palette.surface);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);
    g.setColour(palette.line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 8.0f, 1.0f);
    g.setColour(palette.text);
    g.setFont(Theme::uiFont(16.0f, true));
    g.drawText(title_, 24, 16, getWidth() - 48, 24, juce::Justification::centredLeft);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(palette.muted);
    for (const auto& caption : captions_)
        g.drawText(caption.name, caption.area, juce::Justification::centredLeft);
    for (std::size_t i = 0; i < pitches_.size(); ++i)
        g.drawText(juce::String(i + 1), pitches_[i]->getBounds().withX(pitches_[i]->getX() - 26).withWidth(18), juce::Justification::centredRight);

    for (int i = 0; i < static_cast<int>(std::size(kColours)); ++i)
    {
        const auto area = swatch(i).toFloat();
        g.setColour(juce::Colour(kColours[i]));
        g.fillRoundedRectangle(area, 5.0f);
        if (kColours[i] == properties_.colourArgb)
        {
            g.setColour(palette.text);
            g.drawRoundedRectangle(area.expanded(2.5f), 7.0f, 2.0f);
        }
    }
}

} // namespace toanjam
