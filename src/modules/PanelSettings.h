#pragma once

#include <optional>

#include <JuceHeader.h>

#include "score/Score.h"
#include "theory/Scales.h"

namespace toanjam
{

enum class NoteLabels { names, intervals };

// What the module toolbars have in common. Every panel reads the same instance through
// juce::SharedResourcePointer, so a scale picked on the fretboard shows on the piano too.
// Hold one for the life of the app to keep and store the values.
class PanelSettings : public juce::ChangeBroadcaster
{
public:
    struct Values
    {
        Duration entryDuration { 8 }; // length of notes entered from a panel
        int scaleType = -1;           // index into theory::scaleLibrary(), -1 = no overlay
        int scaleRoot = 9;            // pitch class
        NoteLabels labels = NoteLabels::names;
        bool leftHanded = false;
        int middleCOctave = 4;

        std::optional<theory::Scale> scale() const;
        bool operator==(const Values&) const = default;
    };

    const Values& values() const { return values_; }
    void set(const Values& values);

private:
    Values values_;
};

} // namespace toanjam
