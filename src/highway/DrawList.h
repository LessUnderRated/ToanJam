#pragma once

#include <cstdint>
#include <vector>

#include "highway/Camera.h"
#include "highway/SceneMath.h"
#include "highway/TextAtlas.h"

namespace toanjam::highway
{

// How the fragment shader fills a flat shape. Keep in step with kFlatFragment in Shaders.h.
enum class Shape
{
    line,   // soft across u; p = softness 0-1
    ribbon, // bright edges along v; p = edge brightness
    glow,   // round falloff from the middle
    ring,   // p = radius, q = thickness, both 0-1
    disc,
    glyph,  // p = outline 0-1
    string, // round metal rod across u; p = how brightly it rings
    frame   // outline with rounded corners; p = width over height, q = thickness, 1 = half the height
};

struct FlatVertex
{
    float x, y, z;
    float u, v;
    float r, g, b, a;
    float shape, p, q, additive;
};

struct SolidVertex
{
    float x, y, z;
    float nx, ny, nz;
    float r, g, b, a;
    float glow;
};

template <typename Vertex>
struct Mesh
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;

    void clear()
    {
        vertices.clear();
        indices.clear();
    }
};

struct Fill
{
    Shape shape = Shape::line;
    float p = 0.0f;
    float q = 0.0f;
    float additive = 0.0f; // 0 covers what is behind, 1 only adds light
};

enum class Align
{
    left,
    centre,
    right
};

// Appends flat, blended shapes to a mesh in painting order.
class FlatPainter
{
public:
    FlatPainter(Mesh<FlatVertex>& mesh, const Camera& camera, TextAtlas& atlas)
        : mesh_(mesh), camera_(camera), atlas_(atlas) {}

    void clear() { mesh_.clear(); }

    // Corners run a (u0 v0), b (u1 v0), c (u1 v1), d (u0 v1).
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Ink ink, Fill fill);
    // A rectangle on the floor with u across x.
    void floorRect(float x0, float x1, float z0, float z1, float y, Ink near, Ink far, Fill fill = {});
    // Turned towards the camera and never thinner than about a pixel, so it does not flicker.
    void line(Vec3 a, Vec3 b, float width, Ink from, Ink to, Fill fill = { Shape::line, 0.5f });
    void line(Vec3 a, Vec3 b, float width, Ink ink) { line(a, b, width, ink, ink); }
    // Faces the camera.
    void sprite(Vec3 centre, float halfWidth, float halfHeight, Ink ink, Fill fill);

    // One cross-section of a strip; consecutive ones are joined.
    void beginStrip(Fill fill);
    void stripPoint(Vec3 left, Vec3 right, float v, Ink ink);

    // origin is on the baseline; right and up are unit vectors, height that of a capital.
    void text(const juce::String& text, Vec3 origin, Vec3 right, Vec3 up, float height, Align align, Ink ink,
              float outline = 0.75f, float additive = 0.0f);
    float textWidth(const juce::String& text) { return atlas_.width(text); }

private:
    void vertex(Vec3 position, float u, float v, Ink ink, const Fill& fill);
    void joinLastFour();

    Mesh<FlatVertex>& mesh_;
    const Camera& camera_;
    TextAtlas& atlas_;
    Fill stripFill_;
    bool stripStarted_ = false;
};

// Outline of a solid seen from the front, counter-clockwise, with the direction each point faces.
struct Outline
{
    static constexpr int kMaxPoints = 8;
    float x[kMaxPoints] {};
    float y[kMaxPoints] {};
    float nx[kMaxPoints] {};
    float ny[kMaxPoints] {};
    int count = 0;
};

Outline roundedBox(float halfWidth, float halfHeight, float corner);
Outline diamond(float halfWidth, float halfHeight, float corner);
Outline pointedBar(float halfWidth, float halfHeight, float point); // ends taper to a point

struct SolidLook
{
    Ink ink;
    float glow = 0.0f;
    float bevel = 0.045f;
    float tilt = 0.0f; // radians, leaning the top away from the player
};

// Appends the outline pushed through halfDepth both ways, with bevelled front and back edges.
void addSolid(Mesh<SolidVertex>& mesh, const Outline& outline, Vec3 centre, float halfDepth, const SolidLook& look);
// The same with the middle left open; border is the width of what remains.
void addOpenFrame(Mesh<SolidVertex>& mesh, const Outline& outline, float border, Vec3 centre, float halfDepth,
                  const SolidLook& look);

} // namespace toanjam::highway
