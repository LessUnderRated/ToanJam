#pragma once

// GLSL 1.50 for the highway. Everything is drawn in linear light into a floating point
// target; what is brighter than the screen can show spreads as bloom.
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

float hash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x),
               mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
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

void main()
{
    vec2 p = vec2((uv.x - 0.5) * aspect, uv.y - 0.5);
    float depth = length((p - vec2(0.0, 0.62)) * vec2(0.62, 1.0));
    vec3 colour = mix(vec3(0.0052, 0.0118, 0.0285), vec3(0.0008, 0.0010, 0.0024), smoothstep(0.0, 0.95, depth));

    vec2 far = p + vec2(shift * 0.004, 0.0);
    float cloud = noise(far * 2.3 + 11.0) * 0.6 + noise(far * 5.1 + 3.0) * 0.4;
    colour += vec3(0.0055, 0.0035, 0.0125) * smoothstep(0.45, 0.95, cloud) * smoothstep(1.0, 0.1, depth);

    float light = stars(far * 17.0, 0.16) * 0.10 + stars((p + vec2(shift * 0.008, 0.0)) * 9.0 + 50.0, 0.13) * 0.28;
    result = vec4(colour + vec3(0.75, 0.86, 1.0) * light, 1.0);
}
)";

inline constexpr const char* kSolidVertex = R"(
in vec3 position;
in vec3 normal;
in vec4 colour;
in float glow;
out vec3 world;
out vec3 facing;
out vec4 tint;
out float shine;
uniform mat4 matrix;
void main()
{
    gl_Position = matrix * vec4(position, 1.0);
    world = position;
    facing = normal;
    tint = colour;
    shine = glow;
}
)";

inline constexpr const char* kSolidFragment = R"(
in vec3 world;
in vec3 facing;
in vec4 tint;
in float shine;
out vec4 result;
uniform vec3 eye;
uniform vec2 fog;
void main()
{
    vec3 n = normalize(facing);
    vec3 v = normalize(eye - world);
    vec3 l = normalize(vec3(-0.30, 0.90, -0.36));
    float key = max(dot(n, l), 0.0);
    float sky = 0.5 + 0.5 * n.y;
    float gloss = pow(max(dot(n, normalize(l + v)), 0.0), 42.0);
    float rim = pow(1.0 - max(dot(n, v), 0.0), 3.0);
    vec3 c = tint.rgb * (0.10 + 0.78 * key + 0.20 * sky + 0.55 * rim + shine) + vec3(0.30) * gloss;
    float clear = 1.0 - smoothstep(fog.x, fog.y, world.z);
    float a = tint.a * clear * clear;
    result = vec4(c * a, a);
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
    float cover = 1.0;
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
        a *= 1.0 - smoothstep(0.0, kind.z, abs(r - p));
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
        cover = max(ink, p > 0.0 ? 0.9 * smoothstep(edge - w - 0.06, edge + w, field) : 0.0);
        c *= ink;
        result = vec4(c * a, a * cover * (1.0 - kind.w));
        return;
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

inline constexpr const char* kBloomDownFragment = R"(
in vec2 uv;
out vec4 result;
uniform sampler2D source;
uniform vec2 texel;
uniform float threshold; // above zero on the first step only
vec3 take(vec2 offset)
{
    vec3 c = texture(source, uv + offset * texel).rgb;
    float peak = max(c.r, max(c.g, c.b));
    return c * max(0.0, peak - threshold) / max(peak, 0.0001);
}
void main()
{
    vec3 c = take(vec2(0.0)) * 0.25;
    c += (take(vec2(-1.0, -1.0)) + take(vec2(1.0, -1.0)) + take(vec2(-1.0, 1.0)) + take(vec2(1.0, 1.0))) * 0.125;
    c += (take(vec2(-2.0, 0.0)) + take(vec2(2.0, 0.0)) + take(vec2(0.0, -2.0)) + take(vec2(0.0, 2.0))) * 0.0625;
    result = vec4(min(c, vec3(40.0)), 1.0);
}
)";

inline constexpr const char* kBloomUpFragment = R"(
in vec2 uv;
out vec4 result;
uniform sampler2D source;
uniform vec2 texel;
void main()
{
    vec3 c = texture(source, uv).rgb * 0.25;
    for (int i = 0; i < 4; ++i)
    {
        vec2 side = i < 2 ? vec2(float(i * 2 - 1), 0.0) : vec2(0.0, float(i * 2 - 5));
        c += texture(source, uv + side * texel).rgb * 0.125;
        c += texture(source, uv + vec2(side.x - side.y, side.x + side.y) * texel).rgb * 0.0625;
    }
    result = vec4(c, 1.0);
}
)";

inline constexpr const char* kCompositeFragment = R"(
in vec2 uv;
out vec4 result;
uniform sampler2D source;
uniform sampler2D bloom;
uniform float bloomAmount;
void main()
{
    vec3 c = texture(source, uv).rgb + texture(bloom, uv).rgb * bloomAmount;
    vec2 q = uv - 0.5;
    c *= 1.0 - 0.55 * dot(q, q);

    // Roll the brightest values off towards white and keep the hue of the rest.
    float peak = max(max(c.r, max(c.g, c.b)), 0.0001);
    float shown = peak < 0.7 ? peak : 0.7 + 0.3 * (1.0 - exp(-(peak - 0.7) / 0.3));
    c = mix(c * shown / peak, vec3(shown), 0.65 * smoothstep(1.0, 7.0, peak));

    c = mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    result = vec4(c + (grain - 0.5) / 255.0, 1.0);
}
)";

} // namespace toanjam::highway::shaders
