#pragma once

#include <memory>
#include <vector>

#include "modules/LevelMeter.h"
#include "modules/ModulePanel.h"

namespace toanjam
{

// Channel strips for everything that makes sound, in signal order, with the master fixed at
// the right. Double click a fader or pan knob to reset it, click a track's name to edit it.
class MixerPanel final : public ModulePanel
{
public:
    MixerPanel(SongDocument& document, TransportEngine& transport);
    ~MixerPanel() override;

    void resized() override;

private:
    class Strip;

    void contentChanged() override;
    void playbackMoved(double, bool) override {}
    void frame() override;

    juce::Viewport viewport_;
    juce::Component strips_;
    std::vector<std::unique_ptr<Strip>> channels_; // all but the master
    std::unique_ptr<Strip> master_;
    std::size_t trackStrips_ = 0;
    double lastFrameSec_ = 0.0;
};

} // namespace toanjam
