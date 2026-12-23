#include "fx/FxSession.h"

namespace toanjam
{

FxSession::FxSession(const juce::File& presetFolder) : library_(presetFolder)
{
    chain_->setImpulseFolder(library_.impulseFolder());
    const auto& first = library_.entries().front().preset;
    versions_.fill({ first.name, first.settings });
    apply(FxChain::Change::recall);
}

void FxSession::apply(FxChain::Change change)
{
    auto settings = current().settings;
    if (bypassed_)
        settings.enabled.fill(false);
    chain_->setSettings(settings, change);
    sendSynchronousChangeMessage();
}

// ---------------------------------------------------------------- Presets

bool FxSession::isDirty() const
{
    const auto* stored = library_.find(presetName());
    return stored == nullptr || stored->preset.settings != settings();
}

bool FxSession::isFactory() const
{
    const auto* stored = library_.find(presetName());
    return stored != nullptr && stored->isFactory();
}

void FxSession::keepEdits()
{
    if (isDirty())
        edited_[presetName()] = settings();
    else
        edited_.erase(presetName());
}

bool FxSession::load(const juce::String& name)
{
    const auto* entry = library_.find(name);
    if (entry == nullptr)
        return false;
    if (entry->preset.name == presetName())
        return true;
    keepEdits();
    const auto edits = edited_.find(entry->preset.name);
    current() = { entry->preset.name, edits != edited_.end() ? edits->second : entry->preset.settings };
    apply(FxChain::Change::recall);
    return true;
}

void FxSession::step(int direction)
{
    const auto& entries = library_.entries();
    const auto count = static_cast<int>(entries.size());
    const auto* entry = library_.find(presetName());
    const auto at = entry != nullptr ? static_cast<int>(entry - entries.data()) : (direction > 0 ? -1 : 0);
    load(entries[static_cast<std::size_t>(((at + direction) % count + count) % count)].preset.name);
}

void FxSession::revert()
{
    edited_.erase(presetName());
    if (const auto* entry = library_.find(presetName()); entry != nullptr && isDirty())
    {
        current().settings = entry->preset.settings;
        apply(FxChain::Change::recall);
    }
}

juce::Result FxSession::save() { return saveAs(presetName()); }

juce::Result FxSession::saveAs(const juce::String& name)
{
    const auto* origin = library_.find(presetName());
    FxPreset preset;
    if (origin != nullptr)
        preset = origin->preset;
    preset.name = name.trim();
    preset.settings = settings();
    const auto result = library_.save(preset);
    if (result.wasOk())
    {
        edited_.erase(presetName());
        edited_.erase(preset.name);
        current().name = library_.find(preset.name)->preset.name;
        sendSynchronousChangeMessage();
    }
    return result;
}

juce::Result FxSession::rename(const juce::String& newName)
{
    const auto old = presetName();
    const auto result = library_.rename(old, newName);
    if (result.wasOk())
    {
        const auto name = newName.trim();
        for (auto& version : versions_)
            if (version.name == old)
                version.name = name;
        edited_.erase(old);
        if (onRenamed)
            onRenamed(old, name);
        sendSynchronousChangeMessage();
    }
    return result;
}

juce::Result FxSession::duplicate()
{
    FxPreset copy;
    if (const auto* origin = library_.find(presetName()))
        copy = origin->preset;
    copy.name = library_.freeName(presetName());
    copy.settings = settings();
    const auto result = library_.save(copy);
    if (result.wasOk())
        load(copy.name);
    return result;
}

juce::Result FxSession::remove()
{
    const auto name = presetName();
    const auto* entry = library_.find(name);
    const auto at = entry != nullptr ? static_cast<int>(entry - library_.entries().data()) : 0;
    const auto result = library_.remove(name);
    if (result.wasOk())
    {
        edited_.erase(name);
        const auto next = library_.entries()[static_cast<std::size_t>(juce::jmin(at, static_cast<int>(library_.entries().size()) - 1))].preset;
        for (auto& version : versions_)
            if (version.name == name)
                version = { next.name, next.settings };
        apply(FxChain::Change::recall);
    }
    return result;
}

juce::Result FxSession::importFrom(const juce::File& file)
{
    juce::String name;
    const auto result = library_.importFrom(file, name);
    if (result.wasOk())
        load(name);
    return result;
}

juce::Result FxSession::exportTo(const juce::File& file) const
{
    FxPreset preset;
    if (const auto* origin = library_.find(presetName()))
        preset = origin->preset;
    preset.name = presetName();
    preset.settings = settings();
    return library_.exportTo(preset, file);
}

// ---------------------------------------------------------------- The sound

void FxSession::set(FxParam param, float value)
{
    const auto before = settings();
    current().settings.set(param, value);
    if (settings() != before)
        apply(FxChain::Change::edit);
}

void FxSession::setOn(FxModule module, bool on)
{
    current().settings.setOn(module, on);
    apply(FxChain::Change::edit);
}

void FxSession::move(FxModule module, int position)
{
    current().settings.move(module, position);
    apply(FxChain::Change::edit);
}

juce::Result FxSession::loadImpulse(const juce::File& file)
{
    juce::String name;
    const auto result = library_.addImpulse(file, name);
    if (result.wasOk())
    {
        current().settings.cabinetFile = name;
        current().settings.set(FxParam::cabModel, static_cast<float>(CabModel::ownFile));
        current().settings.setOn(FxModule::cabinet, true);
        apply(FxChain::Change::edit);
    }
    return result;
}

void FxSession::setBypassed(bool bypassed)
{
    if (std::exchange(bypassed_, bypassed) != bypassed)
        apply(FxChain::Change::edit);
}

void FxSession::selectSlot(int slot)
{
    if (std::exchange(slot_, juce::jlimit(0, 1, slot)) != slot_)
        apply(FxChain::Change::recall);
}

void FxSession::copyToOtherSlot()
{
    versions_[static_cast<std::size_t>(1 - slot_)] = current();
    sendSynchronousChangeMessage();
}

// ---------------------------------------------------------------- State

juce::String FxSession::saveState() const { return toJson({ presetName(), {}, {}, settings() }); }

void FxSession::restoreState(const juce::String& state)
{
    if (auto preset = presetFromJson(state); preset && preset->name.isNotEmpty())
    {
        versions_.fill({ preset->name, preset->settings });
        apply(FxChain::Change::recall);
    }
}

} // namespace toanjam
