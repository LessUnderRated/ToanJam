#include "highway/LookStyle.h"

namespace toanjam::highway
{

const LookStyle& styleOf(HighwayLook look)
{
    static const LookStyle stage {
        {},
        false,
        { 0.0009f, 0.0012f, 0.0018f },
        { 0.0030f, 0.0065f, 0.0120f },
        1.0f,
        { 0.014f, 0.205f, 0.220f, 0.62f },
        { 0.050f, 0.397f, 0.745f, 0.042f },
        { 0.060f, 0.420f, 0.560f, 0.30f },
    };
    static const LookStyle lane {
        { 7.4f, 7.7f, 0.475f, 1.0f, 5.6f, 0.9f },
        true,
        { 0.0014f, 0.0030f, 0.0050f },
        { 0.0030f, 0.0090f, 0.0170f },
        0.0f,
        { 0.018f, 0.082f, 0.147f, 0.60f },
        { 0.050f, 0.397f, 0.745f, 0.125f },
        { 0.080f, 0.450f, 0.780f, 0.60f },
    };
    return look == HighwayLook::lane ? lane : stage;
}

} // namespace toanjam::highway
