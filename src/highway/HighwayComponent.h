#pragma once

#include <memory>
#include <optional>

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "highway/Camera.h"
#include "highway/GlPipeline.h"
#include "highway/HighwayScene.h"
#include "highway/HighwaySettings.h"
#include "highway/PreparedSong.h"
#include "song/SongTypes.h"

namespace toanjam
{

// The 3D view of the active track, following the transport. On Windows it is a native
// child window, so popovers shown over it have to be on the desktop.
class HighwayComponent final : public juce::Component,
                               private juce::OpenGLRenderer,
                               private juce::Timer
{
public:
    explicit HighwayComponent(TransportEngine& transport);
    ~HighwayComponent() override;

    void setSong(std::shared_ptr<const Song> song);
    void setActiveTrackIndex(std::size_t index);

    void setSettings(const HighwaySettings& settings);
    const HighwaySettings& getSettings() const { return settings_; }
    void setGhostNotesVisible(bool visible);
    bool isGhostNotesVisible() const { return settings_.ghostNotes; }

    void paint(juce::Graphics& g) override;

private:
    // What the render thread draws from, besides the position it asks the transport for
    // itself. Swapped whole; the lock only covers the copy.
    struct Shared
    {
        std::shared_ptr<const highway::PreparedSong> song = std::make_shared<highway::PreparedSong>();
        HighwaySettings settings;
        LoopRegion loop;
    };

    void prepare();
    void publish();
    void wake();

    void timerCallback() override;
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    // Message thread
    TransportEngine& transport_;
    std::shared_ptr<const Song> song_;
    std::shared_ptr<const highway::PreparedSong> prepared_ = std::make_shared<highway::PreparedSong>();
    std::size_t trackIndex_ = 0;
    HighwaySettings settings_;
    LoopRegion loop_;
    double seenPositionSec_ = -1.0;
    double awakeUntilSec_ = 0.0;
    bool awake_ = true;

    juce::SpinLock sharedLock_;
    Shared shared_;

    // Render thread
    std::optional<highway::HighwayScene> scene_;
    highway::GlPipeline pipeline_;
    highway::CameraRig cameraRig_;
    std::shared_ptr<const highway::PreparedSong> framedSong_; // the one the camera last looked at
    double lastFrameSec_ = 0.0;
    bool ready_ = false;

    juce::OpenGLContext context_;
};

} // namespace toanjam
