#include "plugins/PluginChain.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace toanjam
{

namespace
{
constexpr double kGainRampSec = 0.02;
constexpr double kGateRampSec = 0.005;
constexpr juce::uint32 kStalledMs = 300; // no block for this long means audio has stopped

namespace Tags
{
const juce::Identifier chain("PluginChain"), plugin("Plugin"), wire("Wire"), id("id"), x("x"), y("y"), bypassed("bypassed"),
    state("state"), audioIn("audioIn"), audioOut("audioOut"), midiIn("midiIn"), midiOut("midiOut"), from("from"),
    fromChannel("fromChannel"), to("to"), toChannel("toChannel"), inputGain("inputGain"), outputGain("outputGain"), muted("muted");
} // namespace Tags

juce::String channelName(int channel)
{
    return channel == PluginChain::kMidi ? "midi" : channel == 0 ? "left" : "right";
}

int channelFrom(const juce::String& name)
{
    return name == "midi" ? PluginChain::kMidi : name == "left" ? 0 : 1;
}

float savedGain(const juce::ValueTree& tree, const juce::Identifier& name)
{
    const auto gain = static_cast<float>(tree.getProperty(name, 1.0));
    return std::isfinite(gain) ? juce::jlimit(0.0f, 4.0f, gain) : 1.0f;
}

float savedPosition(const juce::ValueTree& tree, const juce::Identifier& name)
{
    const auto position = static_cast<float>(tree.getProperty(name, 0.0));
    return std::isfinite(position) ? juce::jlimit(-50000.0f, 50000.0f, position) : 0.0f;
}

void raisePeaks(std::array<std::atomic<float>, 2>& peaks, const juce::AudioBuffer<float>& audio, int frames)
{
    for (int side = 0; side < 2; ++side)
    {
        auto& peak = peaks[static_cast<std::size_t>(side)];
        const auto level = audio.getMagnitude(side, 0, frames);
        auto before = peak.load(std::memory_order_relaxed);
        while (level > before && !peak.compare_exchange_weak(before, level, std::memory_order_relaxed)) {}
    }
}
} // namespace

PluginChain::PluginChain()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("In", juce::AudioChannelSet::stereo())
                               .withOutput("Out", juce::AudioChannelSet::stereo()))
{
    connectEnds();
}

PluginChain::~PluginChain()
{
    cancelPendingUpdate();
    stopTimer();
    for (const auto& node : nodes_)
        listeners_.call(&Listener::pluginAboutToGo, node.id);
}

// ---------------------------------------------------------------- Plugins

PluginChain::Node* PluginChain::find(int id)
{
    const auto found = std::find_if(nodes_.begin(), nodes_.end(), [id](const auto& node) { return node.id == id; });
    return found != nodes_.end() ? &*found : nullptr;
}

const PluginChain::Node* PluginChain::find(int id) const
{
    return const_cast<PluginChain*>(this)->find(id);
}

int PluginChain::insert(std::shared_ptr<PluginNode> plugin, juce::Point<float> position)
{
    plugin->onLatencyChanged = [this] { commit(); };
    if (prepared_) // now, since the swap must be short
        plugin->prepare(sampleRate_, maximumFrames_, isNonRealtime());
    nodes_.push_back({ ++lastId_, std::move(plugin), position, {} });
    return lastId_;
}

int PluginChain::add(std::unique_ptr<juce::AudioPluginInstance> plugin, std::optional<Wire> into)
{
    auto node = std::make_shared<PluginNode>(std::move(plugin));
    const auto ports = node->ports();
    auto id = 0;
    if (into.has_value())
    {
        const auto place = placeAfter({ into->from.node });
        makeRoom(place);
        id = insert(std::move(node), place);
        wireBetween(id, ports, into->from.node, into->to.node);
    }
    else
    {
        auto place = placeAfter(ports.audioIn ? sourcesOf({ kOutput, 0 }) : std::vector { kInput });
        while (isTaken(place))
            place.y += kRowHeight;
        id = insert(std::move(node), place);
        wireToEnd(id, ports);
    }
    commit();
    return id;
}

void PluginChain::wireToEnd(int id, NodePorts ports)
{
    for (int side = 0; side < 2; ++side)
    {
        const Pin end { kOutput, side };
        if (ports.audioIn)
        {
            for (const auto source : sourcesOf(end))
            {
                // Sources keep their own side, which matters once wires have been crossed by hand.
                for (int from = 0; from < 2; ++from)
                {
                    const Wire old { { source, from }, end };
                    if (std::find(wires_.begin(), wires_.end(), old) == wires_.end())
                        continue;
                    link({ { source, from }, { id, side } });
                    if (ports.audioOut)
                        unlink(old);
                }
            }
            if (sourcesOf({ id, side }).empty())
                link({ { kInput, side }, { id, side } });
        }
        if (ports.audioOut)
            link({ { id, side }, end });
    }

    if (!ports.midiIn)
        return;
    // A MIDI effect that leads nowhere yet is meant for this plugin.
    for (auto node = nodes_.rbegin(); node != nodes_.rend(); ++node)
    {
        const auto theirs = node->plugin->ports();
        const auto used = std::any_of(wires_.begin(), wires_.end(), [&](const auto& wire) { return wire.from.node == node->id; });
        if (node->id != id && theirs.midiOut && !theirs.audioOut && !used)
        {
            link({ { node->id, kMidi }, { id, kMidi } });
            return;
        }
    }
    link({ { kInput, kMidi }, { id, kMidi } });
}

void PluginChain::wireBetween(int id, NodePorts ports, int from, int to)
{
    const auto before = wires_;
    for (const auto& wire : before)
    {
        if (wire.from.node != from || wire.to.node != to)
            continue;
        const auto fits = wire.isMidi() ? ports.midiIn && ports.midiOut : ports.audioIn && ports.audioOut;
        if (!fits)
            continue;
        unlink(wire);
        link({ wire.from, { id, wire.to.channel } });
        link({ { id, wire.to.channel }, wire.to });
    }
    if (ports.midiIn && sourcesOf({ id, kMidi }).empty())
        link({ { kInput, kMidi }, { id, kMidi } });
}

void PluginChain::remove(int id)
{
    if (find(id) == nullptr)
        return;
    listeners_.call(&Listener::pluginAboutToGo, id);

    // Whatever only this plugin was feeding now gets what the plugin was fed.
    const auto before = wires_;
    std::erase_if(wires_, [id](const auto& wire) { return wire.from.node == id || wire.to.node == id; });
    std::erase_if(nodes_, [id](const auto& node) { return node.id == id; });
    for (const auto& out : before)
    {
        if (out.from.node != id || !sourcesOf(out.to).empty())
            continue;
        for (const auto& in : before)
            if (in.to == Pin { id, out.from.channel })
                link({ in.from, out.to });
    }
    commit();
}

void PluginChain::discardAll()
{
    for (const auto& node : nodes_)
        listeners_.call(&Listener::pluginAboutToGo, node.id);
    nodes_.clear();
    wires_.clear();
}

void PluginChain::connectEnds()
{
    for (int side = 0; side < 2; ++side)
        link({ { kInput, side }, { kOutput, side } });
}

void PluginChain::clear()
{
    discardAll();
    connectEnds();
    commit();
}

void PluginChain::move(int id, juce::Point<float> position)
{
    if (auto* node = find(id); node != nullptr && node->position != position)
    {
        node->position = position;
        listeners_.call(&Listener::chainChanged);
    }
}

void PluginChain::arrange()
{
    // There are no loops, so as many rounds as there are plugins settle every column.
    std::map<int, int> columns;
    for (std::size_t round = 0; round < nodes_.size(); ++round)
        for (const auto& wire : wires_)
            if (wire.from.node != kInput && wire.to.node != kOutput)
                columns[wire.to.node] = juce::jmax(columns[wire.to.node], columns[wire.from.node] + 1);

    // Then everything moves up to what it feeds, so that wires need not pass behind plugins.
    for (std::size_t round = 0; round < nodes_.size(); ++round)
    {
        for (const auto& node : nodes_)
        {
            std::optional<int> next;
            for (const auto& wire : wires_)
                if (wire.from.node == node.id && wire.to.node != kOutput)
                    next = juce::jmin(next.value_or(columns[wire.to.node]), columns[wire.to.node]);
            if (next.has_value())
                columns[node.id] = *next - 1;
        }
    }

    std::map<int, std::vector<Node*>> byColumn;
    for (auto& node : nodes_)
        byColumn[columns[node.id]].push_back(&node);
    for (auto& [column, members] : byColumn)
    {
        std::stable_sort(members.begin(), members.end(), [](const auto* a, const auto* b) { return a->position.y < b->position.y; });
        const auto top = -0.5f * static_cast<float>((members.size() - 1) * kRowHeight);
        for (std::size_t row = 0; row < members.size(); ++row)
            members[row]->position = { static_cast<float>(column * kColumnWidth), top + static_cast<float>(row * kRowHeight) };
    }
    listeners_.call(&Listener::chainChanged);
}

juce::Point<float> PluginChain::placeAfter(const std::vector<int>& sources) const
{
    juce::Point<float> place;
    for (const auto source : sources)
        if (const auto* node = find(source); node != nullptr && node->position.x + kColumnWidth > place.x)
            place = { node->position.x + kColumnWidth, node->position.y };
    return place;
}

bool PluginChain::isTaken(juce::Point<float> place) const
{
    return std::any_of(nodes_.begin(), nodes_.end(), [&](const auto& node)
    { return std::abs(node.position.x - place.x) < kColumnWidth * 0.8f && std::abs(node.position.y - place.y) < kRowHeight * 0.8f; });
}

void PluginChain::makeRoom(juce::Point<float> place)
{
    if (!isTaken(place))
        return;
    for (auto& node : nodes_)
        if (node.position.x > place.x - kColumnWidth * 0.8f)
            node.position.x += kColumnWidth;
}

void PluginChain::setBypassed(int id, bool bypassed)
{
    if (auto* node = find(id); node != nullptr && node->plugin->isBypassed() != bypassed)
    {
        node->plugin->setBypassed(bypassed);
        listeners_.call(&Listener::chainChanged);
    }
}

void PluginChain::releaseNotes()
{
    for (const auto& node : nodes_)
        node.plugin->releaseNotes();
}

std::vector<PluginChain::NodeInfo> PluginChain::nodes() const
{
    std::vector<NodeInfo> infos;
    for (const auto& node : nodes_)
    {
        NodeInfo info;
        info.id = node.id;
        info.name = node.plugin->description().name;
        info.maker = node.plugin->description().manufacturerName;
        info.problem = node.problem;
        info.ports = node.plugin->ports();
        info.missing = node.plugin->isMissing();
        info.bypassed = node.plugin->isBypassed();
        info.position = node.position;
        infos.push_back(std::move(info));
    }
    return infos;
}

juce::AudioPluginInstance* PluginChain::plugin(int id) const
{
    const auto* node = find(id);
    return node != nullptr ? node->plugin->plugin() : nullptr;
}

// ---------------------------------------------------------------- Wires

NodePorts PluginChain::portsOf(int id) const
{
    if (id == kInput)
        return { false, true, false, true };
    if (id == kOutput)
        return { true, false, false, false };
    const auto* node = find(id);
    return node != nullptr ? node->plugin->ports() : NodePorts { false, false, false, false };
}

bool PluginChain::feeds(int from, int to) const
{
    std::vector<int> reached { from };
    for (std::size_t i = 0; i < reached.size(); ++i)
        for (const auto& wire : wires_)
            if (wire.from.node == reached[i] && std::find(reached.begin(), reached.end(), wire.to.node) == reached.end())
                reached.push_back(wire.to.node);
    return from != to && std::find(reached.begin(), reached.end(), to) != reached.end();
}

bool PluginChain::canConnect(const Wire& wire) const
{
    const auto from = portsOf(wire.from.node);
    const auto to = portsOf(wire.to.node);
    const auto fits = wire.isMidi() ? wire.to.channel == kMidi && from.midiOut && to.midiIn
                                    : wire.to.channel != kMidi && from.audioOut && to.audioIn;
    return fits && wire.from.node != wire.to.node && !feeds(wire.to.node, wire.from.node)
           && std::find(wires_.begin(), wires_.end(), wire) == wires_.end();
}

bool PluginChain::link(const Wire& wire)
{
    if (!canConnect(wire))
        return false;
    wires_.push_back(wire);
    return true;
}

bool PluginChain::unlink(const Wire& wire)
{
    return std::erase(wires_, wire) > 0;
}

bool PluginChain::connect(const Wire& wire)
{
    if (!link(wire))
        return false;
    commit();
    return true;
}

bool PluginChain::connect(int from, int to, bool midi)
{
    auto any = false;
    if (midi)
        any = link({ { from, kMidi }, { to, kMidi } });
    else
        for (int side = 0; side < 2; ++side)
            any = link({ { from, side }, { to, side } }) || any;
    if (any)
        commit();
    return any;
}

bool PluginChain::disconnect(const Wire& wire)
{
    if (!unlink(wire))
        return false;
    if (const auto* node = find(wire.to.node); node != nullptr && wire.isMidi())
        node->plugin->releaseNotes();
    commit();
    return true;
}

std::vector<int> PluginChain::sourcesOf(const Pin& pin) const
{
    std::vector<int> sources;
    for (const auto& wire : wires_)
        if (wire.to == pin && std::find(sources.begin(), sources.end(), wire.from.node) == sources.end())
            sources.push_back(wire.from.node);
    return sources;
}

// ---------------------------------------------------------------- Saving

juce::ValueTree PluginChain::save() const
{
    juce::ValueTree tree(Tags::chain);
    tree.setProperty(Tags::inputGain, getInputGain(), nullptr);
    tree.setProperty(Tags::outputGain, getOutputGain(), nullptr);
    tree.setProperty(Tags::muted, isMuted(), nullptr);
    for (const auto& node : nodes_)
    {
        juce::ValueTree entry(Tags::plugin);
        const auto ports = node.plugin->ports();
        const auto state = node.plugin->state();
        entry.setProperty(Tags::id, node.id, nullptr);
        entry.setProperty(Tags::x, node.position.x, nullptr);
        entry.setProperty(Tags::y, node.position.y, nullptr);
        entry.setProperty(Tags::bypassed, node.plugin->isBypassed(), nullptr);
        entry.setProperty(Tags::audioIn, ports.audioIn, nullptr);
        entry.setProperty(Tags::audioOut, ports.audioOut, nullptr);
        entry.setProperty(Tags::midiIn, ports.midiIn, nullptr);
        entry.setProperty(Tags::midiOut, ports.midiOut, nullptr);
        entry.setProperty(Tags::state, juce::Base64::toBase64(state.getData(), state.getSize()), nullptr);
        entry.appendChild(juce::ValueTree::fromXml(*node.plugin->description().createXml()), nullptr);
        tree.appendChild(entry, nullptr);
    }
    for (const auto& wire : wires_)
    {
        juce::ValueTree entry(Tags::wire);
        entry.setProperty(Tags::from, wire.from.node, nullptr);
        entry.setProperty(Tags::fromChannel, channelName(wire.from.channel), nullptr);
        entry.setProperty(Tags::to, wire.to.node, nullptr);
        entry.setProperty(Tags::toChannel, channelName(wire.to.channel), nullptr);
        tree.appendChild(entry, nullptr);
    }
    return tree;
}

bool PluginChain::isChain(const juce::ValueTree& tree)
{
    return tree.hasType(Tags::chain);
}

std::shared_ptr<PluginNode> PluginChain::makeNode(const juce::PluginDescription& description, NodePorts ports,
                                                  const juce::MemoryBlock& state, const Loader& loader, juce::String& problem) const
{
    auto plugin = loader(description, sampleRate_, maximumFrames_, problem);
    if (plugin == nullptr)
        return std::make_shared<PluginNode>(description, ports, state);

    problem.clear();
    auto node = std::make_shared<PluginNode>(std::move(plugin));
    if (!state.isEmpty())
        node->plugin()->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    return node;
}

void PluginChain::restore(const juce::ValueTree& tree, const Loader& loader)
{
    if (!isChain(tree))
        return;
    discardAll();
    setInputGain(savedGain(tree, Tags::inputGain));
    setOutputGain(savedGain(tree, Tags::outputGain));
    setMuted(tree.getProperty(Tags::muted, false));

    std::map<int, int> ids { { kInput, kInput }, { kOutput, kOutput } };
    for (const auto& entry : tree)
    {
        if (!entry.hasType(Tags::plugin))
            continue;
        juce::PluginDescription description;
        if (const auto xml = entry.getChild(0).createXml(); xml == nullptr || !description.loadFromXml(*xml))
            continue;
        const NodePorts ports { entry.getProperty(Tags::audioIn, true), entry.getProperty(Tags::audioOut, true),
                                entry.getProperty(Tags::midiIn, false), entry.getProperty(Tags::midiOut, false) };
        juce::MemoryOutputStream decoded;
        juce::Base64::convertFromBase64(decoded, entry.getProperty(Tags::state).toString());

        juce::String problem;
        auto node = makeNode(description, ports, decoded.getMemoryBlock(), loader, problem);
        node->setBypassed(entry.getProperty(Tags::bypassed, false));
        const auto id = insert(std::move(node), { savedPosition(entry, Tags::x), savedPosition(entry, Tags::y) });
        find(id)->problem = problem;
        ids[entry.getProperty(Tags::id)] = id;
    }
    for (const auto& entry : tree)
    {
        if (!entry.hasType(Tags::wire))
            continue;
        const auto from = ids.find(entry.getProperty(Tags::from));
        const auto to = ids.find(entry.getProperty(Tags::to));
        if (from != ids.end() && to != ids.end())
            link({ { from->second, channelFrom(entry.getProperty(Tags::fromChannel).toString()) },
                   { to->second, channelFrom(entry.getProperty(Tags::toChannel).toString()) } });
    }
    commit();
}

int PluginChain::restoreMissing(const Loader& loader)
{
    auto restored = 0;
    for (auto& node : nodes_)
    {
        if (!node.plugin->isMissing())
            continue;
        const auto& old = *node.plugin;
        auto found = makeNode(old.description(), old.ports(), old.state(), loader, node.problem);
        if (found->isMissing())
            continue;
        found->setBypassed(old.isBypassed());
        found->onLatencyChanged = old.onLatencyChanged;
        if (prepared_)
            found->prepare(sampleRate_, maximumFrames_, isNonRealtime());
        node.plugin = std::move(found);
        ++restored;
    }
    if (restored == 0)
        return 0;

    // A new version of a plugin may have lost a plug.
    const auto before = wires_;
    wires_.clear();
    for (const auto& wire : before)
        link(wire);
    commit();
    return restored;
}

bool PluginChain::hasMissing() const
{
    return std::any_of(nodes_.begin(), nodes_.end(), [](const auto& node) { return node.plugin->isMissing(); });
}

// ---------------------------------------------------------------- Bringing changes into the sound

bool PluginChain::isAudioRunning() const
{
    return juce::Time::getMillisecondCounter() - lastBlockMs_.load() < kStalledMs;
}

void PluginChain::commit()
{
    if (prepared_ && gate_.load() == Gate::open)
    {
        if (isAudioRunning())
        {
            commitTimeMs_ = juce::Time::getMillisecondCounter();
            gate_.store(Gate::closing);
            startTimer(2);
        }
        else
        {
            finishCommit();
        }
    }
    listeners_.call(&Listener::chainChanged);
}

void PluginChain::timerCallback()
{
    if (gate_.load() == Gate::closed || juce::Time::getMillisecondCounter() - commitTimeMs_ > kStalledMs)
        finishCommit();
}

void PluginChain::finishCommit()
{
    stopTimer();
    installPlan();
    settleFrames_.store(getLatencySamples());
    gate_.store(Gate::open);
}

void PluginChain::installPlan()
{
    std::vector<ChainPlan::Member> members;
    for (const auto& node : nodes_)
        members.push_back({ node.id, node.plugin });
    std::unique_ptr<ChainPlan> old; // takes removed plugins with it, outside the lock
    {
        const juce::SpinLock::ScopedLockType lock(planLock_);
        for (const auto& node : nodes_)
            node.plugin->adoptLatency();
        old = std::exchange(plan_, std::make_unique<ChainPlan>(members, wires_, kInput, kOutput, maximumFrames_));
    }
    setLatencySamples(plan_->latency());
}

// ---------------------------------------------------------------- AudioProcessor

void PluginChain::prepareToPlay(double sampleRate, int maximumFrames)
{
    ready_ = false;
    setRateAndBufferSizeDetails(sampleRate, maximumFrames);
    hostRate_ = sampleRate;
    hostFrames_ = maximumFrames;
    if (juce::MessageManager::existsAndIsCurrentThread())
        followHost();
    else
        triggerAsyncUpdate();
}

void PluginChain::releaseResources()
{
    ready_ = false;
    hostFrames_ = 0;
    if (juce::MessageManager::existsAndIsCurrentThread())
        followHost();
    else
        triggerAsyncUpdate();
}

void PluginChain::followHost()
{
    cancelPendingUpdate();
    stopTimer();
    std::unique_ptr<ChainPlan> old;
    {
        const juce::SpinLock::ScopedLockType lock(planLock_); // lets a block that is under way finish
        old = std::move(plan_);
    }
    old.reset();
    if (std::exchange(prepared_, false))
        for (const auto& node : nodes_)
            node.plugin->release();
    const auto frames = hostFrames_.load();
    if (frames == 0)
        return;

    sampleRate_ = hostRate_;
    maximumFrames_ = frames;
    for (const auto& node : nodes_)
        node.plugin->prepare(sampleRate_, maximumFrames_, isNonRealtime());
    prepared_ = true;
    installPlan();
    {
        // The host may be calling already, but finds the chain not ready.
        const juce::SpinLock::ScopedLockType lock(planLock_);
        midi_.ensureSize(2048);
        inbox_.clear();
        inputRamp_.reset(sampleRate_, kGainRampSec);
        inputRamp_.setCurrentAndTargetValue(inputGain_);
        outputRamp_.reset(sampleRate_, kGainRampSec);
        outputRamp_.setCurrentAndTargetValue(muted_ ? 0.0f : outputGain_.load());
        gateRamp_.reset(sampleRate_, kGateRampSec);
        gateRamp_.setCurrentAndTargetValue(0.0f);
        settleFrames_ = 0;
        settleLeft_ = getLatencySamples();
        gate_ = Gate::open;
    }
    ready_ = true;
}

void PluginChain::setNonRealtime(bool offline) noexcept
{
    AudioProcessor::setNonRealtime(offline);
    for (const auto& node : nodes_)
        node.plugin->setOffline(offline);
}

void PluginChain::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    lastBlockMs_.store(juce::Time::getMillisecondCounter());
    jassert(audio.getNumChannels() == 2);

    const juce::SpinLock::ScopedTryLockType lock(planLock_);
    if (!lock.isLocked() || !ready_ || plan_ == nullptr)
    {
        audio.clear();
        return;
    }
    for (int start = 0; start < audio.getNumSamples(); start += maximumFrames_)
    {
        juce::AudioBuffer<float> chunk(audio.getArrayOfWritePointers(), 2, start,
                                       juce::jmin(maximumFrames_, audio.getNumSamples() - start));
        processChunk(chunk, midi, start);
    }
    midi.clear();
}

void PluginChain::processChunk(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi, int start)
{
    const auto frames = audio.getNumSamples();
    inputRamp_.setTargetValue(inputGain_);
    inputRamp_.applyGain(audio, frames);
    raisePeaks(inputPeaks_, audio, frames);

    const auto gate = gate_.load();
    if (gate == Gate::closed) // the message thread is about to change the wiring
    {
        audio.clear();
        return;
    }

    midi_.clear();
    midi_.addEvents(midi, start, frames, -start);
    if (gate == Gate::open) // else it waits for the plugins that come with the new wiring
        inbox_.drain(midi_, frames, sampleRate_, juce::Time::getMillisecondCounterHiRes());
    plan_->process(audio, midi_, getPlayHead());

    outputRamp_.setTargetValue(muted_ ? 0.0f : outputGain_.load());
    outputRamp_.applyGain(audio, frames);

    if (const auto settle = settleFrames_.exchange(0); settle > 0)
        settleLeft_ = settle;
    if (settleLeft_ > 0 && gate == Gate::open)
    {
        settleLeft_ -= frames;
        audio.clear();
        return;
    }
    gateRamp_.setTargetValue(gate == Gate::open ? 1.0f : 0.0f);
    gateRamp_.applyGain(audio, frames);
    raisePeaks(outputPeaks_, audio, frames);

    if (gate == Gate::closing && !gateRamp_.isSmoothing())
    {
        auto expected = Gate::closing;
        gate_.compare_exchange_strong(expected, Gate::closed);
    }
}

} // namespace toanjam
