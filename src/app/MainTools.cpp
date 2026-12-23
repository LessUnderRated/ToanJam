#include "app/MainComponent.h"

#include "app/FileAssociation.h"
#include "app/GuitarInput.h"
#include "app/Preferences.h"
#include "app/ToolWindow.h"
#include "modules/NoteEntry.h"
#include "plugins/PluginManager.h"
#include "tools/ChordBrowser.h"
#include "tools/ScaleBrowser.h"
#include "tools/SpeedTrainerPanel.h"

// The floating tools and the preferences window.
namespace toanjam
{

namespace
{
constexpr auto kPluginsPage = "Plugins";

struct Accent
{
    const char* name;
    juce::uint32 argb;
};
constexpr Accent kAccents[] {
    { "Turquoise", 0xff1fcfa8 }, { "Blue", 0xff3d9bff }, { "Green", 0xff57c75f }, { "Yellow", 0xffe5c84b },
    { "Orange", 0xffe5873d }, { "Red", 0xfff0605f }, { "Pink", 0xfff06ba8 }, { "Purple", 0xffa98bff },
};

// Any colour at all; the window follows while it is dragged.
class AccentPicker final : public juce::ColourSelector,
                           private juce::ChangeListener
{
public:
    AccentPicker(juce::Colour start, std::function<void(juce::Colour)> picked)
        : ColourSelector(showColourAtTop | editableColour | showColourspace)
        , picked_(std::move(picked))
    {
        setCurrentColour(start, juce::dontSendNotification);
        setSize(260, 280);
        addChangeListener(this);
    }
    ~AccentPicker() override { removeChangeListener(this); }

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { picked_(getCurrentColour()); }

    std::function<void(juce::Colour)> picked_;
};
}

void MainComponent::loadPanelSettings()
{
    const auto& stored = settings_.values();
    PanelSettings::Values values;
    values.leftHanded = stored.getBoolValue("leftHandedNeck", false);
    values.middleCOctave = juce::jlimit(3, 5, stored.getIntValue("middleCOctave", 4));
    values.labels = stored.getBoolValue("intervalLabels", false) ? NoteLabels::intervals : NoteLabels::names;
    panelSettings_->set(values);
}

void MainComponent::savePanelSettings()
{
    const auto& values = panelSettings_->values();
    auto& stored = settings_.values();
    stored.setValue("leftHandedNeck", values.leftHanded);
    stored.setValue("middleCOctave", values.middleCOctave);
    stored.setValue("intervalLabels", values.labels == NoteLabels::intervals);
}

bool MainComponent::isToolShowing(juce::CommandID command) const
{
    const auto tool = tools_.find(command);
    return tool != tools_.end() && tool->second != nullptr && tool->second->isVisible();
}

std::unique_ptr<juce::Component> MainComponent::makeTool(juce::CommandID command)
{
    if (command == transportTrainer)
    {
        auto trainer = std::make_unique<SpeedTrainerPanel>(document_, transport_);
        trainer->setSize(620, 300);
        return trainer;
    }
    if (command == toolsTuner)
    {
        auto tuner = std::make_unique<LiveTuner>(document_, transport_);
        tuner->tuner().setReferenceHz(settings_.values().getDoubleValue("tunerReference", 440.0));
        tuner->tuner().onReferenceChanged = [this](double hertz) { settings_.values().setValue("tunerReference", hertz); };
        return tuner;
    }
    if (command == toolsScales)
    {
        auto scales = std::make_unique<ScaleBrowser>(document_);
        scales->onPrint = [this](const juce::Image& page) { files_.printImage(page, "Scale"); };
        scales->setSize(980, 330);
        return scales;
    }

    if (command == optionsPreferences)
        return makePreferences();

    auto chords = std::make_unique<ChordBrowser>(document_);
    chords->onInsert = [this](const ScoreChord& chord) { insertChord(chord); };
    chords->setSize(900, 600);
    return chords;
}

std::unique_ptr<juce::Component> MainComponent::makePreferences()
{
    auto general = std::make_unique<SettingsPage>();
    general->addHeading("Appearance");
    general->addChoice("Theme", { "Dark", "Light" }, theme_.isDark() ? 0 : 1, [this](int index) { setDarkTheme(index == 0); });
    juce::StringArray accents;
    auto accent = -1;
    for (const auto& preset : kAccents)
    {
        if (theme_.accent() == juce::Colour(preset.argb))
            accent = accents.size();
        accents.add(preset.name);
    }
    if (accent < 0)
    {
        accent = accents.size();
        accents.add("Custom");
    }
    general->addChoice("Accent colour", accents, accent, [this](int index)
    {
        if (index < static_cast<int>(std::size(kAccents)))
            setAccent(juce::Colour(kAccents[index].argb));
    });
    general->addButton("Any other accent colour", "Choose...", [this] { chooseAccent(); });
    general->addHeading("Instrument");
    general->addSwitch("Left-handed fretboard and piano tools", panelSettings_->values().leftHanded, [this](bool on)
    {
        auto values = panelSettings_->values();
        values.leftHanded = on;
        panelSettings_->set(values);
    });
    general->addChoice("Middle C is called", { "C3", "C4", "C5" }, panelSettings_->values().middleCOctave - 3, [this](int index)
    {
        auto values = panelSettings_->values();
        values.middleCOctave = index + 3;
        panelSettings_->set(values);
    });
    general->addHeading("Computer");
    general->addSwitch("Keep the screen on while playing", settings_.values().getBoolValue("keepScreenOn", true),
                       [this](bool on) { settings_.values().setValue("keepScreenOn", on); });
#if JUCE_WINDOWS
    general->addButton("Open .psarc files with ToanJam", "Set as default", [] { associatePsarcFiles(); });
#endif

    auto about = std::make_unique<SettingsPage>();
    about->addHeading("ToanJam " TOANJAM_VERSION);
    about->addText("A free guitar practice app: play along, read tab and write your own.\n"
                   "\n"
                   "Free software under the GNU Affero General Public License 3.\n"
                   "It comes with no warranty.");
    about->addButton("Source code", "Open on GitHub",
                     [] { juce::URL("https://github.com/LessUnderRated/ToanJam").launchInDefaultBrowser(); });

    auto preferences = std::make_unique<Preferences>();
    preferences->addPage("General", std::move(general));
    preferences->addPage("Audio", std::make_unique<AudioPage>(transport_));
    preferences->addPage("Recording", recording_.makePage());
    preferences->addPage(kPluginsPage, std::make_unique<PluginManager>(plugins_.host().library()));
    preferences->addPage("Shortcuts", std::make_unique<juce::KeyMappingEditorComponent>(*commands_.getKeyMappings(), true));
    preferences->addPage("About", std::move(about));
    return preferences;
}

void MainComponent::showPluginPreferences()
{
    auto& window = toolWindow(optionsPreferences);
    if (auto* preferences = dynamic_cast<Preferences*>(window.getContentComponent()))
        preferences->showPage(kPluginsPage);
    window.setVisible(true);
}

void MainComponent::setDarkTheme(bool dark)
{
    theme_.setDark(dark);
    settings_.values().setValue("darkTheme", dark);
    applyTheme();
}

void MainComponent::setAccent(juce::Colour colour)
{
    theme_.setAccent(colour);
    settings_.values().setValue("accentColour", colour.toString());
    applyTheme();
}

void MainComponent::chooseAccent()
{
    auto picker = std::make_unique<AccentPicker>(theme_.accent(), [safe = juce::Component::SafePointer(this)](juce::Colour colour)
    {
        if (safe != nullptr)
            safe->setAccent(colour);
    });
    picker->setLookAndFeel(&theme_);
    const auto anchor = toolWindow(optionsPreferences).getScreenBounds();
    juce::CallOutBox::launchAsynchronously(std::move(picker), anchor.withSizeKeepingCentre(1, 1), nullptr).setAlwaysOnTop(true);
}

void MainComponent::applyTheme()
{
    const auto dark = theme_.isDark();
    sendLookAndFeelChange();
    for (auto& [command, window] : tools_)
        if (window != nullptr)
        {
            window->sendLookAndFeelChange();
            applyTitleBarTheme(*window, dark);
        }
    if (onThemeChanged)
        onThemeChanged(dark);
}

juce::DocumentWindow& MainComponent::toolWindow(juce::CommandID command)
{
    auto& window = tools_[command];
    if (command == optionsPreferences && !isToolShowing(command))
        window = nullptr; // its values may have changed elsewhere since it was built
    if (window == nullptr)
    {
        juce::ApplicationCommandInfo info(command);
        getCommandInfo(command, info);
        window = std::make_unique<ToolWindow>(info.shortName, makeTool(command), commands_.getKeyMappings(), *this);
    }
    return *window;
}

void MainComponent::toggleTool(juce::CommandID command)
{
    auto& window = toolWindow(command);
    window.setVisible(!window.isVisible());
}

void MainComponent::insertChord(const ScoreChord& chord)
{
    const auto at = document_.cursor();
    const auto inserted = editNotes(document_, "Insert chord", [&](Score& score)
    {
        const auto first = std::find_if(chord.frets.begin(), chord.frets.end(), [](int fret) { return fret >= 0; });
        if (first == chord.frets.end())
            return false;

        auto& track = score.tracks[at.track];
        auto& beats = track.measures[static_cast<std::size_t>(at.measure)]
                          .voices[static_cast<std::size_t>(at.voice)].beats;
        const auto index = static_cast<std::size_t>(at.beat);
        // An empty spot first gets a beat of the chosen length; a filled one keeps its rhythm.
        if ((index >= beats.size() || beats[index].isRest())
            && !toggleNote(score, at, { static_cast<int>(first - chord.frets.begin()), *first },
                           panelSettings_->values().entryDuration))
            return false;

        auto& beat = beats[index];
        beat.notes.clear();
        for (std::size_t s = 0; s < chord.frets.size(); ++s)
        {
            if (chord.frets[s] < 0)
                continue;
            ScoreNote note;
            note.stringIndex = static_cast<int>(s);
            note.fret = chord.frets[s];
            beat.notes.push_back(note);
        }
        beat.chord = chord;
        dropBrokenTies(track, at.measure, at.voice);
        return true;
    });
    if (!inserted)
        showError("Could not insert the chord", "There is no room for a note at the cursor.");
}

} // namespace toanjam

