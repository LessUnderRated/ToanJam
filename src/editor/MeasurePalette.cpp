#include "editor/PaletteComponent.h"

namespace toanjam
{

namespace
{
juce::String keyName(int fifths, bool minor)
{
    static constexpr const char* names[] { "Fb", "Cb", "Gb", "Db", "Ab", "Eb", "Bb", "F", "C", "G", "D",
                                           "A",  "E",  "B",  "F#", "C#", "G#", "D#", "A#" };
    const auto index = juce::jlimit(0, static_cast<int>(std::size(names)) - 1, fifths + 8 + (minor ? 3 : 0));
    return juce::String(names[index]) + (minor ? " minor" : " major");
}

// Section labels of the song: click to go there, double-click to rename.
class LabelList final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit LabelList(EditorController& controller) : controller_(controller)
    {
        list_.setModel(this);
        list_.setRowHeight(24);
        list_.setWantsKeyboardFocus(false);
        list_.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible(list_);
    }

    void refresh()
    {
        measures_ = controller_.labelledMeasures();
        list_.updateContent();
        list_.repaint();
    }

    void resized() override { list_.setBounds(getLocalBounds()); }

private:
    int getNumRows() override { return static_cast<int>(measures_.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (row >= getNumRows())
            return;
        const auto& palette = Theme::of(*this);
        const auto measure = measures_[static_cast<std::size_t>(row)];
        const auto here = measure == controller_.cursor().measure;
        if (here)
            g.fillAll(palette.hover);
        g.setFont(Theme::uiFont(12.5f));
        g.setColour(palette.muted);
        g.drawText(juce::String(measure + 1), 0, 0, 34, height, juce::Justification::centredRight);
        g.setColour(palette.text);
        g.drawText(juce::String::fromUTF8(controller_.score().measures[static_cast<std::size_t>(measure)].label.c_str()),
                   46, 0, width - 50, height, juce::Justification::centredLeft);
    }

    void paint(juce::Graphics& g) override
    {
        if (!measures_.empty())
            return;
        g.fillAll(Theme::of(*this).background);
        g.setColour(Theme::of(*this).muted);
        g.setFont(Theme::uiFont(12.0f));
        g.drawText("No labels yet", getLocalBounds(), juce::Justification::centred);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent&) override
    {
        controller_.goToMeasure(measures_[static_cast<std::size_t>(row)]);
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
    {
        controller_.goToMeasure(measures_[static_cast<std::size_t>(row)]);
        if (controller_.onDialog)
            controller_.onDialog(EditorController::Dialog::label);
    }

    EditorController& controller_;
    juce::ListBox list_;
    std::vector<int> measures_;
};

class MeasurePage final : public PalettePage
{
public:
    MeasurePage(EditorController& controller, EditorCommands& commands)
        : PalettePage(controller, commands), labels_(controller)
    {
        auto& add = action("Add", [this] { showAddMenu(); });
        add.setDropDown(true);
        addButton_ = &add;
        row({ &add, &command(measureClear, "Clear"), &command(measureDelete, "Delete") });

        const auto header = [this]() -> const MeasureHeader&
        {
            return controller_.score().measures[static_cast<std::size_t>(controller_.beats().first.measure)];
        };
        auto& clef = choices({}, CommandMenu::measure, "Clef");
        clef.isOn = nullptr;
        clef.currentText = [this]
        {
            const auto& measures = controller_.track().measures;
            if (controller_.track().percussion)
                return juce::String("Percussion");
            switch (measures[static_cast<std::size_t>(controller_.cursor().measure)].clef)
            {
                case Clef::bass: return juce::String("Bass");
                case Clef::alto: return juce::String("Alto");
                case Clef::tenor: return juce::String("Tenor");
                case Clef::percussion: return juce::String("Percussion");
                case Clef::treble: break;
            }
            return juce::String("Treble");
        };
        value("Clef", clef);
        auto& key = command(measureKey, {});
        key.isOn = nullptr;
        key.currentText = [header] { return keyName(header().keySignature, header().minorKey); };
        value("Key signature", key);
        auto& time = command(measureTime, {});
        time.isOn = nullptr;
        time.currentText = [header] { return juce::String(header().numerator) + " / " + juce::String(header().denominator); };
        value("Time signature", time);
        auto& tempo = command(measureTempo, {});
        tempo.isOn = nullptr;
        tempo.currentText = [this]
        {
            const auto bpm = controller_.score().tempoAt(controller_.beats().first.measure);
            return juce::String(bpm, std::abs(bpm - std::round(bpm)) < 0.05 ? 0 : 1) + " bpm";
        };
        value("Tempo", tempo);
        auto& feel = choices({}, CommandMenu::measure, "Triplet feel");
        feel.isOn = nullptr;
        feel.currentText = [header]
        {
            return juce::String(header().tripletFeel == TripletFeel::eighth ? "Eighths"
                                : header().tripletFeel == TripletFeel::sixteenth ? "Sixteenths" : "None");
        };
        value("Triplet feel", feel);

        section("Repeat");
        row({ &command(measureRepeatOpen, "Start"), &choices("Ending", CommandMenu::measure, "Alternate ending"),
              &choices("End", CommandMenu::measure, "Repeat end") });

        section("Labels");
        row({ &command(labelFirst, "First"), &command(labelPrevious, "Prev"), &command(labelNext, "Next"),
              &command(labelLast, "Last") });
        block(labels_, 24 * 6);
        auto& edit = command(labelEdit, {});
        edit.currentText = [this]
        {
            const auto& measure = controller_.score().measures[static_cast<std::size_t>(controller_.cursor().measure)];
            return juce::String(measure.label.empty() ? "Add here" : "Rename");
        };
        row({ &edit, &command(labelDelete, "Delete") });
    }

    void refresh() override
    {
        PalettePage::refresh();
        labels_.refresh();
    }

private:
    void showAddMenu()
    {
        auto menu = juce::PopupMenu();
        const auto item = [&](juce::CommandID id)
        {
            const auto* entry = commands_.find(id);
            juce::PopupMenu::Item added(entry->name);
            added.action = [this, id] { commands_.run(id); };
            added.setID(id);
            menu.addItem(added);
        };
        item(measureAppend);
        item(measureInsertBefore);
        item(measureInsertAfter);
        menu.addSeparator();
        for (const auto count : { 4, 8, 16 })
            menu.addItem("Add " + juce::String(count) + " at the end", [this, count]
                         { controller_.addMeasures(static_cast<int>(controller_.score().measures.size()), count); });
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addButton_));
    }

    LabelList labels_;
    PaletteButton* addButton_ = nullptr;
};
} // namespace

std::unique_ptr<PalettePage> makeMeasurePage(EditorController& controller, EditorCommands& commands)
{
    return std::make_unique<MeasurePage>(controller, commands);
}

} // namespace toanjam
