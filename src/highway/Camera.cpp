#include "highway/Camera.h"

namespace toanjam::highway
{

namespace
{
// Pose for a view of kBaseHalfWidth; wider views back away along the same line of sight.
constexpr float kTanHalfFov = 0.364f; // 40 degrees from top to bottom
constexpr float kPitch = 0.437f;
constexpr float kEyeHeight = 8.0f;
constexpr float kEyeBack = 8.8f;
constexpr float kViewDepth = 10.6f; // from the eye to the middle of the strings
constexpr float kNear = 0.5f;
constexpr float kFar = 160.0f;
constexpr float kLeastHalfWidth = 6.6f;
constexpr float kMargin = 2.0f;      // units beside the framed frets
constexpr float kSpringRate = 5.0f;  // 1/s
} // namespace

CameraView viewFor(const Framing& framing, const SceneLayout& layout, float aspect)
{
    const auto a = layout.wireX(framing.low - 1.0f);
    const auto b = layout.wireX(framing.high);
    const auto nut = layout.wireX(0.0f);
    const auto end = layout.wireX(static_cast<float>(layout.fretCount()));
    const auto left = std::min(nut, end) - 1.7f;
    const auto right = std::max(nut, end) + 1.0f;

    CameraView view;
    view.halfWidth = std::max({ kLeastHalfWidth, std::abs(b - a) * 0.5f + kMargin, kViewDepth * kTanHalfFov * aspect * 0.8f });
    view.centreX = right - left < 2.0f * view.halfWidth
        ? (left + right) * 0.5f
        : std::clamp((a + b) * 0.5f, left + view.halfWidth, right - view.halfWidth);
    return view;
}

void CameraRig::Spring::follow(float target, float elapsedSec)
{
    // Exact solution of the critically damped equation over the step.
    const auto offset = value - target;
    const auto change = velocity + kSpringRate * offset;
    const auto decay = std::exp(-kSpringRate * elapsedSec);
    value = target + (offset + change * elapsedSec) * decay;
    velocity = (velocity - kSpringRate * change * elapsedSec) * decay;
}

void CameraRig::jumpTo(CameraView view)
{
    centre_ = { view.centreX, 0.0f };
    width_ = { view.halfWidth, 0.0f };
    placed_ = true;
}

CameraView CameraRig::follow(CameraView target, double elapsedSec)
{
    if (!placed_)
        jumpTo(target);
    const auto step = static_cast<float>(std::clamp(elapsedSec, 0.0, 0.5));
    centre_.follow(target.centreX, step);
    width_.follow(target.halfWidth, step);
    return { centre_.value, width_.value };
}

Camera::Camera(CameraView view, float aspect, float viewportHeight)
{
    const auto scale = view.halfWidth / (kViewDepth * kTanHalfFov * aspect);
    eye_ = { view.centreX, kEyeHeight * scale, -kEyeBack * scale };
    forward_ = { 0.0f, -std::sin(kPitch), std::cos(kPitch) };
    up_ = { 0.0f, std::cos(kPitch), std::sin(kPitch) };
    tanHalfWidth_ = kTanHalfFov * aspect;
    pixelsPerUnit_ = viewportHeight * 0.5f / kTanHalfFov;

    const auto sx = 1.0f / tanHalfWidth_;
    const auto sy = 1.0f / kTanHalfFov;
    const auto zScale = (kFar + kNear) / (kFar - kNear);
    const auto zShift = -2.0f * kFar * kNear / (kFar - kNear);
    const auto forwardEye = dot(forward_, eye_);
    matrix_ = { sx, 0.0f, 0.0f, 0.0f,
                0.0f, sy * up_.y, zScale * forward_.y, forward_.y,
                0.0f, sy * up_.z, zScale * forward_.z, forward_.z,
                -sx * eye_.x, -sy * dot(up_, eye_), -zScale * forwardEye + zShift, -forwardEye };
}

float Camera::pixelSize(Vec3 point) const
{
    return std::max(kNear, dot(point - eye_, forward_)) / pixelsPerUnit_;
}

float Camera::halfWidthAt(float z) const
{
    return dot(Vec3 { 0.0f, 0.0f, z } - Vec3 { 0.0f, eye_.y, eye_.z }, forward_) * tanHalfWidth_;
}

} // namespace toanjam::highway
