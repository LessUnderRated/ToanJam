#include "audio/synth/PitchCurve.h"

#include <algorithm>

namespace toanjam
{

namespace
{
constexpr double kVibratoHz = 5.6;
constexpr double kTwoPi = 6.283185307179586;
} // namespace

void PitchCurve::start(const NoteEvent& note, const PitchPoint* curve, float vibratoCents)
{
    count_ = std::clamp(note.curvePointCount, 0, static_cast<int>(points_.size()));
    std::copy_n(curve + note.firstCurvePoint, count_, points_.begin());
    segment_ = 0;
    base_ = note.pitch;
    const auto marked = hasTechnique(note.techniques, Technique::vibrato);
    vibratoSemitones_ = marked ? std::max(0.5f, vibratoCents * 0.015f) : vibratoCents * 0.01f;
    vibratoDelaySec_ = marked ? 0.06f : 0.25f;
    songAge_ = 0.0;
    realAge_ = 0.0;
}

void PitchCurve::advance(double songSec, double realSec)
{
    songAge_ += songSec;
    realAge_ += realSec;
    while (segment_ + 1 < count_ && songAge_ > points_[static_cast<std::size_t>(segment_ + 1)].offsetSec)
        ++segment_;
}

float PitchCurve::pitch() const
{
    auto pitch = base_;
    if (count_ > 0)
    {
        const auto& from = points_[static_cast<std::size_t>(segment_)];
        const auto& to = points_[static_cast<std::size_t>(std::min(segment_ + 1, count_ - 1))];
        const auto span = to.offsetSec - from.offsetSec;
        const auto t = span > 0.0f ? std::clamp((static_cast<float>(songAge_) - from.offsetSec) / span, 0.0f, 1.0f) : 1.0f;
        pitch += from.semitones + t * (to.semitones - from.semitones);
    }
    if (vibratoSemitones_ > 0.0f && realAge_ > vibratoDelaySec_)
    {
        const auto since = realAge_ - vibratoDelaySec_;
        const auto depth = vibratoSemitones_ * static_cast<float>(std::min(1.0, since / 0.25));
        pitch += depth * static_cast<float>(std::sin(kTwoPi * kVibratoHz * since)) * 0.5f;
    }
    return pitch;
}

} // namespace toanjam
