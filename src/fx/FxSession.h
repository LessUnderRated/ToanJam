#pragma once

#include <map>
#include <memory>

#include <JuceHeader.h>

#include "fx/FxChain.h"
#include "fx/FxPreset.h"

namespace toanjam
{

// The effects as the player works on them: the chain that sounds, the preset it came from,
// what has been changed since, and a second version to compare with. Message thread only.
// Tells its listeners about every change at once.
class FxSession final : public juce::ChangeBroadcaster
{
public:
    explicit FxSession(const juce::File& presetFolder);

    const std::shared_ptr<FxChain>& chain() const { return chain_; }
    const FxPresetLibrary& library() const { return library_; }

    // ---- Presets
    const juce::String& presetName() const { return current().name; }
    bool isDirty() const; // changed since it was loaded or saved
    bool isFactory() const;

    // Unsaved changes to a preset are kept while the app runs, and are there again when it is
    // loaded the next time. Returns false and changes nothing when there is no such preset.
    bool load(const juce::String& name);
    void step(int direction); // to the next or previous one in the library, round the ends
    void revert();

    juce::Result save(); // over the user's own preset it came from
    juce::Result saveAs(const juce::String& name);
    juce::Result rename(const juce::String& newName);
    juce::Result duplicate();
    juce::Result remove(); // and loads its neighbour
    juce::Result importFrom(const juce::File& file);
    juce::Result exportTo(const juce::File& file) const;
    std::function<void(const juce::String& name, const juce::String& newName)> onRenamed;

    // ---- The sound
    const FxSettings& settings() const { return current().settings; }
    void set(FxParam param, float value);
    void setOn(FxModule module, bool on);
    void move(FxModule module, int position);
    juce::Result loadImpulse(const juce::File& file);

    void setBypassed(bool bypassed); // the plain guitar, whatever the settings say
    bool isBypassed() const { return bypassed_; }

    // ---- Comparing two versions, A and B. Both start out as the first preset.
    int slot() const { return slot_; }
    void selectSlot(int slot);
    void copyToOtherSlot();

    // ---- What to restore the next time the app starts
    juce::String saveState() const;
    void restoreState(const juce::String& state);

private:
    struct Version
    {
        juce::String name;
        FxSettings settings;
    };

    Version& current() { return versions_[static_cast<std::size_t>(slot_)]; }
    const Version& current() const { return versions_[static_cast<std::size_t>(slot_)]; }
    void apply(FxChain::Change change);
    void keepEdits();

    FxPresetLibrary library_;
    std::shared_ptr<FxChain> chain_ = std::make_shared<FxChain>();
    std::array<Version, 2> versions_;
    int slot_ = 0;
    std::map<juce::String, FxSettings> edited_; // by preset name
    bool bypassed_ = false;
};

} // namespace toanjam
