#pragma once

// GLSL 1.50 for the highway. Everything is drawn in linear light into a floating point
// target and turned into screen colours in one last step.
namespace toanjam::highway::shaders
{

inline constexpr const char* kHeader = "#version 150\n";

// A triangle that covers the screen, from gl_VertexID alone.
inline constexpr const char* kScreenVertex = R"(
out vec2 uv;
void main()
{
    uv = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)";

inline constexpr const char* kBackgroundFragment = R"(
in vec2 uv;
out vec4 result;
uniform float aspect;
uniform float shift; // sideways position of the camera
uniform float time;
uniform vec3 sky;
uniform vec3 skyGlow;
uniform float starlight;
uniform float snowfall;

float hash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float stars(vec2 p, float density)
{
    vec2 cell = floor(p);
    vec2 spot = vec2(hash(cell + 7.1), hash(cell + 19.7)) * 0.7 + 0.15;
    float lucky = hash(cell + 3.3);
    float size = 0.012 + 0.03 * hash(cell + 41.0);
    float twinkle = 0.75 + 0.25 * sin(time * (0.6 + 2.0 * lucky) + 40.0 * lucky);
    float d = length(fract(p) - spot);
    return step(1.0 - density, lucky) * smoothstep(size + 0.02, size * 0.3, d) * twinkle;
}

// One layer of flakes. Each sways on its own as it comes down.
float snow(vec2 p, float cells, float speed, float size, float layer)
{
    p = p * cells + vec2(layer * 17.3, time * speed * cells);
    vec2 cell = floor(p);
    float own = hash(cell + layer);
    vec2 spot = vec2(0.3 + 0.4 * hash(cell + 5.7 + layer), 0.3 + 0.4 * hash(cell + 23.1 + layer));
    spot.x += 0.16 * sin(time * (0.5 + own) + 6.28 * own);
    float radius = size * (0.6 + 0.7 * own);
    return step(0.78, hash(cell + 31.7 + layer)) * (1.0 - smoothstep(radius * 0.35, radius, length(fract(p) - spot)));
}

void main()
{
    vec2 p = vec2((uv.x - 0.5) * aspect, uv.y - 0.5);
    vec3 colour = mix(skyGlow, sky, smoothstep(0.0, 0.9, length((p - vec2(0.0, 0.36)) * vec2(0.5, 1.0))));
    if (starlight > 0.0)
    {
        float light = stars((p + vec2(shift * 0.004, 0.0)) * 19.0, 0.20) * 0.09
                    + stars((p + vec2(shift * 0.008, 0.0)) * 10.0 + 50.0, 0.12) * 0.20;
        colour += vec3(0.62, 0.80, 1.0) * light * starlight;
    }
    if (snowfall > 0.0)
    {
        float flakes = snow(p + vec2(shift * 0.004, 0.0), 26.0, 0.030, 0.060, 1.0) * 0.035
                     + snow(p + vec2(shift * 0.007, 0.0), 16.0, 0.050, 0.055, 2.0) * 0.065
                     + snow(p + vec2(shift * 0.011, 0.0), 10.0, 0.080, 0.048, 3.0) * 0.10;
        colour += vec3(0.80, 0.90, 1.0) * flakes * snowfall;
    }
    result = vec4(colour, 1.0);
}
)";

inline constexpr const char* kSolidVertex = R"(
in vec3 position;
in vec3 normal;
in vec4 colour;
out vec3 world;
out vec3 facing;
out vec3 body;
flat out float cover; // interpolating would make opaque tiles let a trace of light through
uniform mat4 matrix;
void main()
{
    gl_Position = matrix * vec4(position, 1.0);
    world = position;
    facing = normal;
    body = colour.rgb;
    cover = colour.a;
}
)";

inline constexpr const char* kSolidFragment = R"(
in vec3 world;
in vec3 facing;
in vec3 body;
flat in float cover;
out vec4 result;
uniform vec3 eye;
uniform vec2 fog;
void main()
{
    vec3 n = normalize(facing);
    vec3 v = normalize(eye - world);
    vec3 l = normalize(vec3(-0.30, 0.90, -0.36));
    // The top catches the light, the sides are in shade.
    vec3 share = n * n;
    float light = share.z + share.x * (n.x < 0.0 ? 0.42 : 0.26) + share.y * (n.y > 0.0 ? 1.0 : 0.12);
    float sheen = n.y > 0.0 ? 0.22 * share.y : 0.0;
    float gloss = pow(max(dot(n, normalize(l + v)), 0.0), 60.0);
    float clear = 1.0 - smoothstep(fog.x, fog.y, world.z);
    float a = cover * clear * clear;
    result = vec4((mix(body * light, vec3(1.0), sheen) + vec3(0.10) * gloss) * a, a);
}
)";

inline constexpr const char* kFlatVertex = R"(
in vec3 position;
in vec2 texCoord;
in vec4 colour;
in vec4 shape;
out vec2 uv;
out vec4 tint;
flat out vec4 kind;
out float ahead;
uniform mat4 matrix;
void main()
{
    gl_Position = matrix * vec4(position, 1.0);
    uv = texCoord;
    tint = colour;
    kind = shape;
    ahead = position.z;
}
)";

// kind = shape, p, q, additive; see Shape in DrawList.h.
inline constexpr const char* kFlatFragment = R"(
in vec2 uv;
in vec4 tint;
flat in vec4 kind;
in float ahead;
out vec4 result;
uniform vec2 fog;
uniform sampler2D atlas;
void main()
{
    int shape = int(kind.x + 0.5);
    float p = kind.y;
    vec3 c = tint.rgb;
    float a = tint.a;
    float across = abs(uv.x);
    float r = length(uv);
    float clear = 1.0 - smoothstep(fog.x, fog.y, ahead);
    a *= clear * clear; // squared, as linear light seems to end abruptly

    if (shape == 0)
    {
        a *= 1.0 - smoothstep(1.0 - max(p, 0.001), 1.0, across);
    }
    else if (shape == 1)
    {
        float w = max(0.13, 1.6 * fwidth(uv.x));
        float edge = smoothstep(1.0 - 2.0 * w, 1.0 - 1.2 * w, across) * (1.0 - smoothstep(1.0 - 0.5 * w, 1.0, across));
        float body = (1.0 - smoothstep(1.0 - 1.2 * w, 1.0 - 0.4 * w, across)) * (0.55 + 0.45 * across);
        c *= 1.0 + edge * p;
        a *= max(body * 0.62, edge);
    }
    else if (shape == 2)
    {
        a *= max(0.0, exp(-4.5 * r * r) - 0.0111);
    }
    else if (shape == 3)
    {
        float w = fwidth(r);
        a *= 1.0 - smoothstep(kind.z - w, kind.z + 0.5 * w, abs(r - p));
    }
    else if (shape == 4)
    {
        a *= 1.0 - smoothstep(1.0 - 1.8 * fwidth(r), 1.0, r);
    }
    else if (shape == 5)
    {
        float field = texture(atlas, uv).r;
        float w = max(0.02, 0.75 * fwidth(field));
        float ink = smoothstep(0.5 - w, 0.5 + w, field);
        float edge = 0.5 - 0.36 * p;
        float cover = max(ink, p > 0.0 ? 0.9 * smoothstep(edge - w - 0.06, edge + w, field) : 0.0);
        c *= ink;
        result = vec4(c * a, a * cover * (1.0 - kind.w));
        return;
    }
    else if (shape == 7)
    {
        vec2 q = abs(vec2(uv.x * p, uv.y)) - vec2(p, 1.0) + 0.55;
        float edge = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.55;
        float w = 0.75 * fwidth(edge);
        a *= (1.0 - smoothstep(-w, w, edge)) * smoothstep(-kind.z - w, -kind.z + w, edge);
    }
    else
    {
        float bulge = sqrt(max(0.0, 1.0 - across * across));
        float shineLine = exp(-40.0 * (uv.x + 0.35) * (uv.x + 0.35));
        c = c * (0.30 + 0.85 * bulge + p * (0.5 + bulge)) + vec3(0.35, 0.38, 0.42) * shineLine * (0.35 + 0.2 * p);
        a *= 1.0 - smoothstep(1.0 - min(1.0, 1.6 * fwidth(uv.x)), 1.0, across);
    }

    result = vec4(c * a, a * (1.0 - kind.w));
}
)";

inline constexpr const char* kCompositeFragment = R"(
in vec2 uv;
out vec4 result;
uniform sampler2D source;
void main()
{
    vec3 c = texture(source, uv).rgb;
    float peak = max(c.r, max(c.g, c.b)); // only light that adds up goes past 1; keep its hue
    if (peak > 0.95)
        c *= (0.95 + 0.05 * (1.0 - exp(-(peak - 0.95) / 0.05))) / peak;

    c = mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    result = vec4(c + (grain - 0.5) / 255.0, 1.0);
}
)";

} // namespace toanjam::highway::shaders
