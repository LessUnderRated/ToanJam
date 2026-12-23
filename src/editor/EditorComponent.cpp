#include "editor/EditorComponent.h"

#include "editor/CurveEditor.h"
#include "editor/TrackPropertiesPanel.h"
#include "scoreview/Rhythm.h"

namespace toanjam
{

namespace
{
constexpr int kTrackListWidth = 224;
constexpr int kPaletteWidth = 268;
constexpr int kStatusHeight = 34;
constexpr int kScrollBar = 10;
} // namespace

// Dims the editor behind a form that needs an answer.
class EditorComponent::Overlay final : public juce::Component
{
public:
    explicit Overlay(std::unique_ptr<juce::Component> form) : form_(std::move(form)) { addAndMakeVisible(*form_); }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black.withAlpha(0.55f)); }
    void resized() override { form_->setCentrePosition(getLocalBounds().getCentre()); }

private:
    std::unique_ptr<juce::Component> form_;
};

EditorComponent::EditorComponent(SongDocument& document, TransportEngine& transport)
    : controller_(document, transport), commands_(controller_), tracks_(controller_, commands_), canvas_(controller_),
      palette_(controller_, commands_), shownScore_(document.score()), shownTrack_(document.activeTrackIndex()),
      vblank_(this, [this](double now) { updateFrame(now); })
{
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    commands_.available = [this] { return isShowing(); };
    controller_.onChange = [this] { changed(); };
    controller_.onDialog = [this](EditorController::Dialog dialog) { openDialog(dialog); };
    tracks_.rowOf = [this](std::size_t track) { return canvas_.rowOf(track); };
    tracks_.onContextMenu = [this](juce::Point<int> at)
    {
        commands_.menu(CommandMenu::track).showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ at.x, at.y, 1, 1 }));
    };
    tracks_.onScroll = [this](int pixels) { canvas_.scrollVerticallyTo(canvas_.verticalScroll() + pixels); };
    canvas_.onScrolled = [this] { syncScrollBars(); };
    canvas_.onContextMenu = [this](juce::Point<int> at) { showContextMenu(at); };
    canvas_.onEditLabel = [this](int measure)
    {
        controller_.goToMeasure(measure);
        openDialog(EditorController::Dialog::label);
    };
    canvas_.onZoom = [this](float zoom) { zoomReset_.setButtonText(juce::String(juce::roundToInt(zoom * 100.0f)) + "%"); };

    for (auto* component : std::initializer_list<juce::Component*> { &canvas_, &tracks_, &palette_ })
    {
        // Keys always act on the score, whatever was clicked last.
        component->setMouseClickGrabsKeyboardFocus(false);
        component->addMouseListener(this, true);
        addAndMakeVisible(component);
    }
    for (auto* bar : { &horizontal_, &vertical_ })
    {
        bar->setAutoHide(false);
        bar->addListener(this);
        addAndMakeVisible(bar);
    }

    notation_.onClick = [this] { canvas_.setNotationVisible(!canvas_.options().notation); changed(); };
    tab_.onClick = [this] { canvas_.setTablatureVisible(!canvas_.options().tablature); changed(); };
    notation_.isOn = [this] { return canvas_.options().notation; };
    tab_.isOn = [this] { return canvas_.options().tablature; };
    zoomOut_.onClick = [this] { canvas_.setZoom(canvas_.zoom() / 1.15f); };
    zoomIn_.onClick = [this] { canvas_.setZoom(canvas_.zoom() * 1.15f); };
    zoomReset_.onClick = [this] { canvas_.setZoom(1.0f); };
    paletteToggle_.onClick = [this] { setPaletteVisible(!palette_.isVisible()); };
    paletteToggle_.isOn = [this] { return palette_.isVisible(); };
    paletteToggle_.setTooltip("Show the tool palette");
    for (auto* button : { &notation_, &tab_, &zoomOut_, &zoomReset_, &zoomIn_, &paletteToggle_ })
        addAndMakeVisible(button);
    changed();
}

EditorComponent::~EditorComponent()
{
    controller_.onChange = nullptr;
    controller_.onDialog = nullptr;
}

void EditorComponent::setPaletteVisible(bool visible)
{
    palette_.setVisible(visible);
    paletteToggle_.refresh();
    resized();
}

void EditorComponent::changed()
{
    const auto score = controller_.document().score();
    const auto track = controller_.cursor().track;
    if (score != shownScore_ || track != shownTrack_)
    {
        shownScore_ = score;
        shownTrack_ = track;
        canvas_.scoreChanged();
    }
    else
    {
        canvas_.selectionChanged();
    }
    tracks_.refresh();
    palette_.refresh();
    for (auto* button : { &notation_, &tab_, &paletteToggle_ })
        button->refresh();
    if (const auto status = statusText(); status != status_)
    {
        status_ = status;
        repaint(getLocalBounds().removeFromBottom(kStatusHeight));
    }
}

void EditorComponent::updateFrame(double nowSec)
{
    if (!isVisible() || getWidth() == 0)
        return;
    canvas_.updateFrame(nowSec);
    tracks_.pollChannels();
}

juce::String EditorComponent::statusText() const
{
    const auto& score = controller_.score();
    const auto& at = controller_.cursor();
    if (score.tracks.empty())
        return {};
    const auto measures = controller_.measures();
    juce::String text;
    if (controller_.wholeMeasures())
        text << (measures.getLength() == 1 ? "Measure " + juce::String(measures.getStart() + 1)
                                           : "Measures " + juce::String(measures.getStart() + 1) + " to " + juce::String(measures.getEnd()))
             << " selected in all tracks";
    else if (controller_.hasRange())
        text << controller_.state().beats << (controller_.state().beats == 1 ? " beat selected" : " beats selected");
    else
        text << "Measure " << at.measure + 1 << ", beat " << at.beat + 1 << ", string "
             << static_cast<int>(controller_.track().tuningMidi.size()) - at.stringIndex;
    if (at.voice == 1)
        text << ", voice 2";

    // Say what a red measure lacks, in sixteenths where quarters do not divide.
    const auto* voice = edits::voiceAt(score, at.track, at.measure, at.voice);
    const auto& header = score.measures[static_cast<std::size_t>(at.measure)];
    if (voice != nullptr)
    {
        const auto fill = measureFill(*voice, header);
        if (fill == MeasureFill::underfull || fill == MeasureFill::overfull)
        {
            const auto difference = std::abs(beatSpans(*voice).back().end() - header.ticks());
            text << "    " << juce::String(static_cast<double>(difference) / kTicksPerQuarter, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".")
                 << (fill == MeasureFill::underfull ? " quarters missing in this measure" : " quarters too many in this measure");
        }
    }
    return text;
}

void EditorComponent::syncScrollBars()
{
    const auto visible = canvas_.visibleRange();
    horizontal_.setRangeLimits(0.0, juce::jmax(canvas_.contentWidth(), visible.getLength()), juce::dontSendNotification);
    horizontal_.setCurrentRange(visible, juce::dontSendNotification);
    const auto page = canvas_.getHeight() - ScoreCanvas::kHeaderHeight;
    vertical_.setRangeLimits(0.0, juce::jmax(canvas_.contentHeight(), page), juce::dontSendNotification);
    vertical_.setCurrentRange(canvas_.verticalScroll(), page, juce::dontSendNotification);
    vertical_.setVisible(canvas_.contentHeight() > page);
    tracks_.repaint();
}

void EditorComponent::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &horizontal_)
        canvas_.scrollTo(newRangeStart);
    else
        canvas_.scrollVerticallyTo(juce::roundToInt(newRangeStart));
}

void EditorComponent::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.background);
    const auto bar = getLocalBounds().removeFromBottom(kStatusHeight);
    g.setColour(palette.surface);
    g.fillRect(bar);
    g.setColour(palette.line);
    g.fillRect(bar.withHeight(1));
    g.setColour(palette.muted);
    g.setFont(Theme::uiFont(12.0f));
    g.drawText(status_, bar.withTrimmedLeft(14).withRight(notation_.getX() - 10), juce::Justification::centredLeft);
}

void EditorComponent::resized()
{
    auto area = getLocalBounds();
    auto bar = area.removeFromBottom(kStatusHeight).reduced(10, 5);
    paletteToggle_.setBounds(bar.removeFromRight(54));
    bar.removeFromRight(10);
    layOutSegments(bar.removeFromRight(120), { &zoomOut_, &zoomReset_, &zoomIn_ });
    bar.removeFromRight(10);
    layOutSegments(bar.removeFromRight(132), { &notation_, &tab_ });

    if (palette_.isVisible())
        palette_.setBounds(area.removeFromRight(juce::jmin(kPaletteWidth, area.getWidth() / 3)));
    auto left = area.removeFromLeft(juce::jmin(kTrackListWidth, area.getWidth() / 3));
    left.removeFromBottom(kScrollBar);
    tracks_.setBounds(left);
    horizontal_.setBounds(area.removeFromBottom(kScrollBar));
    vertical_.setBounds(area.withTrimmedTop(ScoreCanvas::kHeaderHeight).withLeft(area.getRight() - kScrollBar));
    canvas_.setBounds(area);
    vertical_.toFront(false);
    if (overlay_ != nullptr)
        overlay_->setBounds(getLocalBounds());
    syncScrollBars();
}

bool EditorComponent::keyPressed(const juce::KeyPress& key)
{
    if (overlay_ != nullptr)
        return false;
    const auto code = key.getKeyCode();
    if (!key.getModifiers().isAnyModifierKeyDown())
    {
        auto digit = -1;
        if (code >= '0' && code <= '9')
            digit = code - '0';
        else if (code >= juce::KeyPress::numberPad0 && code <= juce::KeyPress::numberPad9)
            digit = code - juce::KeyPress::numberPad0;
        if (digit >= 0)
        {
            controller_.typeDigit(digit, juce::Time::getMillisecondCounterHiRes());
            return true;
        }
    }
    return handlesShortcuts && commands_.keyPressed(key);
}

void EditorComponent::mouseDown(const juce::MouseEvent& e)
{
    // Text fields keep the focus they were clicked for.
    if (dynamic_cast<juce::TextEditor*>(e.originalComponent) == nullptr && overlay_ == nullptr)
        grabKeyboardFocus();
}

void EditorComponent::showContextMenu(juce::Point<int> at)
{
    juce::PopupMenu menu = commands_.menu(CommandMenu::edit);
    menu.addSeparator();
    menu.addSubMenu("Note", commands_.menu(CommandMenu::note));
    menu.addSubMenu("Beat", commands_.menu(CommandMenu::beat));
    menu.addSubMenu("Measure", commands_.menu(CommandMenu::measure));
    menu.addSubMenu("Label", commands_.menu(CommandMenu::label));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ at.x, at.y, 1, 1 }));
}

void EditorComponent::showInCallOut(std::unique_ptr<juce::Component> content, juce::Rectangle<int> anchor)
{
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(content), anchor, this);
    // Typing goes on in the score once the form is gone.
    juce::ModalComponentManager::getInstance()->attachCallback(&box, juce::ModalCallbackFunction::create(
        [editor = juce::Component::SafePointer<EditorComponent>(this)](int)
        {
            if (editor != nullptr && editor->isShowing())
                editor->grabKeyboardFocus();
        }));
}

void EditorComponent::showKeyMenu(juce::Rectangle<int> anchor)
{
    static constexpr const char* major[] { "Cb", "Gb", "Db", "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#" };
    static constexpr const char* minor[] { "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#", "G#", "D#", "A#" };
    const auto& header = controller_.score().measures[static_cast<std::size_t>(controller_.beats().first.measure)];
    juce::PopupMenu menu;
    for (const auto isMinor : { false, true })
    {
        if (isMinor)
            menu.addColumnBreak();
        menu.addSectionHeader(isMinor ? "Minor" : "Major");
        for (int fifths = 0; fifths <= 7; ++fifths)
            for (const auto sign : { 1, -1 })
            {
                if (fifths == 0 && sign < 0)
                    continue;
                const auto value = fifths * sign;
                const auto name = juce::String((isMinor ? minor : major)[value + 7]) + (isMinor ? " minor" : " major");
                const auto marks = value == 0 ? juce::String() : "   " + juce::String(fifths) + (sign > 0 ? " sharp" : " flat") + (fifths > 1 ? "s" : "");
                menu.addItem(name + marks, true, header.keySignature == value && header.minorKey == isMinor,
                             [this, value, isMinor] { controller_.setKeySignature(value, isMinor); });
            }
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(anchor)));
}

void EditorComponent::openDialog(EditorController::Dialog dialog)
{
    using Dialog = EditorController::Dialog;
    auto anchor = canvas_.cursorArea() + canvas_.getPosition();
    if (auto* button = palette_.anchorFor(dialog))
        anchor = getLocalArea(button, button->getLocalBounds());
    const auto& at = controller_.cursor();
    const auto& header = controller_.score().measures[static_cast<std::size_t>(at.measure)];
    const auto target = controller_.notes();
    const auto* beat = edits::beatAt(controller_.score(), target.beats.track, target.beats.voice, target.beats.first);
    const ScoreNote* note = nullptr;
    if (beat != nullptr && !beat->isRest())
        note = target.stringIndex == edits::NoteTarget::kAllStrings ? &beat->notes.back() : edits::noteAt(*beat, target.stringIndex);

    const auto ask = [&](const juce::String& title, const juce::String& initial, std::function<void(const juce::String&)> accept,
                         const juce::String& characters = {})
    {
        auto prompt = std::make_unique<TextPrompt>(title, initial, characters);
        prompt->onAccept = std::move(accept);
        showInCallOut(std::move(prompt), anchor);
    };

    switch (dialog)
    {
        case Dialog::text:
            ask("Text above this beat", juce::String::fromUTF8(controller_.state().text.c_str()),
                [this](const juce::String& text) { controller_.setText(text); });
            break;
        case Dialog::chord:
            ask("Chord name", juce::String::fromUTF8(controller_.state().chord.c_str()),
                [this](const juce::String& name) { controller_.setChordName(name); });
            break;
        case Dialog::label:
            ask("Label at measure " + juce::String(at.measure + 1), juce::String::fromUTF8(header.label.c_str()),
                [this, measure = at.measure](const juce::String& text) { controller_.setLabel(measure, text); });
            break;
        case Dialog::tempo:
            ask("Quarter notes per minute from measure " + juce::String(controller_.beats().first.measure + 1),
                juce::String(controller_.score().tempoAt(controller_.beats().first.measure), 1).trimCharactersAtEnd("0").trimCharactersAtEnd("."),
                [this](const juce::String& text)
                {
                    const auto bpm = text.replaceCharacter(',', '.').getDoubleValue();
                    if (text.trim().isEmpty() && controller_.beats().first.measure > 0)
                        controller_.setTempo({}); // no change here any more
                    else if (bpm > 0.0)
                        controller_.setTempo(juce::jlimit(20.0, 400.0, bpm));
                }, "0123456789.,");
            break;
        case Dialog::timeSignature:
        {
            auto panel = std::make_unique<TimeSignaturePanel>(header.numerator, header.denominator);
            panel->onChange = [this](int n, int d) { controller_.setTimeSignature(n, d); };
            showInCallOut(std::move(panel), anchor);
            break;
        }
        case Dialog::keySignature:
            showKeyMenu(anchor);
            break;
        case Dialog::bend:
        case Dialog::tremoloBar:
        {
            if (note == nullptr)
                break;
            const auto isBend = dialog == Dialog::bend;
            auto curve = isBend ? note->bend : note->tremoloBar;
            auto panel = std::make_unique<CurveEditor>(isBend ? CurveEditor::Kind::bend : CurveEditor::Kind::tremoloBar, std::move(curve));
            panel->onChange = [this, isBend](const std::vector<CurvePoint>& changed)
            {
                isBend ? controller_.setBend(changed) : controller_.setTremoloBar(changed);
            };
            showInCallOut(std::move(panel), anchor);
            break;
        }
        case Dialog::grace:
        {
            if (note == nullptr)
                break;
            auto panel = std::make_unique<GracePanel>(note->grace, note->fret);
            panel->onChange = [this](const std::optional<GraceNote>& grace) { controller_.setGrace(grace); };
            showInCallOut(std::move(panel), anchor);
            break;
        }
        case Dialog::trill:
        {
            if (note == nullptr)
                break;
            auto panel = std::make_unique<TrillPanel>(note->trillFret >= 0 ? note->trillFret - note->fret : 0, note->trillDenominator);
            panel->onChange = [this](int frets, int denominator) { controller_.setTrill(frets, denominator); };
            showInCallOut(std::move(panel), anchor);
            break;
        }
        case Dialog::trackProperties: showTrackForm(false); break;
        case Dialog::newTrack: showTrackForm(true); break;
    }
}

void EditorComponent::showTrackForm(bool newTrack)
{
    const auto index = controller_.cursor().track;
    auto initial = newTrack ? edits::TrackProperties() : edits::propertiesOf(controller_.track());
    if (newTrack)
        initial.name = ("Track " + juce::String(controller_.score().tracks.size() + 1)).toStdString();
    auto form = std::make_unique<TrackPropertiesPanel>(newTrack ? "New track" : "Track properties", newTrack ? "Add track" : "Apply", initial);
    form->onAccept = [this, newTrack, index](const edits::TrackProperties& result)
    {
        const auto accepted = result; // the form goes away first
        closeOverlay();
        if (newTrack)
            controller_.addTrack(accepted);
        else
            controller_.setTrackProperties(index, accepted);
    };
    form->onCancel = [this] { closeOverlay(); };
    auto& shown = *form;
    overlay_ = std::make_unique<Overlay>(std::move(form));
    addAndMakeVisible(*overlay_);
    overlay_->setBounds(getLocalBounds());
    if (isShowing())
        shown.grabKeyboardFocus();
}

void EditorComponent::closeOverlay()
{
    // Called from a button inside the form, so let that call finish before deleting it.
    if (overlay_ == nullptr)
        return;
    removeChildComponent(overlay_.get());
    juce::MessageManager::callAsync([gone = std::shared_ptr<Overlay>(std::move(overlay_))] {});
    if (isShowing())
        grabKeyboardFocus();
}

} // namespace toanjam
