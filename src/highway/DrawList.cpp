#include "highway/DrawList.h"

namespace toanjam::highway
{

void FlatPainter::vertex(Vec3 position, float u, float v, Ink ink, const Fill& fill)
{
    mesh_.vertices.push_back({ position.x, position.y, position.z, u, v, ink.r, ink.g, ink.b, ink.a,
                               static_cast<float>(fill.shape), fill.p, fill.q, fill.additive });
}

// The last four vertices are two cross-sections: left, right, left, right.
void FlatPainter::joinLastFour()
{
    const auto n = static_cast<std::uint32_t>(mesh_.vertices.size());
    for (const auto offset : { 4u, 3u, 2u, 3u, 1u, 2u })
        mesh_.indices.push_back(n - offset);
}

void FlatPainter::quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Ink ink, Fill fill)
{
    vertex(a, -1.0f, -1.0f, ink, fill);
    vertex(b, 1.0f, -1.0f, ink, fill);
    vertex(d, -1.0f, 1.0f, ink, fill);
    vertex(c, 1.0f, 1.0f, ink, fill);
    joinLastFour();
}

void FlatPainter::floorRect(float x0, float x1, float z0, float z1, float y, Ink from, Ink to)
{
    beginStrip({ Shape::line, 0.0f });
    stripPoint({ x0, y, z0 }, { x1, y, z0 }, from);
    stripPoint({ x0, y, z1 }, { x1, y, z1 }, to);
}

void FlatPainter::line(Vec3 a, Vec3 b, float width, Ink from, Ink to, Fill fill)
{
    const auto along = b - a;
    // Lines running into the distance need steps, as the width of a pixel changes along them.
    const auto steps = std::abs(along.z) > 6.0f ? 6 : 1;
    beginStrip(fill);
    for (int i = 0; i <= steps; ++i)
    {
        const auto t = static_cast<float>(i) / static_cast<float>(steps);
        const auto p = a + along * t;
        const auto side = normalised(cross(along, p - camera_.eye()));
        const auto least = camera_.pixelSize(p) * 1.7f;
        const auto half = std::max(width, least) * 0.5f;
        stripPoint(p - side * half, p + side * half, from.mixed(to, t).faded(std::sqrt(std::min(1.0f, width / least))));
    }
}

void FlatPainter::sprite(Vec3 centre, float halfWidth, float halfHeight, Ink ink, Fill fill)
{
    const Vec3 x { halfWidth, 0.0f, 0.0f };
    const auto y = camera_.up() * halfHeight;
    quad(centre - x - y, centre + x - y, centre + x + y, centre - x + y, ink, fill);
}

void FlatPainter::beginStrip(Fill fill)
{
    stripFill_ = fill;
    stripStarted_ = false;
}

void FlatPainter::stripPoint(Vec3 left, Vec3 right, Ink ink)
{
    vertex(left, -1.0f, 0.0f, ink, stripFill_);
    vertex(right, 1.0f, 0.0f, ink, stripFill_);
    if (stripStarted_)
        joinLastFour();
    stripStarted_ = true;
}

void FlatPainter::text(const juce::String& text, Vec3 origin, Vec3 up, float height, Align align, Ink ink, float outline)
{
    if (align != Align::left)
        origin.x -= atlas_.width(text) * height * (align == Align::centre ? 0.5f : 1.0f);

    const Fill fill { Shape::glyph, outline };
    for (auto p = text.getCharPointer(); !p.isEmpty();)
    {
        const auto& glyph = atlas_.glyph(p.getAndAdvance());
        if (glyph.width > 0.0f)
        {
            const auto corner = origin + Vec3 { glyph.left * height, 0.0f, 0.0f } + up * (glyph.bottom * height);
            const Vec3 across { glyph.width * height, 0.0f, 0.0f };
            const auto upwards = up * (glyph.height * height);
            vertex(corner, glyph.u0, glyph.v1, ink, fill);
            vertex(corner + across, glyph.u1, glyph.v1, ink, fill);
            vertex(corner + upwards, glyph.u0, glyph.v0, ink, fill);
            vertex(corner + across + upwards, glyph.u1, glyph.v0, ink, fill);
            joinLastFour();
        }
        origin.x += glyph.advance * height;
    }
}

namespace
{
void addPoint(Outline& o, float x, float y, float nx, float ny)
{
    const auto len = std::sqrt(nx * nx + ny * ny);
    o.x[o.count] = x;
    o.y[o.count] = y;
    o.nx[o.count] = nx / len;
    o.ny[o.count] = ny / len;
    ++o.count;
}
} // namespace

Outline roundedBox(float w, float h, float c)
{
    Outline o;
    for (int corner = 0; corner < 4; ++corner)
        for (int step = 0; step < 3; ++step)
        {
            const auto angle = juce::MathConstants<float>::halfPi * (static_cast<float>(corner) + 0.5f * static_cast<float>(step));
            const auto x = std::cos(angle);
            const auto y = std::sin(angle);
            addPoint(o, (corner == 0 || corner == 3 ? w - c : c - w) + c * x, (corner < 2 ? h - c : c - h) + c * y, x, y);
        }
    return o;
}

Outline pointedBar(float w, float h, float point)
{
    Outline o;
    addPoint(o, w, 0.0f, 1.0f, 0.0f);
    addPoint(o, w - point, h, 0.15f, 1.0f);
    addPoint(o, -w + point, h, -0.15f, 1.0f);
    addPoint(o, -w, 0.0f, -1.0f, 0.0f);
    addPoint(o, -w + point, -h, -0.15f, -1.0f);
    addPoint(o, w - point, -h, 0.15f, -1.0f);
    return o;
}

void addSolid(Mesh<SolidVertex>& mesh, const Outline& o, Vec3 centre, float halfDepth, float bevel, float tilt, Ink ink)
{
    constexpr float kBottomLight = 0.68f;
    const auto top = *std::max_element(o.y, o.y + o.count);
    const auto cosine = std::cos(tilt);
    const auto sine = std::sin(tilt);
    const auto tilted = [=](Vec3 v) { return Vec3 { v.x, v.y * cosine - v.z * sine, v.z * cosine + v.y * sine }; };
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto count = static_cast<std::uint32_t>(o.count);

    // Four copies of the outline from front to back. The outer two are smaller by the bevel and
    // face along the depth, the inner two face sideways, so light runs around the edges.
    const auto ring = [&](float inset, float z, float sideways, float ahead)
    {
        for (int i = 0; i < o.count; ++i)
        {
            const auto p = centre + tilted({ o.x[i] - o.nx[i] * inset, o.y[i] - o.ny[i] * inset, z });
            const auto n = tilted({ o.nx[i] * sideways, o.ny[i] * sideways, ahead });
            const auto shade = ink.lit(lerp(kBottomLight, 1.0f, 0.5f + 0.5f * o.y[i] / top));
            mesh.vertices.push_back({ p.x, p.y, p.z, n.x, n.y, n.z, shade.r, shade.g, shade.b, shade.a });
        }
    };
    ring(bevel, -halfDepth, 0.0f, -1.0f);
    ring(0.0f, -halfDepth + bevel, 1.0f, 0.0f);
    ring(0.0f, halfDepth - bevel, 1.0f, 0.0f);
    ring(bevel, halfDepth, 0.0f, 1.0f);

    for (std::uint32_t band = 0; band < 3; ++band)
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto a = first + band * count + i;
            const auto b = first + band * count + (i + 1) % count;
            for (const auto index : { a, b, a + count, b, b + count, a + count })
                mesh.indices.push_back(index);
        }
    for (std::uint32_t i = 1; i + 1 < count; ++i) // the front; the back is never seen
        for (const auto index : { first, first + i, first + i + 1 })
            mesh.indices.push_back(index);
}

} // namespace toanjam::highway
