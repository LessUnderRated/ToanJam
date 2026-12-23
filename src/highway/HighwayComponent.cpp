#include "highway/HighwayComponent.h"

namespace toanjam
{

namespace
{
double clockSec()
{
    return juce::Time::getMillisecondCounterHiRes() * 0.001;
}
} // namespace

HighwayComponent::HighwayComponent(TransportEngine& transport)
    : transport_(transport)
{
    setOpaque(true);
    context_.setPreferredVersion({ 3, 2 });
    context_.setPixelFormat({ 8, 8, 0, 0 });
    context_.setComponentPaintingEnabled(false); // painting would have to wait for the message thread
    context_.setContinuousRepainting(true);
    context_.setRenderer(this);
    context_.attachTo(*this);
    startTimerHz(60);
}

HighwayComponent::~HighwayComponent()
{
    context_.detach();
}

void HighwayComponent::setSong(std::shared_ptr<const Song> song)
{
    song_ = std::move(song);
    prepare();
}

void HighwayComponent::setActiveTrackIndex(std::size_t index)
{
    if (trackIndex_ == index)
        return;
    trackIndex_ = index;
    prepare();
}

void HighwayComponent::setSettings(const HighwaySettings& settings)
{
    if (settings_ == settings)
        return;
    settings_ = settings;
    publish();
}

void HighwayComponent::setGhostNotesVisible(bool visible)
{
    auto settings = settings_;
    settings.ghostNotes = visible;
    setSettings(settings);
}

void HighwayComponent::prepare()
{
    prepared_ = song_ != nullptr ? highway::prepareSong(*song_, trackIndex_) : std::make_shared<highway::PreparedSong>();
    publish();
}

void HighwayComponent::publish()
{
    Shared next { prepared_, settings_ };
    {
        const juce::SpinLock::ScopedLockType lock(sharedLock_);
        std::swap(shared_, next);
    }
    wake();
}

void HighwayComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
}

// Draws continuously while something moves and rests when nothing does.
void HighwayComponent::wake()
{
    awakeUntilSec_ = clockSec() + 2.0;
    if (!awake_)
        context_.setContinuousRepainting(true);
    awake_ = true;
}

void HighwayComponent::timerCallback()
{
    transport_.advanceFrame(); // the one place that drives the transport

    const auto position = transport_.getPositionSec();
    const auto loop = transport_.getLoopRegion();
    if (transport_.isPlaying() || position != seenPositionSec_ || loop.startSec != seenLoop_.startSec
        || loop.endSec != seenLoop_.endSec || loop.enabled != seenLoop_.enabled)
        wake();
    seenPositionSec_ = position;
    seenLoop_ = loop;

    if (awake_ && clockSec() > awakeUntilSec_)
    {
        awake_ = false;
        context_.setContinuousRepainting(false);
    }
}

void HighwayComponent::newOpenGLContextCreated()
{
    if (!scene_)
        scene_.emplace();
    ready_ = pipeline_.create();
}

void HighwayComponent::openGLContextClosing()
{
    pipeline_.destroy();
    ready_ = false;
}

void HighwayComponent::renderOpenGL()
{
    if (!ready_)
        return;

    Shared shared;
    {
        const juce::SpinLock::ScopedLockType lock(sharedLock_);
        shared = shared_;
    }

    const auto now = clockSec();
    const auto scale = context_.getRenderingScale();
    highway::FrameState frame;
    frame.width = juce::jmax(1, juce::roundToInt(scale * getWidth()));
    frame.height = juce::jmax(1, juce::roundToInt(scale * getHeight()));
    frame.loop = transport_.getLoopRegion();
    frame.playbackRate = transport_.getPlaybackRate();
    frame.countInBeats = transport_.getCountInBeatsRemaining();
    frame.playheadSec = clock_.advance(now, transport_.getPositionSec(),
                                       transport_.isPlaying() && frame.countInBeats == 0, frame.playbackRate);

    const auto& track = shared.song->track;
    const highway::SceneLayout layout(track.stringCount, track.fretCount, shared.settings);
    const auto view = highway::viewAt(track, layout, shared.settings, frame.playheadSec,
                                      static_cast<float>(frame.width) / static_cast<float>(frame.height));
    if (shared.settings.camera == HighwayCamera::still || shared.song != framedSong_)
        cameraRig_.jumpTo(view);
    framedSong_ = shared.song;
    frame.view = cameraRig_.follow(view, now - lastFrameSec_);
    lastFrameSec_ = now;

    scene_->build(*shared.song, shared.settings, frame);
    pipeline_.draw(*scene_, frame);
}

} // namespace toanjam
