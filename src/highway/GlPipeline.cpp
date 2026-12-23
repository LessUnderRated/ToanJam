#include "highway/GlPipeline.h"

#include <initializer_list>

#include "highway/Shaders.h"

namespace toanjam::highway
{

using namespace juce::gl;

namespace
{
constexpr int kSamples = 4;

GLuint compile(GLenum type, const char* source)
{
    const auto shader = glCreateShader(type);
    const char* parts[] = { shaders::kHeader, source };
    glShaderSource(shader, 2, parts, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok == 0)
    {
        char log[1024] {};
        glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
        juce::Logger::writeToLog("Highway shader: " + juce::String(log));
    }
    return shader;
}

GLuint link(const char* vertex, const char* fragment, std::initializer_list<const char*> attributes)
{
    const auto program = glCreateProgram();
    const GLuint stages[] = { compile(GL_VERTEX_SHADER, vertex), compile(GL_FRAGMENT_SHADER, fragment) };
    for (const auto stage : stages)
        glAttachShader(program, stage);
    GLuint location = 0;
    for (const auto* name : attributes)
        glBindAttribLocation(program, location++, name);
    glBindFragDataLocation(program, 0, "result");
    glLinkProgram(program);
    for (const auto stage : stages)
        glDeleteShader(stage);

    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != 0)
        return program;
    glDeleteProgram(program);
    return 0;
}

// Describes a vertex made only of floats, given how many each attribute takes.
void describeVertex(std::initializer_list<int> sizes)
{
    auto total = 0;
    for (const auto size : sizes)
        total += size;
    GLuint location = 0;
    std::size_t offset = 0;
    for (const auto size : sizes)
    {
        glEnableVertexAttribArray(location);
        glVertexAttribPointer(location++, size, GL_FLOAT, GL_FALSE, total * static_cast<int>(sizeof(float)),
                              reinterpret_cast<const void*>(offset * sizeof(float)));
        offset += static_cast<std::size_t>(size);
    }
}

void linearClamped()
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

template <typename Vertex>
void drawMesh(const Mesh<Vertex>& mesh, GLuint array, GLuint vertices, GLuint indices)
{
    if (mesh.indices.empty())
        return;
    glBindVertexArray(array);
    glBindBuffer(GL_ARRAY_BUFFER, vertices);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(Vertex)), mesh.vertices.data(),
                 GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indices);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)),
                 mesh.indices.data(), GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.indices.size()), GL_UNSIGNED_INT, nullptr);
}
} // namespace

bool GlPipeline::create()
{
    programs_[background] = link(shaders::kScreenVertex, shaders::kBackgroundFragment, {});
    programs_[solid] = link(shaders::kSolidVertex, shaders::kSolidFragment, { "position", "normal", "colour", "glow" });
    programs_[flat] = link(shaders::kFlatVertex, shaders::kFlatFragment, { "position", "texCoord", "colour", "shape" });
    programs_[bloomDown] = link(shaders::kScreenVertex, shaders::kBloomDownFragment, {});
    programs_[bloomUp] = link(shaders::kScreenVertex, shaders::kBloomUpFragment, {});
    programs_[composite] = link(shaders::kScreenVertex, shaders::kCompositeFragment, {});

    glGenBuffers(static_cast<GLsizei>(buffers_.size()), buffers_.data());
    glGenVertexArrays(1, &emptyArray_);
    glGenVertexArrays(1, &flatArray_);
    glBindVertexArray(flatArray_);
    glBindBuffer(GL_ARRAY_BUFFER, buffers_[0]);
    describeVertex({ 3, 2, 4, 4 });
    glGenVertexArrays(1, &solidArray_);
    glBindVertexArray(solidArray_);
    glBindBuffer(GL_ARRAY_BUFFER, buffers_[2]);
    describeVertex({ 3, 3, 4, 1 });
    glBindVertexArray(0);

    glGenTextures(1, &atlas_);
    atlasRevision_ = -1;

    for (const auto program : programs_)
        if (program == 0)
            return false;
    return true;
}

void GlPipeline::destroy()
{
    releaseTargets();
    for (auto& program : programs_)
    {
        glDeleteProgram(program);
        program = 0;
    }
    glDeleteBuffers(static_cast<GLsizei>(buffers_.size()), buffers_.data());
    for (auto* array : { &emptyArray_, &flatArray_, &solidArray_ })
        glDeleteVertexArrays(1, array);
    glDeleteTextures(1, &atlas_);
}

void GlPipeline::releaseTargets()
{
    glDeleteFramebuffers(1, &sceneFramebuffer_);
    glDeleteRenderbuffers(1, &sceneColour_);
    glDeleteRenderbuffers(1, &sceneDepth_);
    const auto release = [](Target& target)
    {
        glDeleteFramebuffers(1, &target.framebuffer);
        glDeleteTextures(1, &target.texture);
        target = {};
    };
    release(resolved_);
    for (auto& level : bloom_)
        release(level);
    sceneFramebuffer_ = sceneColour_ = sceneDepth_ = 0;
}

void GlPipeline::resize(int width, int height)
{
    if (resolved_.width == width && resolved_.height == height)
        return;
    releaseTargets();

    const auto storage = [&](GLuint& buffer, GLenum format, GLenum attachment)
    {
        glGenRenderbuffers(1, &buffer);
        glBindRenderbuffer(GL_RENDERBUFFER, buffer);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, kSamples, format, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, buffer);
    };
    glGenFramebuffers(1, &sceneFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFramebuffer_);
    storage(sceneColour_, GL_RGBA16F, GL_COLOR_ATTACHMENT0);
    storage(sceneDepth_, GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT);

    const auto texture = [](Target& target, int w, int h)
    {
        target.width = juce::jmax(1, w);
        target.height = juce::jmax(1, h);
        glGenTextures(1, &target.texture);
        glBindTexture(GL_TEXTURE_2D, target.texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, target.width, target.height, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        linearClamped();
        glGenFramebuffers(1, &target.framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.texture, 0);
    };
    texture(resolved_, width, height);
    for (std::size_t i = 0; i < bloom_.size(); ++i)
        texture(bloom_[i], width >> (i + 1), height >> (i + 1));
}

void GlPipeline::uploadAtlas(const TextAtlas& atlas)
{
    glBindTexture(GL_TEXTURE_2D, atlas_);
    if (atlasRevision_ == atlas.revision())
        return;
    atlasRevision_ = atlas.revision();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, TextAtlas::kSize, TextAtlas::kSize, 0, GL_RED, GL_UNSIGNED_BYTE,
                 atlas.pixels().data());
    linearClamped();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 3); // smaller levels would mix neighbouring cells
    glGenerateMipmap(GL_TEXTURE_2D);
}

void GlPipeline::use(Pass pass)
{
    current_ = pass;
    glUseProgram(programs_[pass]);
}

int GlPipeline::uniform(const char* name) const
{
    return glGetUniformLocation(programs_[current_], name);
}

void GlPipeline::drawFlat(const Mesh<FlatVertex>& mesh)
{
    drawMesh(mesh, flatArray_, buffers_[0], buffers_[1]);
}

void GlPipeline::drawSolid(const Mesh<SolidVertex>& mesh)
{
    drawMesh(mesh, solidArray_, buffers_[2], buffers_[3]);
}

void GlPipeline::drawScreen()
{
    glBindVertexArray(emptyArray_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GlPipeline::draw(const HighwayScene& scene, const FrameState& frame, float glow)
{
    GLint destination = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &destination);
    resize(frame.width, frame.height);

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFramebuffer_);
    glViewport(0, 0, frame.width, frame.height);
    glEnable(GL_MULTISAMPLE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);

    use(background);
    glUniform1f(uniform("aspect"), static_cast<float>(frame.width) / static_cast<float>(frame.height));
    glUniform1f(uniform("shift"), scene.camera().eye().x);
    const auto& style = scene.style();
    glUniform3f(uniform("sky"), style.sky.r, style.sky.g, style.sky.b);
    glUniform3f(uniform("skyGlow"), style.skyGlow.r, style.skyGlow.g, style.skyGlow.b);
    glUniform1f(uniform("starlight"), style.stars);
    glUniform1f(uniform("time"), static_cast<float>(std::fmod(frame.playheadSec, 1000.0)));
    drawScreen();

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // colours arrive multiplied by their alpha
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    const auto* matrix = scene.camera().matrix().data();
    const auto fogStart = SceneLayout::kLength * 0.5f;
    const auto fogEnd = SceneLayout::kLength * 0.99f;
    glActiveTexture(GL_TEXTURE0);
    uploadAtlas(scene.atlas());

    use(flat);
    glUniform1i(uniform("atlas"), 0);
    glUniformMatrix4fv(uniform("matrix"), 1, GL_FALSE, matrix);
    glUniform2f(uniform("fog"), fogStart, fogEnd);
    glDepthMask(GL_FALSE);
    drawFlat(scene.floor());

    use(solid);
    glUniformMatrix4fv(uniform("matrix"), 1, GL_FALSE, matrix);
    glUniform2f(uniform("fog"), fogStart, fogEnd);
    const auto eye = scene.camera().eye();
    glUniform3f(uniform("eye"), eye.x, eye.y, eye.z);
    glDepthMask(GL_TRUE);
    drawSolid(scene.solids());

    use(flat);
    glDepthMask(GL_FALSE);
    drawFlat(scene.world());

    glDisable(GL_DEPTH_TEST);
    drawFlat(scene.labels());
    const auto aspect = static_cast<float>(frame.width) / static_cast<float>(frame.height);
    const float overlay[] = { 2.0f / aspect, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f,
                              0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
    glUniformMatrix4fv(uniform("matrix"), 1, GL_FALSE, overlay);
    drawFlat(scene.overlay());
    glDisable(GL_BLEND);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneFramebuffer_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved_.framebuffer);
    glBlitFramebuffer(0, 0, frame.width, frame.height, 0, 0, frame.width, frame.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    drawBloom();

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(destination));
    glViewport(0, 0, frame.width, frame.height);
    use(composite);
    glUniform1i(uniform("source"), 0);
    glUniform1i(uniform("bloom"), 1);
    glUniform1f(uniform("bloomAmount"), glow * 0.55f);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloom_[0].texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, resolved_.texture);
    drawScreen();

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

// Shrinks the bright parts step by step, then adds the steps up again from the smallest.
void GlPipeline::drawBloom()
{
    const auto pass = [this](const Target& from, const Target& to)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, to.framebuffer);
        glViewport(0, 0, to.width, to.height);
        glBindTexture(GL_TEXTURE_2D, from.texture);
        glUniform2f(uniform("texel"), 1.0f / static_cast<float>(from.width), 1.0f / static_cast<float>(from.height));
        drawScreen();
    };

    use(bloomDown);
    glUniform1i(uniform("source"), 0);
    for (std::size_t i = 0; i < bloom_.size(); ++i)
    {
        glUniform1f(uniform("threshold"), i == 0 ? 0.9f : 0.0f);
        pass(i == 0 ? resolved_ : bloom_[i - 1], bloom_[i]);
    }

    use(bloomUp);
    glUniform1i(uniform("source"), 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (auto i = bloom_.size() - 1; i > 0; --i)
        pass(bloom_[i], bloom_[i - 1]);
    glDisable(GL_BLEND);
}

} // namespace toanjam::highway
