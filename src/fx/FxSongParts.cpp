#include "fx/FxSongParts.h"

namespace toanjam
{

juce::String nameOf(const PresetMap::Entry& entry)
{
    if (entry.measureIndex >= 0)
        return "Measure " + juce::String(entry.measureIndex + 1);
    return entry.section + (entry.occurrence > 0 ? " (" + juce::String(entry.occurrence) + ")" : juce::String());
}

juce::PopupMenu songPartsMenu(PresetSwitcher& switcher, FxSession& session, const Score& score,
                              const std::vector<PlayedMeasure>& timeline, double positionSec)
{
    const auto preset = session.presetName();
    const auto& map = switcher.map();
    juce::PopupMenu menu;
    const auto offer = [&](const juce::String& text, PresetMap::Entry entry)
    {
        entry.preset = preset;
        const auto there = std::find(map.entries.begin(), map.entries.end(), entry) != map.entries.end();
        if (there)
            entry.preset.clear(); // choosing it again takes it away
        menu.addItem(juce::PopupMenu::Item(text).setTicked(there).setAction([&switcher, entry] { switcher.edit(entry); }));
    };

    menu.addSectionHeader("Play " + preset);
    if (const auto& song = switcher.song(); song != nullptr)
    {
        const Section* here = nullptr;
        for (const auto& section : song->sections)
            if (section.startSec <= positionSec + 0.001)
                here = &section;
        if (here != nullptr && !here->name.empty())
        {
            auto count = 0, number = 0;
            for (const auto& section : song->sections)
                if (section.name == here->name)
                {
                    ++count;
                    if (&section == here)
                        number = count;
                }
            const auto name = juce::String::fromUTF8(here->name.c_str());
            offer(count > 1 ? "In every " + name : "In " + name, { -1, name, 0, {} });
            if (count > 1)
                offer("Only in this " + name + ", " + juce::String(number) + " of " + juce::String(count), { -1, name, number, {} });
        }
    }
    if (!timeline.empty())
    {
        const auto measure = scorePositionAt(score, timeline, positionSec).measureIndex;
        offer("From measure " + juce::String(measure + 1), { measure, {}, 0, {} });
    }

    if (!map.entries.empty())
    {
        menu.addSeparator();
        menu.addSectionHeader("In this song");
        for (const auto& entry : map.entries)
        {
            juce::PopupMenu choices;
            choices.addItem("Load this preset", [&session, entry] { session.load(entry.preset); });
            auto nothing = entry;
            nothing.preset.clear();
            choices.addItem("Remove from the song", [&switcher, nothing] { switcher.edit(nothing); });
            const auto missing = session.library().find(entry.preset) == nullptr;
            menu.addSubMenu(nameOf(entry) + ": " + entry.preset + (missing ? " (missing)" : ""), choices);
        }
    }
    return menu;
}

} // namespace toanjam
