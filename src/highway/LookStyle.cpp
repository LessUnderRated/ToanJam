#include "highway/LookStyle.h"

namespace toanjam::highway
{

const LookStyle& styleOf(HighwayLook look)
{
    static const LookStyle stage {
        { 5.53f, 8.63f, 0.2541f, 0.3541f, 0.55f, 8.0f, 0.95f },
        { 8.23f, 8.90f, 0.4476f, 0.3443f, 0.55f, 8.0f, 0.95f },
        false,
        { 0.0009f, 0.0012f, 0.0018f },
        { 0.0016f, 0.0028f, 0.0045f },
        1.0f,
        { 0.0137f, 0.2542f, 0.2623f, 0.53f },
        { 0.275f, 0.366f, 0.434f, 0.020f },
    };
    static const LookStyle lane {
        { 4.72f, 7.28f, 0.2935f, 0.3346f, 1.0f, 5.6f, 0.90f },
        { 7.55f, 7.82f, 0.4786f, 0.3346f, 1.0f, 5.6f, 0.90f },
        true,
        { 0.0015f, 0.0033f, 0.0052f },
        { 0.0020f, 0.0050f, 0.0085f },
        0.0f,
        { 0.0176f, 0.0823f, 0.1470f, 0.55f },
        { 0.275f, 0.366f, 0.434f, 0.042f },
    };
    return look == HighwayLook::lane ? lane : stage;
}

const CameraPose& poseFor(const HighwaySettings& settings)
{
    const auto& style = styleOf(settings.look);
    return settings.cameraHeight == HighwayCameraHeight::high ? style.high : style.low;
}

} // namespace toanjam::highway
