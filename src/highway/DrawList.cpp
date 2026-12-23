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

void FlatPainter::floorRect(float x0, float x1, float z0, float z1, float y, Ink near, Ink far, Fill fill)
{
    vertex({ x0, y, z0 }, -1.0f, -1.0f, near, fill);
    vertex({ x1, y, z0 }, 1.0f, -1.0f, near, fill);
    vertex({ x0, y, z1 }, -1.0f, 1.0f, far, fill);
    vertex({ x1, y, z1 }, 1.0f, 1.0f, far, fill);
    joinLastFour();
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
        const auto ink = from.mixed(to, t).faded(std::sqrt(std::min(1.0f, width / least)));
        stripPoint(p - side * half, p + side * half, t, ink);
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

void FlatPainter::stripPoint(Vec3 left, Vec3 right, float v, Ink ink)
{
    vertex(left, -1.0f, v, ink, stripFill_);
    vertex(right, 1.0f, v, ink, stripFill_);
    if (stripStarted_)
        joinLastFour();
    stripStarted_ = true;
}

void FlatPainter::text(const juce::String& text, Vec3 origin, Vec3 right, Vec3 up, float height, Align align, Ink ink,
                       float outline, float additive)
{
    if (align != Align::left)
        origin = origin - right * (atlas_.width(text) * height * (align == Align::centre ? 0.5f : 1.0f));

    const Fill fill { Shape::glyph, outline, 0.0f, additive };
    for (auto p = text.getCharPointer(); !p.isEmpty();)
    {
        const auto& glyph = atlas_.glyph(p.getAndAdvance());
        if (glyph.width > 0.0f)
        {
            const auto corner = origin + right * (glyph.left * height) + up * (glyph.bottom * height);
            const auto across = right * (glyph.width * height);
            const auto upwards = up * (glyph.height * height);
            vertex(corner, glyph.u0, glyph.v1, ink, fill);
            vertex(corner + across, glyph.u1, glyph.v1, ink, fill);
            vertex(corner + upwards, glyph.u0, glyph.v0, ink, fill);
            vertex(corner + across + upwards, glyph.u1, glyph.v0, ink, fill);
            joinLastFour();
        }
        origin = origin + right * (glyph.advance * height);
    }
}

namespace
{
void addPoint(Outline& o, float x, float y, float nx, float ny)
{
    const auto len = std::max(1.0e-6f, std::sqrt(nx * nx + ny * ny));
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
    addPoint(o, w, -h + c, 1.0f, 0.0f);
    addPoint(o, w, h - c, 1.0f, 0.0f);
    addPoint(o, w - c, h, 0.0f, 1.0f);
    addPoint(o, -w + c, h, 0.0f, 1.0f);
    addPoint(o, -w, h - c, -1.0f, 0.0f);
    addPoint(o, -w, -h + c, -1.0f, 0.0f);
    addPoint(o, -w + c, -h, 0.0f, -1.0f);
    addPoint(o, w - c, -h, 0.0f, -1.0f);
    return o;
}

Outline diamond(float w, float h, float c)
{
    // Two points per side, each facing square to it, leave the tips cut off by c.
    Outline o;
    const auto cx = c * w / h;
    addPoint(o, w - cx, -c, h, -w);
    addPoint(o, w - cx, c, h, w);
    addPoint(o, cx, h - c, h, w);
    addPoint(o, -cx, h - c, -h, w);
    addPoint(o, -w + cx, c, -h, w);
    addPoint(o, -w + cx, -c, -h, -w);
    addPoint(o, -cx, -h + c, -h, -w);
    addPoint(o, cx, -h + c, h, -w);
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

namespace
{
// Appends copies of an outline at different depths and joins them into walls.
class RingBuilder
{
public:
    RingBuilder(Mesh<SolidVertex>& mesh, const Outline& outline, Vec3 centre, const SolidLook& look)
        : mesh_(mesh), outline_(outline), centre_(centre), look_(look), cosine_(std::cos(look.tilt)), sine_(std::sin(look.tilt)),
          first_(static_cast<std::uint32_t>(mesh.vertices.size()))
    {
    }

    // sideways: 1 faces out from the outline, -1 in; ahead: -1 faces the player, 1 away.
    void ring(float inset, float z, float sideways, float ahead)
    {
        for (int i = 0; i < outline_.count; ++i)
        {
            const auto p = tilted({ outline_.x[i] - outline_.nx[i] * inset, outline_.y[i] - outline_.ny[i] * inset, z });
            const auto n = tilted({ outline_.nx[i] * sideways, outline_.ny[i] * sideways, ahead });
            const auto& c = look_.ink;
            mesh_.vertices.push_back({ centre_.x + p.x, centre_.y + p.y, centre_.z + p.z, n.x, n.y, n.z, c.r, c.g, c.b, c.a, look_.glow });
        }
        ++rings_;
    }

    void joinRings()
    {
        const auto count = static_cast<std::uint32_t>(outline_.count);
        for (std::uint32_t band = 0; band + 1 < rings_; ++band)
            for (std::uint32_t i = 0; i < count; ++i)
            {
                const auto a = first_ + band * count + i;
                const auto b = first_ + band * count + (i + 1) % count;
                for (const auto index : { a, b, a + count, b, b + count, a + count })
                    mesh_.indices.push_back(index);
            }
    }

    void closeFront()
    {
        for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(outline_.count); ++i)
            for (const auto index : { first_, first_ + i, first_ + i + 1 })
                mesh_.indices.push_back(index);
    }

private:
    Vec3 tilted(Vec3 v) const { return { v.x, v.y * cosine_ - v.z * sine_, v.z * cosine_ + v.y * sine_ }; }

    Mesh<SolidVertex>& mesh_;
    const Outline& outline_;
    Vec3 centre_;
    const SolidLook& look_;
    float cosine_;
    float sine_;
    std::uint32_t first_;
    std::uint32_t rings_ = 0;
};
} // namespace

void addSolid(Mesh<SolidVertex>& mesh, const Outline& outline, Vec3 centre, float halfDepth, const SolidLook& look)
{
    RingBuilder solid(mesh, outline, centre, look);
    solid.ring(look.bevel, -halfDepth, 0.0f, -1.0f);
    solid.ring(0.0f, -halfDepth + look.bevel, 1.0f, 0.0f);
    solid.ring(0.0f, halfDepth - look.bevel, 1.0f, 0.0f);
    solid.ring(look.bevel, halfDepth, 0.0f, 1.0f);
    solid.joinRings();
    solid.closeFront();
}

void addOpenFrame(Mesh<SolidVertex>& mesh, const Outline& outline, float border, Vec3 centre, float halfDepth,
                  const SolidLook& look)
{
    RingBuilder frame(mesh, outline, centre, look);
    frame.ring(0.0f, halfDepth, 1.0f, 0.0f);
    frame.ring(0.0f, -halfDepth + look.bevel, 1.0f, 0.0f);
    frame.ring(look.bevel, -halfDepth, 0.0f, -1.0f);
    frame.ring(border - look.bevel, -halfDepth, 0.0f, -1.0f);
    frame.ring(border, -halfDepth + look.bevel, -1.0f, 0.0f);
    frame.ring(border, halfDepth, -1.0f, 0.0f);
    frame.joinRings();
}

} // namespace toanjam::highway
