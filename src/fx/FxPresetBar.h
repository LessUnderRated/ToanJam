#pragma once

#include <functional>

#include <JuceHeader.h>

#include "fx/FxPicture.h"
#include "fx/FxSession.h"
#include "modules/PanelToolbar.h"

namespace toanjam
{

// Which preset is loaded and what to do with it, the two versions to compare, and the place
// where warnings appear.
class FxPresetBar final : public juce::Component
{
public:
    explicit FxPresetBar(FxSession& session);
    ~FxPresetBar() override;

    std::function<void()> onSongParts; // opens the menu; the button is songParts()
    juce::Component& songParts() { return songParts_; }

    void refresh(int presetsInSong); // after the session or the map changed
    void setClipping(bool clipping);
    void openBrowser();
    void importFile(const juce::File& file);
    void report(const juce::Result& result); // shows what went wrong for a while

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class NameButton;

    void showMenu();
    void saveOrAsk();
    void askForName(const juce::String& title, const juce::String& initial, std::function<juce::Result(const juce::String&)> accept);
    void askToDelete();
    void choose(const juce::String& title, const juce::File& start, int browserFlags, std::function<void(const juce::File&)> chosen);

    FxSession& session_;
    StepButton previous_ { false, "Previous preset (Page Up)" };
    StepButton next_ { true, "Next preset (Page Down)" };
    std::unique_ptr<NameButton> name_;
    juce::TextButton save_ { "Save", "Save the changes to this preset" };
    juce::TextButton more_ { "More", "Save as, rename, duplicate, delete, import, export" };
    juce::TextButton songParts_ { "Song parts", "Play presets in parts of the song by themselves" };
    juce::TextButton slotA_ { "A", "First version to compare" };
    juce::TextButton slotB_ { "B", "Second version to compare" };
    juce::TextButton copy_;
    juce::TextButton bypass_ { "Bypass", "Hear the plain guitar" };

    juce::Rectangle<int> messageArea_;
    juce::String message_;
    juce::uint32 messageUntil_ = 0;
    bool clipping_ = false;
    std::unique_ptr<juce::FileChooser> chooser_;

    JUCE_DECLARE_WEAK_REFERENCEABLE(FxPresetBar)
};

} // namespace toanjam
