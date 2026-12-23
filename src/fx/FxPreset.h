#pragma once

#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "fx/FxSettings.h"

namespace toanjam
{

struct FxPreset
{
    juce::String name;
    juce::String instrument; // "Guitar" or "Bass"
    juce::String note;       // what it is good for, in one line
    FxSettings settings;
};

// Preset files hold the modules in playing order, each with its switch and settings by name.
// Reading accepts files with modules or settings missing or unknown, and out of range values.
juce::String toJson(const FxPreset& preset);
std::optional<FxPreset> presetFromJson(const juce::String& text);

const std::vector<FxPreset>& factoryFxPresets();

// The factory presets and the user's own, one file each in a folder. Names are unique,
// whatever their case.
class FxPresetLibrary
{
public:
    struct Entry
    {
        FxPreset preset;
        juce::File file; // none for a factory preset

        bool isFactory() const { return file == juce::File(); }
    };

    // The folder is created when something is first stored in it.
    explicit FxPresetLibrary(const juce::File& folder);

    void refresh(); // reads the folder again
    const std::vector<Entry>& entries() const { return entries_; } // factory first, then by name
    const Entry* find(const juce::String& name) const;
    juce::String freeName(const juce::String& wanted) const; // "Name", else "Name 2" and so on

    // Stores a preset under its name, over an older one of the user's with that name.
    juce::Result save(const FxPreset& preset);
    juce::Result rename(const juce::String& name, const juce::String& newName);
    juce::Result remove(const juce::String& name);
    juce::Result duplicate(const juce::String& name, juce::String& copyName);
    // An exported preset carries its own impulse response with it.
    juce::Result importFrom(const juce::File& file, juce::String& importedName);
    juce::Result exportTo(const FxPreset& preset, const juce::File& file) const;

    juce::File impulseFolder() const { return folder_.getChildFile("Impulses"); }
    // Copies an impulse response into the library; storedName goes into FxSettings::cabinetFile.
    juce::Result addImpulse(const juce::File& file, juce::String& storedName);

private:
    juce::Result storeImpulse(const juce::String& name, const juce::MemoryBlock& data, juce::String& storedName);
    juce::Result write(const FxPreset& preset, const juce::File& file);

    juce::File folder_;
    std::vector<Entry> entries_;
};

} // namespace toanjam
