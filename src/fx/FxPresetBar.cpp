#include "fx/FxPresetBar.h"

#include "app/Icons.h"
#include "app/Theme.h"
#include "editor/EditorPanels.h"
#include "fx/FxPresetBrowser.h"

namespace toanjam
{

namespace
{
constexpr int kButtonHeight = 24;
constexpr juce::uint32 kMessageMs = 6000;
constexpr const char* kPresetFiles = "*.json";
} // namespace

// The preset's name; a click opens the list.
class FxPresetBar::NameButton final : public juce::Button
{
public:
    NameButton() : juce::Button("Preset") { setTooltip("Choose a preset (Ctrl+F searches)"); }

    void show(const juce::String& name, bool edited)
    {
        setTitle("Preset " + name + (edited ? ", edited" : ""));
        if (name == name_ && edited == edited_)
            return;
        name_ = name;
        edited_ = edited;
        repaint();
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto& palette = Theme::of(*this);
        g.setColour(highlighted || down ? palette.hover : palette.raised);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 5.0f);
        if (hasKeyboardFocus(false))
        {
            g.setColour(palette.accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 5.0f, 1.5f);
        }
        auto area = getLocalBounds().withTrimmedLeft(10).withTrimmedRight(4);
        drawIcon(g, Icon::chevronDown, area.removeFromRight(20).toFloat().withSizeKeepingCentre(16.0f, 16.0f), palette.muted);
        const auto font = Theme::uiFont(14.0f, true);
        if (edited_)
        {
            g.setColour(palette.muted);
            g.setFont(Theme::uiFont(11.5f));
            g.drawText("edited", area.removeFromRight(42), juce::Justification::centredRight, false);
            area.removeFromRight(6);
        }
        g.setColour(palette.text);
        g.setFont(font);
        g.drawText(name_, area, juce::Justification::centredLeft, true);
    }

private:
    juce::String name_;
    bool edited_ = false;
};

FxPresetBar::FxPresetBar(FxSession& session) : session_(session), name_(std::make_unique<NameButton>())
{
    previous_.onClick = [this] { session_.step(-1); };
    next_.onClick = [this] { session_.step(1); };
    name_->onClick = [this] { openBrowser(); };
    save_.onClick = [this] { saveOrAsk(); };
    more_.onClick = [this] { showMenu(); };
    songParts_.onClick = [this]
    {
        if (onSongParts)
            onSongParts();
    };
    slotA_.onClick = [this] { session_.selectSlot(0); };
    slotB_.onClick = [this] { session_.selectSlot(1); };
    copy_.onClick = [this] { session_.copyToOtherSlot(); };
    bypass_.onClick = [this] { session_.setBypassed(!session_.isBypassed()); };
    slotA_.setConnectedEdges(juce::Button::ConnectedOnRight);
    slotB_.setConnectedEdges(juce::Button::ConnectedOnLeft);

    for (auto* child : std::initializer_list<juce::Component*> { &previous_, &next_, name_.get(), &save_, &more_, &songParts_,
                                                                 &slotA_, &slotB_, &copy_, &bypass_ })
        addAndMakeVisible(*child);
    refresh(0);
}

FxPresetBar::~FxPresetBar() = default;

void FxPresetBar::refresh(int presetsInSong)
{
    const auto dirty = session_.isDirty();
    name_->show(session_.presetName(), dirty);
    save_.setEnabled(dirty);
    songParts_.setButtonText(presetsInSong > 0 ? "Song parts: " + juce::String(presetsInSong) : "Song parts");
    slotA_.setToggleState(session_.slot() == 0, juce::dontSendNotification);
    slotB_.setToggleState(session_.slot() == 1, juce::dontSendNotification);
    const juce::String other = session_.slot() == 0 ? "B" : "A";
    copy_.setButtonText("Copy to " + other);
    copy_.setTooltip("Make version " + other + " the same as this one");
    bypass_.setToggleState(session_.isBypassed(), juce::dontSendNotification);
}

void FxPresetBar::setClipping(bool clipping)
{
    const auto expired = message_.isNotEmpty() && juce::Time::getMillisecondCounter() > messageUntil_;
    if (expired)
        message_.clear();
    if (std::exchange(clipping_, clipping) != clipping || expired)
        repaint();
}

void FxPresetBar::report(const juce::Result& result)
{
    message_ = result.getErrorMessage();
    messageUntil_ = juce::Time::getMillisecondCounter() + kMessageMs;
    repaint();
}

// ---------------------------------------------------------------- What the buttons do

void FxPresetBar::openBrowser()
{
    juce::CallOutBox::launchAsynchronously(std::make_unique<FxPresetBrowser>(session_), name_->getScreenBounds(), nullptr);
}

void FxPresetBar::saveOrAsk()
{
    if (!session_.isFactory())
        return report(session_.save());
    askForName("Save as a preset of your own", session_.library().freeName(session_.presetName()),
               [this](const juce::String& name) { return session_.saveAs(name); });
}

void FxPresetBar::askForName(const juce::String& title, const juce::String& initial, std::function<juce::Result(const juce::String&)> accept)
{
    auto prompt = std::make_unique<TextPrompt>(title, initial);
    prompt->onAccept = [bar = juce::WeakReference(this), accept = std::move(accept)](const juce::String& name)
    {
        if (bar != nullptr)
            bar->report(accept(name));
    };
    juce::CallOutBox::launchAsynchronously(std::move(prompt), name_->getScreenBounds(), nullptr);
}

void FxPresetBar::askToDelete()
{
    const auto options = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::QuestionIcon, "Delete preset",
                                                                      "Delete \"" + session_.presetName() + "\"? This cannot be undone.", "Delete", "Cancel", this);
    juce::AlertWindow::showAsync(options, [bar = juce::WeakReference(this), name = session_.presetName()](int choice)
    {
        if (bar != nullptr && choice == 1 && bar->session_.presetName() == name)
            bar->report(bar->session_.remove());
    });
}

void FxPresetBar::choose(const juce::String& title, const juce::File& start, int browserFlags, std::function<void(const juce::File&)> chosen)
{
    chooser_ = std::make_unique<juce::FileChooser>(title, start, kPresetFiles);
    chooser_->launchAsync(browserFlags, [chosen = std::move(chosen)](const juce::FileChooser& chooser)
    {
        if (const auto file = chooser.getResult(); file != juce::File())
            chosen(file);
    });
}

void FxPresetBar::importFile(const juce::File& file) { report(session_.importFrom(file)); }

void FxPresetBar::showMenu()
{
    using Browser = juce::FileBrowserComponent;
    const auto own = !session_.isFactory();
    const auto documents = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    juce::PopupMenu menu;
    menu.addItem("Save as...", [this]
    {
        askForName("Save as a preset of your own", session_.library().freeName(session_.presetName()),
                   [this](const juce::String& name) { return session_.saveAs(name); });
    });
    menu.addItem("Undo all changes", session_.isDirty() && session_.library().find(session_.presetName()) != nullptr, false, [this] { session_.revert(); });
    menu.addSeparator();
    menu.addItem("Rename...", own, false, [this]
    {
        askForName("New name", session_.presetName(), [this](const juce::String& name) { return session_.rename(name); });
    });
    menu.addItem("Duplicate", [this] { report(session_.duplicate()); });
    menu.addItem("Delete...", own, false, [this] { askToDelete(); });
    menu.addSeparator();
    menu.addItem("Import...", [this, documents]
    {
        choose("Import a preset", documents, Browser::openMode | Browser::canSelectFiles, [this](const juce::File& file) { importFile(file); });
    });
    menu.addItem("Export...", [this, documents]
    {
        choose("Export this preset", documents.getChildFile(juce::File::createLegalFileName(session_.presetName()) + ".json"),
               Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting,
               [this](const juce::File& file) { report(session_.exportTo(file.withFileExtension("json"))); });
    });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(more_).withDeletionCheck(*this));
}

// ---------------------------------------------------------------- Looks

void FxPresetBar::resized()
{
    auto area = getLocalBounds().withSizeKeepingCentre(getWidth(), kButtonHeight);
    const auto place = [&area](juce::Component& component, int width, int gap)
    {
        component.setBounds(area.removeFromLeft(width));
        area.removeFromLeft(gap);
    };
    const auto wide = getWidth() >= 1000;
    place(previous_, 24, 2);
    place(next_, 24, 6);
    place(*name_, juce::jlimit(200, 300, getWidth() / 4), 6);
    place(save_, 52, 4);
    place(more_, 52, 12);

    const auto placeRight = [&area](juce::Component& component, int width, int gap)
    {
        component.setBounds(area.removeFromRight(width));
        area.removeFromRight(gap);
    };
    placeRight(bypass_, 64, 14);
    copy_.setVisible(wide);
    if (wide)
        placeRight(copy_, 78, 6);
    placeRight(slotB_, 28, 0);
    placeRight(slotA_, 28, 14);
    placeRight(songParts_, 104, 12);
    messageArea_ = area;
}

void FxPresetBar::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    if (!clipping_ && message_.isEmpty())
        return;
    const auto font = Theme::uiFont(12.5f, clipping_);
    const auto fits = [&](const juce::String& text) { return juce::GlyphArrangement::getStringWidth(font, text) + 20.0f <= static_cast<float>(messageArea_.getWidth()); };
    auto text = message_;
    if (clipping_)
        for (const auto* wording : { "Input is clipping: turn down the gain on your audio interface", "Input is clipping: turn down your interface", "Input clipping" })
            if (text = wording; fits(text))
                break;

    g.setFont(font);
    if (clipping_)
    {
        const auto width = juce::jmin(messageArea_.getWidth(), juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, text)) + 20);
        const auto pill = messageArea_.withWidth(width).toFloat();
        g.setColour(palette.record);
        g.fillRoundedRectangle(pill, 5.0f);
        g.setColour(palette.background);
        g.drawText(text, pill, juce::Justification::centred, false);
        return;
    }
    g.setColour(palette.text);
    g.drawFittedText(text, messageArea_, juce::Justification::centredLeft, 2, 0.9f);
}

} // namespace toanjam
