#include "editor/PalettePage.h"

namespace toanjam
{

namespace
{
constexpr int kMargin = 12;
constexpr int kGap = 8;
constexpr int kLabelColumn = 104;
} // namespace

PalettePage::PalettePage(EditorController& controller, EditorCommands& commands)
    : controller_(controller), commands_(commands)
{
}

PaletteButton& PalettePage::own(std::unique_ptr<PaletteButton> button)
{
    addAndMakeVisible(*button);
    buttons_.push_back(std::move(button));
    return *buttons_.back();
}

PaletteButton& PalettePage::command(juce::CommandID id, const juce::String& text)
{
    auto& button = own(std::make_unique<PaletteButton>(text));
    const auto* entry = commands_.find(id);
    jassert(entry != nullptr);
    auto tip = entry->submenu.isEmpty() ? entry->name : entry->submenu + ": " + entry->name.toLowerCase();
    if (!entry->keys.empty())
        tip << "  (" << entry->keys.front().getTextDescription() << ")";
    button.setTooltip(tip);
    button.onClick = [this, id] { commands_.run(id); };
    button.isOn = [this, id] { return commands_.find(id)->ticked(); };
    button.isUsable = [this, id] { return commands_.find(id)->enabled(); };
    byCommand_[id] = &button;
    return button;
}

PaletteButton& PalettePage::glyph(juce::CommandID id, char32_t code, float pixelsPerSpace)
{
    auto& button = command(id, {});
    button.setGlyph(code, pixelsPerSpace);
    return button;
}

PaletteButton& PalettePage::choices(const juce::String& text, CommandMenu menu, const juce::String& submenu)
{
    auto& button = own(std::make_unique<PaletteButton>(text));
    button.setDropDown(true);
    button.setTooltip(submenu);
    std::vector<juce::CommandID> ids;
    for (const auto& entry : commands_.all())
        if (entry.menu == menu && entry.submenu == submenu)
            ids.push_back(entry.id);
    button.isUsable = [this, first = ids.front()] { return commands_.find(first)->enabled(); };
    button.isOn = [this, ids]
    {
        return std::any_of(ids.begin(), ids.end(), [&](juce::CommandID id)
        {
            const auto* entry = commands_.find(id);
            return entry->name != "None" && entry->enabled() && entry->ticked();
        });
    };
    button.onClick = [this, &button, menu, submenu]
    {
        commands_.submenu(menu, submenu).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(button));
    };
    return button;
}

PaletteButton& PalettePage::action(const juce::String& text, std::function<void()> onClick)
{
    auto& button = own(std::make_unique<PaletteButton>(text));
    button.onClick = std::move(onClick);
    return button;
}

void PalettePage::section(const juce::String& title)
{
    rows_.push_back({ title, {}, nullptr, 22 });
}

void PalettePage::row(const std::vector<PaletteButton*>& buttons, int height)
{
    rows_.push_back({ {}, buttons, nullptr, height });
}

void PalettePage::value(const juce::String& label, PaletteButton& button)
{
    button.setDropDown(true);
    rows_.push_back({ label, { &button }, nullptr, 30 });
}

void PalettePage::block(juce::Component& component, int height)
{
    addAndMakeVisible(component);
    rows_.push_back({ {}, {}, &component, height });
}

PaletteButton* PalettePage::buttonFor(juce::CommandID id) const
{
    const auto it = byCommand_.find(id);
    return it == byCommand_.end() ? nullptr : it->second;
}

void PalettePage::refresh()
{
    for (auto& button : buttons_)
        button->refresh();
}

int PalettePage::contentHeight()
{
    auto y = kMargin;
    for (auto& entry : rows_)
    {
        const auto isSection = entry.buttons.empty() && entry.component == nullptr;
        if (isSection)
            y += 8;
        entry.y = y;
        y += entry.height + (isSection ? 4 : kGap);
    }
    return y + kMargin;
}

void PalettePage::resized()
{
    contentHeight(); // places the rows
    for (auto& entry : rows_)
    {
        auto area = juce::Rectangle<int>(kMargin, entry.y, getWidth() - kMargin * 2, entry.height);
        if (entry.component != nullptr)
            entry.component->setBounds(area);
        if (entry.title.isNotEmpty())
            area.removeFromLeft(kLabelColumn);
        if (!entry.buttons.empty())
            layOutSegments(area, entry.buttons);
    }
}

void PalettePage::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    for (const auto& entry : rows_)
    {
        if (entry.title.isEmpty())
            continue;
        const auto isSection = entry.buttons.empty();
        g.setColour(isSection ? palette.muted : palette.text);
        g.setFont(Theme::uiFont(isSection ? 11.5f : 12.5f));
        g.drawText(entry.title, kMargin, entry.y, getWidth() - kMargin * 2, entry.height, juce::Justification::centredLeft);
        if (isSection)
        {
            g.setColour(palette.line);
            const auto left = kMargin + juce::GlyphArrangement::getStringWidthInt(Theme::uiFont(11.5f), entry.title) + 8;
            g.fillRect(left, entry.y + entry.height / 2, getWidth() - kMargin - left, 1);
        }
    }
}

} // namespace toanjam
