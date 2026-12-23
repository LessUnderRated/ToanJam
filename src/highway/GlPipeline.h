#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "highway/HighwayScene.h"

namespace toanjam::highway
{

// Puts a built scene on the screen. Knows nothing about songs. All calls need a current
// OpenGL 3.2 core context.
class GlPipeline
{
public:
    bool create(); // false when the shaders do not compile
    void destroy();
    // Draws into the framebuffer that is bound when called.
    void draw(const HighwayScene& scene, const FrameState& frame);

private:
    enum Pass { background, solid, flat, composite, passCount };

    void resize(int width, int height);
    void releaseTargets();
    void uploadAtlas(const TextAtlas& atlas);
    void use(Pass pass);
    int uniform(const char* name) const;
    void drawFlat(const Mesh<FlatVertex>& mesh);
    void drawSolid(const Mesh<SolidVertex>& mesh);
    void drawScreen();

    std::array<std::uint32_t, passCount> programs_ {};
    Pass current_ = background;
    std::uint32_t flatArray_ = 0;
    std::uint32_t solidArray_ = 0;
    std::uint32_t emptyArray_ = 0;
    std::array<std::uint32_t, 4> buffers_ {}; // flat vertices and indices, then solid
    std::uint32_t atlas_ = 0;
    int atlasRevision_ = -1;

    int width_ = 0;
    int height_ = 0;
    std::uint32_t sceneFramebuffer_ = 0; // multisampled
    std::uint32_t sceneColour_ = 0;
    std::uint32_t sceneDepth_ = 0;
    std::uint32_t smoothFramebuffer_ = 0;
    std::uint32_t smoothColour_ = 0;
};

} // namespace toanjam::highway
