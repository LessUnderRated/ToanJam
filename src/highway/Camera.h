#pragma once

#include <array>

#include "highway/PreparedSong.h"
#include "highway/SceneLayout.h"
#include "highway/SceneMath.h"

namespace toanjam::highway
{

// What the camera looks at: a stretch of the strings.
struct CameraView
{
    float centreX = 0.0f;
    float halfWidth = 7.0f;
};

// The view that shows the framed frets with room around them, without wandering off the neck.
CameraView viewFor(const Framing& framing, const SceneLayout& layout, float aspect);

// Moves between views like a critically damped spring, the same at any frame rate.
class CameraRig
{
public:
    void jumpTo(CameraView view);
    CameraView follow(CameraView target, double elapsedSec);

private:
    struct Spring
    {
        float value = 0.0f;
        float velocity = 0.0f;
        void follow(float target, float elapsedSec);
    };

    Spring centre_;
    Spring width_;
    bool placed_ = false;
};

class Camera
{
public:
    Camera(CameraView view, float aspect, float viewportHeight);

    const std::array<float, 16>& matrix() const { return matrix_; } // column major
    Vec3 eye() const { return eye_; }
    Vec3 up() const { return up_; }
    // World size of a pixel at this point.
    float pixelSize(Vec3 point) const;
    // Edges of the picture at floor level, this far away.
    float leftEdge(float z) const { return eye_.x - halfWidthAt(z); }
    float rightEdge(float z) const { return eye_.x + halfWidthAt(z); }

private:
    float halfWidthAt(float z) const;

    std::array<float, 16> matrix_ {};
    Vec3 eye_;
    Vec3 forward_;
    Vec3 up_;
    float tanHalfWidth_ = 1.0f;
    float pixelsPerUnit_ = 1.0f; // at distance 1
};

} // namespace toanjam::highway
