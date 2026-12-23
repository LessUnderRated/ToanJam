#include "app/PluginSession.h"

namespace toanjam
{

PluginSession::PluginSession(juce::File file)
    : file_(std::move(file))
    , startingMark_(file_.withFileExtension("starting"))
{
    restore();
    host_.library().addListener(this);
    host_.chain()->addListener(this);
    startTimer(kSettleMs);
}

PluginSession::~PluginSession()
{
    stopTimer();
    host_.chain()->removeListener(this);
    host_.library().removeListener(this);
    save();
    startingMark_.deleteFile();
}

void PluginSession::restore()
{
    const auto state = juce::parseXML(file_);
    if (state == nullptr)
        return;

    if (startingMark_.existsAsFile())
    {
        for (auto* child : state->getChildIterator())
        {
            if (!PluginChain::isChain(juce::ValueTree::fromXml(*child)))
                continue;
            const auto kept = file_.getSiblingFile("Skipped chain.toanchain");
            if (child->writeTo(kept))
                skippedChain_ = kept;
            state->removeChildElement(child, true);
            break;
        }
    }
    startingMark_.create();
    host_.restoreState(*state);
}

void PluginSession::save() const
{
    host_.saveState()->writeTo(file_);
}

void PluginSession::timerCallback()
{
    stopTimer();
    startingMark_.deleteFile();
    save();
}

} // namespace toanjam
