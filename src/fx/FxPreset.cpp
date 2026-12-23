#include "fx/FxPreset.h"

#include <algorithm>

#include "fx/dsp/CabinetImpulse.h"

namespace toanjam
{

namespace
{
constexpr int kFormat = 1;
constexpr juce::int64 kLargestImpulseFile = 8 * 1024 * 1024;

juce::var toVar(const FxPreset& preset)
{
    juce::Array<juce::var> chain;
    for (const auto module : preset.settings.order)
    {
        auto entry = std::make_unique<juce::DynamicObject>();
        entry->setProperty("module", infoFor(module).key);
        entry->setProperty("on", preset.settings.isOn(module));
        for (const auto param : paramsOf(module))
        {
            const auto value = preset.settings[param];
            const auto& info = infoFor(param);
            entry->setProperty(info.key, info.isChoice() ? juce::var(textFor(param, value)) : juce::var(static_cast<double>(value)));
        }
        if (module == FxModule::cabinet && preset.settings.cabinetFile.isNotEmpty())
            entry->setProperty("file", preset.settings.cabinetFile);
        chain.add(entry.release());
    }

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty("format", kFormat);
    object->setProperty("name", preset.name);
    if (preset.instrument.isNotEmpty())
        object->setProperty("instrument", preset.instrument);
    if (preset.note.isNotEmpty())
        object->setProperty("note", preset.note);
    object->setProperty("chain", chain);
    return object.release();
}

juce::String write(const juce::var& value)
{
    return juce::JSON::toString(value, juce::JSON::FormatOptions().withSpacing(juce::JSON::Spacing::singleLine).withMaxDecimalPlaces(3))
        .replace("}, {\"module\"", "},\n  {\"module\"") + "\n";
}

void readModule(const juce::var& entry, FxSettings& settings, int& position)
{
    for (int i = 0; i < kFxModuleCount; ++i)
    {
        const auto module = static_cast<FxModule>(i);
        if (entry["module"].toString() != infoFor(module).key)
            continue;

        if (module != FxModule::input && module != FxModule::output)
            settings.move(module, position++);
        settings.setOn(module, entry.getProperty("on", settings.isOn(module)));
        for (const auto param : paramsOf(module))
            if (const auto& value = entry[infoFor(param).key]; !value.isVoid())
            {
                if (!value.isString())
                    settings.set(param, static_cast<float>(value));
                else if (const auto read = valueFromText(param, value.toString()))
                    settings.set(param, *read);
            }
        if (module == FxModule::cabinet)
            // A name only: a preset from elsewhere must not point out of the folder.
            settings.cabinetFile = juce::File::createLegalFileName(entry["file"].toString());
    }
}
} // namespace

juce::String toJson(const FxPreset& preset) { return write(toVar(preset)); }

std::optional<FxPreset> presetFromJson(const juce::String& text)
{
    const auto value = juce::JSON::parse(text);
    const auto* chain = value["chain"].getArray();
    if (chain == nullptr)
        return std::nullopt;

    FxPreset preset;
    preset.name = value["name"].toString().trim();
    preset.instrument = value["instrument"].toString();
    preset.note = value["note"].toString();
    int position = 1; // behind the input
    for (const auto& entry : *chain)
        readModule(entry, preset.settings, position);
    return preset;
}

// ---------------------------------------------------------------- Library

FxPresetLibrary::FxPresetLibrary(const juce::File& folder) : folder_(folder) { refresh(); }

void FxPresetLibrary::refresh()
{
    entries_.clear();
    for (const auto& preset : factoryFxPresets())
        entries_.push_back({ preset, {} });

    std::vector<Entry> own;
    for (const auto& file : folder_.findChildFiles(juce::File::findFiles, false, "*.json"))
        if (auto preset = presetFromJson(file.loadFileAsString()))
        {
            if (preset->name.isEmpty())
                preset->name = file.getFileNameWithoutExtension();
            own.push_back({ std::move(*preset), file });
        }
    std::sort(own.begin(), own.end(), [](const Entry& a, const Entry& b) { return a.preset.name.compareNatural(b.preset.name) < 0; });
    for (auto& entry : own)
    {
        // Two files may have come to hold the same name by hand.
        entry.preset.name = freeName(entry.preset.name);
        entries_.push_back(std::move(entry));
    }
}

const FxPresetLibrary::Entry* FxPresetLibrary::find(const juce::String& name) const
{
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.preset.name.equalsIgnoreCase(name); });
    return found != entries_.end() ? &*found : nullptr;
}

juce::String FxPresetLibrary::freeName(const juce::String& wanted) const
{
    if (find(wanted) == nullptr)
        return wanted;
    auto base = wanted.trimCharactersAtEnd("0123456789").trimEnd();
    if (base.isEmpty())
        base = wanted;
    for (int number = 2;; ++number)
        if (const auto name = base + " " + juce::String(number); find(name) == nullptr)
            return name;
}

juce::Result FxPresetLibrary::write(const FxPreset& preset, const juce::File& file)
{
    if (const auto made = folder_.createDirectory(); made.failed())
        return made;
    if (!file.replaceWithText(toJson(preset), false, false, "\n"))
        return juce::Result::fail("The preset could not be written to " + file.getFullPathName());
    refresh();
    return juce::Result::ok();
}

juce::Result FxPresetLibrary::save(const FxPreset& preset)
{
    if (preset.name.trim().isEmpty())
        return juce::Result::fail("A preset needs a name");
    const auto* existing = find(preset.name);
    if (existing != nullptr && existing->isFactory())
        return juce::Result::fail("\"" + preset.name + "\" is a factory preset. Choose another name");
    return write(preset, existing != nullptr ? existing->file
                                             : folder_.getNonexistentChildFile(juce::File::createLegalFileName(preset.name), ".json", false));
}

juce::Result FxPresetLibrary::rename(const juce::String& name, const juce::String& newName)
{
    const auto* entry = find(name);
    if (entry == nullptr || entry->isFactory())
        return juce::Result::fail("Only your own presets can be renamed");
    if (newName.trim().isEmpty())
        return juce::Result::fail("A preset needs a name");
    if (const auto* other = find(newName); other != nullptr && other != entry)
        return juce::Result::fail("There is already a preset named \"" + other->preset.name + "\"");

    const auto old = *entry;
    auto preset = old.preset;
    preset.name = newName.trim();
    const auto file = folder_.getNonexistentChildFile(juce::File::createLegalFileName(preset.name), ".json", false);
    if (const auto written = write(preset, file); written.failed())
        return written;
    old.file.deleteFile();
    refresh();
    return juce::Result::ok();
}

juce::Result FxPresetLibrary::remove(const juce::String& name)
{
    const auto* entry = find(name);
    if (entry == nullptr || entry->isFactory())
        return juce::Result::fail("Only your own presets can be deleted");
    if (!entry->file.deleteFile())
        return juce::Result::fail("The preset file could not be deleted");
    refresh();
    return juce::Result::ok();
}

juce::Result FxPresetLibrary::duplicate(const juce::String& name, juce::String& copyName)
{
    const auto* entry = find(name);
    if (entry == nullptr)
        return juce::Result::fail("There is no preset named \"" + name + "\"");
    auto copy = entry->preset;
    copy.name = copyName = freeName(copy.name);
    return save(copy);
}

juce::Result FxPresetLibrary::importFrom(const juce::File& file, juce::String& importedName)
{
    const auto text = file.loadFileAsString();
    auto preset = presetFromJson(text);
    if (!preset)
        return juce::Result::fail(file.getFileName() + " is not a preset file");

    const auto carried = juce::JSON::parse(text)["impulse"].toString();
    if (carried.isNotEmpty())
    {
        juce::MemoryOutputStream data;
        if (!juce::Base64::convertFromBase64(data, carried))
            return juce::Result::fail("The impulse response in " + file.getFileName() + " is damaged");
        if (const auto stored = storeImpulse(preset->settings.cabinetFile, data.getMemoryBlock(), preset->settings.cabinetFile); stored.failed())
            return stored;
    }
    preset->name = importedName = freeName(preset->name.isNotEmpty() ? preset->name : file.getFileNameWithoutExtension());
    return save(*preset);
}

juce::Result FxPresetLibrary::exportTo(const FxPreset& preset, const juce::File& file) const
{
    auto value = toVar(preset);
    juce::MemoryBlock impulse;
    if (preset.settings.choice<CabModel>(FxParam::cabModel) == CabModel::ownFile
        && impulseFolder().getChildFile(preset.settings.cabinetFile).loadFileAsData(impulse))
        value.getDynamicObject()->setProperty("impulse", juce::Base64::toBase64(impulse.getData(), impulse.getSize()));
    return file.replaceWithText(toanjam::write(value), false, false, "\n") ? juce::Result::ok()
                                                                          : juce::Result::fail("Could not write " + file.getFullPathName());
}

juce::Result FxPresetLibrary::addImpulse(const juce::File& file, juce::String& storedName)
{
    if (file.getSize() > kLargestImpulseFile)
        return juce::Result::fail(file.getFileName() + " is too long for an impulse response");
    if (!fx::readImpulse(file))
        return juce::Result::fail(file.getFileName() + " is not a usable impulse response");
    juce::MemoryBlock data;
    if (!file.loadFileAsData(data))
        return juce::Result::fail(file.getFileName() + " could not be read");
    return storeImpulse(file.getFileName(), data, storedName);
}

juce::Result FxPresetLibrary::storeImpulse(const juce::String& name, const juce::MemoryBlock& data, juce::String& storedName)
{
    if (const auto made = impulseFolder().createDirectory(); made.failed())
        return made;
    const auto legal = juce::File::createLegalFileName(name);
    auto target = impulseFolder().getChildFile(legal.isNotEmpty() ? legal : "Impulse.wav");
    if (juce::MemoryBlock present; target.existsAsFile() && target.loadFileAsData(present) && present != data)
        target = target.getNonexistentSibling(false);
    if (!target.existsAsFile() && !target.replaceWithData(data.getData(), data.getSize()))
        return juce::Result::fail("The impulse response could not be stored in " + impulseFolder().getFullPathName());
    storedName = target.getFileName();
    return juce::Result::ok();
}

} // namespace toanjam
