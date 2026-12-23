#pragma once

#include "audio/AudioTypes.h"
#include "highway/Camera.h"
#include "highway/DrawList.h"
#include "highway/HighwaySettings.h"
#include "highway/PreparedSong.h"

namespace toanjam::highway
{

struct FrameState
{
    double playheadSec = 0.0;
    double playbackRate = 1.0;
    LoopRegion loop;
    int countInBeats = 0; // beats left to count, 0 when not counting
    CameraView view;
    int width = 1280;
    int height = 720;
};

// Turns a moment of a prepared song into triangles. The same input always gives the same
// picture: hits and fades follow from the song position, not from earlier frames.
class HighwayScene
{
public:
    void build(const PreparedSong& song, const HighwaySettings& settings, const FrameState& frame);

    // In painting order. The strings are in front of the tiles, which come from behind them, and
    // nothing at all can cover a number.
    const Mesh<FlatVertex>& board() const { return board_; }
    const Mesh<SolidVertex>& tiles() const { return tiles_; }
    const Mesh<FlatVertex>& strings() const { return strings_; }
    const Mesh<FlatVertex>& numbers() const { return numbers_; }
    const Mesh<FlatVertex>& overlay() const { return overlay_; } // x and y in picture heights from the middle

    const Camera& camera() const { return camera_; }
    const TextAtlas& atlas() const { return atlas_; }
    const LookStyle& style() const { return *style_; }
    HighwayBackdrop backdrop() const { return backdrop_; }

private:
    TextAtlas atlas_;
    const LookStyle* style_ = &styleOf(HighwayLook::stage);
    HighwayBackdrop backdrop_ = HighwayBackdrop::stars;
    Camera camera_ { {}, {}, 1.0f, 1.0f };
    Mesh<FlatVertex> board_;
    Mesh<SolidVertex> tiles_;
    Mesh<FlatVertex> strings_;
    Mesh<FlatVertex> numbers_;
    Mesh<FlatVertex> overlay_;
};

} // namespace toanjam::highway
