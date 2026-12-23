#pragma once

#include <algorithm>
#include <cmath>

namespace toanjam::highway
{

struct Vec3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3 operator+(Vec3 o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec3 operator-(Vec3 o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vec3 operator*(float k) const { return { x * k, y * k, z * k }; }
};

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalised(Vec3 v)
{
    const auto len = length(v);
    return len > 1.0e-6f ? v * (1.0f / len) : Vec3 { 0.0f, 0.0f, 0.0f };
}

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float saturate(float x) { return std::clamp(x, 0.0f, 1.0f); }
inline float smoothstep(float edge0, float edge1, float x)
{
    const auto t = saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

// Linear light. Components above 1 bloom.
struct Ink
{
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    Ink withAlpha(float alpha) const { return { r, g, b, alpha }; }
    Ink faded(float k) const { return { r, g, b, a * k }; }
    Ink lit(float k) const { return { r * k, g * k, b * k, a }; }
    Ink mixed(Ink o, float t) const
    {
        return { lerp(r, o.r, t), lerp(g, o.g, t), lerp(b, o.b, t), lerp(a, o.a, t) };
    }
};

} // namespace toanjam::highway
