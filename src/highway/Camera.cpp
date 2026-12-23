#include "highway/Camera.h"

namespace toanjam::highway
{

namespace
{
constexpr float kNear = 0.5f;
constexpr float kFar = 260.0f;
constexpr float kSpringRate = 5.0f; // 1/s
constexpr float kMargin = 0.9f;     // beside the outermost fret
constexpr float kLeastHalfWidth = 5.4f;

// How far to back away so that this much of the strings fits to either side. The top
// string is the nearest and so the tightest.
float distanceFor(float halfWidth, const CameraPose& pose, const SceneLayout& layout, float aspect)
{
    const auto sine = std::sin(pose.pitch);
    return (halfWidth / (pose.tanHalfFov * aspect) + layout.topY() * sine) / (pose.height * sine + pose.back * std::cos(pose.pitch));
}

float halfWidthFor(float distance, const CameraPose& pose, const SceneLayout& layout, float aspect)
{
    const auto sine = std::sin(pose.pitch);
    return pose.tanHalfFov * aspect * (distance * (pose.height * sine + pose.back * std::cos(pose.pitch)) - layout.topY() * sine);
}

// The same for the upper edge of the picture, which far notes on the top string come close
// to when there are many strings and the camera looks down a lot.
float distanceForHeight(const CameraPose& pose, const SceneLayout& layout)
{
    constexpr float kFarthestSeen = SceneLayout::kLength * 0.9f;
    const auto slope = std::tan(pose.pitch - std::atan(pose.tanHalfFov)); // of the line of sight along that edge
    return (layout.topY() + slope * kFarthestSeen) / (pose.height - slope * pose.back);
}
} // namespace

CameraView viewAt(const PreparedTrack& track, const SceneLayout& layout, const HighwaySettings& settings, double timeSec,
                  float aspect)
{
    constexpr float kPastNut = 2.4f; // most empty space to leave beside the neck
    const auto& pose = poseFor(settings);
    const auto nut = layout.wireX(0.0f);
    const auto end = layout.wireX(static_cast<float>(layout.fretCount()));
    const auto span = [&](const Framing& framing)
    { return std::pair { layout.wireX(framing.low - 1.0f), layout.wireX(framing.high) }; };
    const auto fit = [&](float centre, float halfWidth, float closest)
    {
        CameraView view;
        view.distance = std::max({ closest, distanceFor(halfWidth, pose, layout, aspect), distanceForHeight(pose, layout) });
        const auto half = halfWidthFor(view.distance, pose, layout, aspect);
        const auto left = std::min(nut, end) - kPastNut + half;
        const auto right = std::max(nut, end) + kPastNut - half;
        view.centreX = left > right ? (left + right) * 0.5f : std::clamp(centre, left, right);
        return view;
    };

    const auto [a, b] = span(track.range);
    const auto wholeCentre = (a + b) * 0.5f;
    const auto wholeHalf = std::max(kLeastHalfWidth, std::abs(b - a) * 0.5f + kMargin);
    if (settings.camera == HighwayCamera::still)
        return fit(wholeCentre, wholeHalf, 1.0f);

    const auto [c, d] = span(track.framingAt(timeSec));
    const auto centre = lerp(wholeCentre, (c + d) * 0.5f, pose.followShare);
    const auto needed = std::max(std::abs(c - centre), std::abs(d - centre)) + kMargin;
    return fit(centre, std::max(needed, std::min(wholeHalf, pose.followHalfWidth)), pose.followDistance);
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
    distance_ = { view.distance, 0.0f };
}

CameraView CameraRig::follow(CameraView target, double elapsedSec)
{
    const auto step = static_cast<float>(std::clamp(elapsedSec, 0.0, 0.5));
    centre_.follow(target.centreX, step);
    distance_.follow(target.distance, step);
    return { centre_.value, distance_.value };
}

Camera::Camera(CameraView view, const CameraPose& pose, float aspect, float viewportHeight)
{
    eye_ = { view.centreX, pose.height * view.distance, -pose.back * view.distance };
    forward_ = { 0.0f, -std::sin(pose.pitch), std::cos(pose.pitch) };
    up_ = { 0.0f, std::cos(pose.pitch), std::sin(pose.pitch) };
    tanHalfHeight_ = pose.tanHalfFov;
    tanHalfWidth_ = pose.tanHalfFov * aspect;
    pixelsPerUnit_ = viewportHeight * 0.5f / tanHalfHeight_;

    const auto sx = 1.0f / tanHalfWidth_;
    const auto sy = 1.0f / tanHalfHeight_;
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

Vec3 Camera::project(Vec3 point) const
{
    const auto offset = point - eye_;
    const auto depth = std::max(kNear, dot(offset, forward_));
    return { offset.x / (depth * tanHalfWidth_), dot(offset, up_) / (depth * tanHalfHeight_), depth };
}

float Camera::halfWidthAt(float z) const
{
    return dot(Vec3 { 0.0f, 0.0f, z } - Vec3 { 0.0f, eye_.y, eye_.z }, forward_) * tanHalfWidth_;
}

} // namespace toanjam::highway
