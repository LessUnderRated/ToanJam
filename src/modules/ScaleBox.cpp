#include "modules/ScaleBox.h"

#include "theory/Scales.h"

namespace toanjam
{

void fillRootBox(juce::ComboBox& box)
{
    for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
    {
        const auto sharp = theory::spellInKey(pitchClass, 7);
        const auto flat = theory::spellInKey(pitchClass, -7);
        const auto natural = theory::spellInKey(pitchClass, 0);
        const auto text = natural.accidental == 0 ? natural.text() : sharp.text() + " / " + flat.text();
        box.addItem(text, pitchClass + 1);
    }
}

void fillScaleBox(juce::ComboBox& box, bool withNone)
{
    auto& menu = *box.getRootMenu();
    if (withNone)
        menu.addItem(kNoScaleId, "No scale");

    // The first group is what most people want, so it sits in the menu itself.
    const auto& library = theory::scaleLibrary();
    juce::PopupMenu group;
    for (std::size_t i = 0; i < library.size(); ++i)
    {
        const auto common = library[i].group == library.front().group;
        (common ? menu : group).addItem(static_cast<int>(i) + 1, library[i].name);
        const auto last = i + 1 == library.size() || library[i + 1].group != library[i].group;
        if (last && common)
            menu.addSeparator();
        else if (last)
            menu.addSubMenu(library[i].group, std::exchange(group, {}));
    }
}

} // namespace toanjam
