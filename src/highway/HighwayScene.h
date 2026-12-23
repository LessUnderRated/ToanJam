#pragma once

#include "audio/TransportEngine.h"
#include "highway/Camera.h"
#include "highway/DrawList.h"
#include "highway/HighwaySettings.h"
#include "highway/PreparedSong.h"

namespace toanjam::highway
{

struct FrameState
{
    double playheadSec = 0.0;
    LoopRegion loop;
    int countInBeats = 0; // beats left to count, 0 when not counting
    CameraView view;
    int width = 1280;
    int height = 720;
};

// Turns a moment of a prepared song into triangles. The same input always gives the same
// picture: hits, glows and fades follow from the song position, not from earlier frames.
class HighwayScene
{
public:
    void build(const PreparedSong& song, const HighwaySettings& settings, const FrameState& frame);

    // In painting order. Only the solids write depth.
    const Mesh<FlatVertex>& floor() const { return floor_; }
    const Mesh<SolidVertex>& solids() const { return solids_; }
    const Mesh<FlatVertex>& world() const { return world_; }
    const Mesh<FlatVertex>& labels() const { return labels_; }   // never hidden by what stands in front
    const Mesh<FlatVertex>& overlay() const { return overlay_; } // x and y in picture heights from the middle

    const Camera& camera() const { return camera_; }
    const TextAtlas& atlas() const { return atlas_; }
    const LookStyle& style() const { return *style_; }

private:
    TextAtlas atlas_;
    const LookStyle* style_ = &styleOf(HighwayLook::stage);
    Camera camera_ { {}, {}, 1.0f, 1.0f };
    Mesh<FlatVertex> floor_;
    Mesh<SolidVertex> solids_;
    Mesh<FlatVertex> world_;
    Mesh<FlatVertex> labels_;
    Mesh<FlatVertex> overlay_;
};

} // namespace toanjam::highway
