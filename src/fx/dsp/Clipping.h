#pragma once

#include "fx/dsp/Pair.h"

namespace toanjam::fx
{

// Close to tanh, and exactly 1 from 3 on: soft, monotonic and cheap.
inline Pair softClip(Pair x)
{
    const auto t = clamp(x, 3.0);
    const auto square = t * t;
    return t * (27.0 + square) / (27.0 + 9.0 * square);
}

// The same curve around a working point off its centre, which brings in even harmonics.
struct BiasedClip
{
    explicit BiasedClip(double bias) : bias_(bias), offset_(softClip(bias)) {}
    Pair operator()(Pair x) const { return softClip(x + bias_) - offset_; }

private:
    Pair bias_, offset_;
};

} // namespace toanjam::fx
