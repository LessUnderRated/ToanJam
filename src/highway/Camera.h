#pragma once

#include <array>

#include "highway/LookStyle.h"
#include "highway/PreparedSong.h"
#include "highway/SceneLayout.h"
#include "highway/SceneMath.h"

namespace toanjam::highway
{

struct CameraView
{
    float centreX = 0.0f;
    float distance = 1.0f; // times the distance of the pose
};

// Where the camera should be at this moment. A still camera gets the same answer for the
// whole track: every fret it uses, as large as the picture allows.
CameraView viewAt(const PreparedTrack& track, const SceneLayout& layout, const HighwaySettings& settings, double timeSec,
                  float aspect);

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
    Spring distance_;
};

class Camera
{
public:
    Camera(CameraView view, const CameraPose& pose, float aspect, float viewportHeight);

    const std::array<float, 16>& matrix() const { return matrix_; } // column major
    Vec3 eye() const { return eye_; }
    Vec3 up() const { return up_; }
    // World size of a pixel at this point.
    float pixelSize(Vec3 point) const;
    // Position in the picture: x and y from -1 to 1.
    Vec3 project(Vec3 point) const;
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
    float tanHalfHeight_ = 1.0f;
    float pixelsPerUnit_ = 1.0f; // at distance 1
};

} // namespace toanjam::highway
