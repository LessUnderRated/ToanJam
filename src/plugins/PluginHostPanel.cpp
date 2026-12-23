#include "plugins/PluginHostPanel.h"

#include "app/Theme.h"
#include "plugins/PluginPicker.h"

namespace toanjam
{

namespace
{
constexpr int kToolbarHeight = 36;
constexpr int kNoMidiId = 1;
constexpr int kAbsentMidiId = 2;
constexpr int kFirstMidiId = 3;
constexpr auto kChainFiles = "*.toanchain";
} // namespace

PluginHostPanel::PluginHostPanel(PluginHost& host, juce::KeyListener* shortcuts)
    : host_(host)
    , input_(*host.chain(), false)
    , output_(*host.chain(), true)
    , canvas_(*host.chain())
    , windows_(*host.chain(), *this, shortcuts)
    , midiList_(juce::MidiDeviceListConnection::make([this] { fillMidiBox(); }))
    , timer_(*this, 30, [this]
      {
          const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
          advance(juce::jlimit(0.0, 0.25, now - std::exchange(lastFrameSec_, now)));
      })
{
    midiLabel_.setFont(Theme::uiFont(13.0f));
    midiLabel_.setBorderSize({});
    midiBox_.setTitle("MIDI input");
    midiBox_.setTooltip("The keyboard or controller that plays the instruments here");
    midiBox_.onChange = [this]
    {
        const auto id = midiBox_.getSelectedId();
        if (id == kNoMidiId)
            host_.setMidiInput({}, {});
        else if (id >= kFirstMidiId)
            host_.setMidiInput(midiDevices_[id - kFirstMidiId].identifier, midiDevices_[id - kFirstMidiId].name);
    };
    add_.setTooltip("Add a plugin to the end of the chain");
    add_.onClick = [this] { addPlugin(add_.getScreenBounds(), std::nullopt); };
    open_.onClick = [this] { openChain(); };
    save_.onClick = [this] { saveChain(); };
    manage_.setTooltip("Scan for plugins and choose which ones to offer");
    latency_.setFont(Theme::uiFont(12.0f));
    latency_.setJustificationType(juce::Justification::centredRight);
    latency_.setTooltip("How much later the sound leaves the plugins");

    canvas_.onOpenEditor = [this](int id, bool plain) { windows_.open(id, plain); };
    canvas_.onAddPlugin = [this](juce::Rectangle<int> area, std::optional<ChainWire> into)
    { addPlugin(canvas_.localAreaToGlobal(area), into); };

    for (auto* child : std::initializer_list<juce::Component*> { &input_, &output_, &canvas_, &midiLabel_, &midiBox_, &add_, &open_, &save_, &latency_ })
        addAndMakeVisible(child);
    addChildComponent(manage_);
    fillMidiBox();
}

PluginHostPanel::~PluginHostPanel() = default;

void PluginHostPanel::setManagePluginsAction(std::function<void()> action)
{
    manage_.setVisible(action != nullptr);
    manage_.onClick = std::move(action);
    resized();
}

void PluginHostPanel::fillMidiBox()
{
    midiDevices_ = juce::MidiInput::getAvailableDevices();
    shownMidiInput_ = host_.midiInput();
    midiBox_.clear(juce::dontSendNotification);
    midiBox_.addItem("No MIDI input", kNoMidiId);
    for (int i = 0; i < midiDevices_.size(); ++i)
    {
        midiBox_.addItem(midiDevices_[i].name, kFirstMidiId + i);
        if (midiDevices_[i].identifier == host_.midiInput())
            midiBox_.setSelectedId(kFirstMidiId + i, juce::dontSendNotification);
    }
    if (host_.midiInput().isEmpty())
    {
        midiBox_.setSelectedId(kNoMidiId, juce::dontSendNotification);
    }
    else if (midiBox_.getSelectedId() == 0)
    {
        midiBox_.addItem(host_.midiInputName() + " (not connected)", kAbsentMidiId);
        midiBox_.setSelectedId(kAbsentMidiId, juce::dontSendNotification);
    }
}

void PluginHostPanel::advance(double elapsedSec)
{
    input_.advance(elapsedSec);
    output_.advance(elapsedSec);

    if (shownMidiInput_ != host_.midiInput()) // settings were restored
        fillMidiBox();
    midiLitSec_ = host_.chain()->consumeMidiActivity() ? 0.15 : juce::jmax(0.0, midiLitSec_ - elapsedSec);
    canvas_.setMidiActive(midiLitSec_ > 0.0);

    const auto late = host_.chain()->getLatencySamples() * 1000.0 / host_.chain()->preparedRate();
    latency_.setText(late > 0.0 ? "Latency " + juce::String(late, 1) + " ms" : juce::String(), juce::dontSendNotification);
}

// ---------------------------------------------------------------- Plugins and files

void PluginHostPanel::addPlugin(juce::Rectangle<int> screenArea, std::optional<ChainWire> into)
{
    PluginPicker::show(host_.library(), *this, screenArea,
                       [self = juce::Component::SafePointer<PluginHostPanel>(this), into](const juce::PluginDescription& plugin)
    {
        if (self == nullptr)
            return;
        juce::MouseCursor::showWaitCursor();
        juce::String problem;
        const auto id = self->host_.addPlugin(plugin, into, problem);
        juce::MouseCursor::hideWaitCursor();
        if (id == 0)
            return self->complain(plugin.name + " could not be opened", problem);
        self->canvas_.selectNode(id);
        self->windows_.open(id);
    });
}

void PluginHostPanel::openChain()
{
    chooser_ = std::make_unique<juce::FileChooser>("Open a plugin chain", juce::File(), kChainFiles);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this](const juce::FileChooser& chooser)
    {
        if (const auto file = chooser.getResult(); file != juce::File())
            if (const auto problem = host_.loadChain(file); problem.isNotEmpty())
                complain("The chain could not be opened", problem);
    });
}

void PluginHostPanel::saveChain()
{
    chooser_ = std::make_unique<juce::FileChooser>("Save the plugin chain", juce::File(), kChainFiles);
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this](const juce::FileChooser& chooser)
    {
        if (const auto file = chooser.getResult(); file != juce::File())
            if (const auto problem = host_.saveChain(file.withFileExtension("toanchain")); problem.isNotEmpty())
                complain("The chain could not be saved", problem);
    });
}

void PluginHostPanel::complain(const juce::String& title, const juce::String& problem)
{
    juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::WarningIcon, title, problem, {}, this),
                                 nullptr);
}

// ---------------------------------------------------------------- Looks

void PluginHostPanel::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.line);
    g.fillRect(0, kToolbarHeight - 1, getWidth(), 1);
}

void PluginHostPanel::resized()
{
    // The strips take the full height, since faders need it most when the dock is low.
    auto area = getLocalBounds();
    input_.setBounds(area.removeFromLeft(ChainStrip::kWidth));
    output_.setBounds(area.removeFromRight(ChainStrip::kWidth));
    auto bar = area.removeFromTop(kToolbarHeight).withTrimmedBottom(1).reduced(10, 0);
    canvas_.setBounds(area);

    const auto place = [&](juce::Component& component, int width, int gap)
    {
        component.setBounds(bar.removeFromLeft(width).withSizeKeepingCentre(width, 24));
        bar.removeFromLeft(gap);
    };
    place(add_, 92, 10);
    place(open_, 26, 2);
    place(save_, 26, 18);
    const auto labelled = bar.getWidth() > 420;
    midiLabel_.setVisible(labelled);
    if (labelled)
        place(midiLabel_, 32, 6);
    place(midiBox_, juce::jlimit(110, 200, bar.getWidth() / 3), 10);
    if (manage_.isVisible())
        manage_.setBounds(bar.removeFromRight(118).withSizeKeepingCentre(118, 24));
    bar.removeFromRight(10);
    latency_.setBounds(bar.removeFromRight(juce::jmin(120, bar.getWidth())));
}

} // namespace toanjam
