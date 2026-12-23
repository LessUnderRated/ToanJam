#include "plugins/PluginHost.h"

#include <algorithm>

namespace toanjam
{

PluginHost::PluginHost(std::unique_ptr<PluginLibrary> library)
    : library_(std::move(library))
    , chain_(std::make_shared<PluginChain>())
    , deviceList_(juce::MidiDeviceListConnection::make([this] { openMidiInput(); }))
{
    library_->addListener(this);
}

PluginHost::~PluginHost()
{
    library_->removeListener(this);
}

PluginChain::Loader PluginHost::loader() const
{
    return [this](const juce::PluginDescription& description, double sampleRate, int blockSize, juce::String& problem)
    { return library_->load(description, sampleRate, blockSize, problem); };
}

int PluginHost::addPlugin(const juce::PluginDescription& plugin, std::optional<PluginChain::Wire> into, juce::String& problem)
{
    const auto rate = chain_->getSampleRate() > 0.0 ? chain_->getSampleRate() : 44100.0;
    const auto block = chain_->getBlockSize() > 0 ? chain_->getBlockSize() : 512;
    auto instance = library_->load(plugin, rate, block, problem);
    return instance != nullptr ? chain_->add(std::move(instance), into) : 0;
}

void PluginHost::scanFinished()
{
    if (chain_->hasMissing())
        chain_->restoreMissing(loader());
}

// ---------------------------------------------------------------- MIDI

void PluginHost::setMidiInput(const juce::String& identifier, const juce::String& name)
{
    device_.reset();
    chain_->releaseNotes();
    midiInput_ = identifier;
    midiInputName_ = name;
    openMidiInput();
}

void PluginHost::openMidiInput()
{
    const auto devices = juce::MidiInput::getAvailableDevices();
    const auto present = std::any_of(devices.begin(), devices.end(), [this](const auto& info) { return info.identifier == midiInput_; });
    if (!present)
    {
        if (device_ != nullptr)
            chain_->releaseNotes();
        device_.reset();
        return;
    }
    if (device_ != nullptr)
        return;
    device_ = juce::MidiInput::openDevice(midiInput_, this);
    if (device_ != nullptr)
        device_->start();
}

// ---------------------------------------------------------------- Saving

std::unique_ptr<juce::XmlElement> PluginHost::saveState() const
{
    auto state = std::make_unique<juce::XmlElement>("PLUGINHOST");
    state->setAttribute("midiInput", midiInput_);
    state->setAttribute("midiInputName", midiInputName_);
    state->addChildElement(library_->toXml().release());
    state->addChildElement(chain_->save().createXml().release());
    return state;
}

void PluginHost::restoreState(const juce::XmlElement& state)
{
    if (!state.hasTagName("PLUGINHOST"))
        return;
    for (const auto* child : state.getChildIterator()) // the library comes first, the chain needs it
    {
        library_->fromXml(*child);
        chain_->restore(juce::ValueTree::fromXml(*child), loader());
    }
    setMidiInput(state.getStringAttribute("midiInput"), state.getStringAttribute("midiInputName"));
}

juce::String PluginHost::saveChain(const juce::File& file) const
{
    const auto xml = chain_->save().createXml();
    return xml != nullptr && xml->writeTo(file) ? juce::String() : "The chain could not be written to " + file.getFullPathName();
}

juce::String PluginHost::loadChain(const juce::File& file)
{
    const auto xml = juce::parseXML(file);
    const auto tree = xml != nullptr ? juce::ValueTree::fromXml(*xml) : juce::ValueTree();
    if (!PluginChain::isChain(tree))
        return file.getFileName() + " is not a plugin chain";
    chain_->restore(tree, loader());
    return {};
}

} // namespace toanjam
