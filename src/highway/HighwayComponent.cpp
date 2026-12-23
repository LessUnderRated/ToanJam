#include "highway/HighwayComponent.h"

#include <cmath>
#include <stdexcept>

namespace toanjam
{

namespace
{
constexpr const char* kVertexShader = R"(
attribute vec3 position;
attribute vec2 texCoord;
uniform mat4 mvp;
varying vec2 vUv;
varying float vWorldZ;
void main()
{
    gl_Position = mvp * vec4(position, 1.0);
    vUv = texCoord;
    vWorldZ = position.z;
}
)";

constexpr const char* kFragmentShader = R"(
uniform vec4 colour;
uniform sampler2D glyphTex;
uniform float useTex;
uniform float roundness;
uniform float glowSpread;
uniform float glowOrigin;
uniform float glowFull;
uniform float glowSoft;
uniform float useFog;
uniform float fogStart;
uniform float fogEnd;
varying vec2 vUv;
varying float vWorldZ;
void main()
{
    float fade = 1.0;
    if (useFog > 0.5)
    {
        fade = 1.0 - smoothstep(fogStart, fogEnd, vWorldZ);
        if (fade < 0.02)
            discard;
    }

    if (useTex > 0.5)
    {
        vec4 t = texture2D(glyphTex, vUv);
        float cover = max(t.a, t.r);
        if (cover < 0.08)
            discard;
        gl_FragColor = vec4(colour.rgb, colour.a * cover * fade);
    }
    else if (roundness > 0.001)
    {
        vec2 p = abs(vUv * 2.0 - 1.0);
        float r = clamp(roundness, 0.02, 0.95);
        vec2 q = p - (vec2(1.0) - vec2(r));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
        float aa = 1.0 - smoothstep(-0.035, 0.004, d);
        if (aa < 0.02)
            discard;
        float rim = smoothstep(-0.22, 0.0, d);
        vec3 rgb = mix(colour.rgb, min(colour.rgb * 1.28 + vec3(0.07), vec3(1.0)), rim * 0.65);
        gl_FragColor = vec4(rgb, colour.a * aa * fade);
    }
    else if (glowSpread > 0.001)
    {
        float across = abs(vUv.y * 2.0 - 1.0);
        float stringMask = 1.0 - smoothstep(0.22, 1.0, across);
        float dist;
        float radius;
        float soft;
        if (glowFull > 0.5)
        {
            dist = abs(vUv.x - clamp(glowOrigin, 0.0, 1.0));
            float maxDist = max(max(glowOrigin, 1.0 - glowOrigin), 0.08);
            radius = clamp(glowSpread, 0.0, 1.0) * (maxDist + 0.12);
            soft = mix(0.035, 0.16, clamp(glowSpread, 0.0, 1.0));
        }
        else
        {
            dist = abs(vUv.x * 2.0 - 1.0);
            radius = clamp(glowSpread, 0.0, 1.0);
            soft = glowSoft > 0.001 ? glowSoft : mix(0.22, 0.42, radius);
        }
        float edge = 1.0 - smoothstep(max(0.0, radius - soft), radius + 0.05, dist);
        float a = stringMask * edge;
        if (a < 0.010)
            discard;
        vec3 rgb = mix(colour.rgb, min(colour.rgb * 1.78 + vec3(0.20), vec3(1.0)), edge * 0.55);
        gl_FragColor = vec4(rgb, colour.a * a * fade);
    }
    else
    {
        gl_FragColor = vec4(colour.rgb, colour.a * fade);
    }
}
)";

std::uint64_t noteKey(int stringIndex, int fret, double timeSec)
{
    const auto timeBits = static_cast<std::uint64_t>(timeSec * 1000.0);
    return (timeBits << 16) | (static_cast<std::uint64_t>(stringIndex) << 8)
         | static_cast<std::uint64_t>(fret & 0xff);
}

juce::Matrix3D<float> makeLookAt(juce::Vector3D<float> eye,
                                 juce::Vector3D<float> target,
                                 juce::Vector3D<float> up)
{
    const auto zaxis = (eye - target).normalised();
    auto xaxis = (up ^ zaxis).normalised();
    const auto yaxis = zaxis ^ xaxis;
    xaxis = { -xaxis.x, -xaxis.y, -xaxis.z };

    return {
        xaxis.x, xaxis.y, xaxis.z, 0.0f,
        yaxis.x, yaxis.y, yaxis.z, 0.0f,
        zaxis.x, zaxis.y, zaxis.z, 0.0f,
        -(xaxis * eye), -(yaxis * eye), -(zaxis * eye), 1.0f
    };
}

juce::Matrix3D<float> makePerspective(float fovYRadians, float aspect, float nearZ, float farZ)
{
    const auto top = nearZ * std::tan(fovYRadians * 0.5f);
    const auto right = top * aspect;
    return juce::Matrix3D<float>::fromFrustum(-right, right, -top, top, nearZ, farZ);
}

int inlayDotCount(int fret)
{
    switch (fret)
    {
        case 3:
        case 5:
        case 7:
        case 9:
        case 15:
        case 17:
        case 19:
        case 21:
            return 1;
        case 12:
            return 2;
        default:
            return 0;
    }
}

float scaleFromNut(int fret)
{
    const auto n = static_cast<float>(juce::jmax(0, fret));
    return 1.0f - std::pow(2.0f, -n / 12.0f);
}

const juce::Vector3D<float> kCameraEye { 0.0f, 1.38f, -3.55f };
const juce::Vector3D<float> kCameraTarget { 0.0f, -0.22f, 5.2f };

constexpr const char kGlyphChars[] = "0123456789HPTSBXVA";
constexpr int kGlyphCount = 18;
constexpr float kGlyphCell = 128.0f;

constexpr float kStringGauge[] = { 1.00f, 0.78f, 0.57f, 0.37f, 0.28f, 0.22f };

int glyphIndexForChar(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    for (int i = 10; i < kGlyphCount; ++i)
        if (kGlyphChars[i] == c)
            return i;
    return -1;
}

float saturate01(float x)
{
    return juce::jlimit(0.0f, 1.0f, x);
}

float smoother01(float edge0, float edge1, float x)
{
    const auto t = saturate01((x - edge0) / juce::jmax(1.0e-4f, edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

float stringLitSpread(double startDelta, double endDelta, double)
{
    constexpr float kAttack = 0.10f;
    constexpr float kRelease = 0.28f;

    const auto start = static_cast<float>(startDelta);
    const auto end = static_cast<float>(endDelta);
    if (start > 0.01f || end < -kRelease)
        return 0.0f;

    const auto opened = smoother01(0.0f, 1.0f, saturate01(-start / kAttack));
    if (end > 0.0f)
        return opened;

    return opened * (1.0f - saturate01(-end / kRelease));
}
} // namespace

HighwayComponent::HighwayComponent(TransportEngine& transport)
    : transport_(transport)
{
    juce::OpenGLPixelFormat pixelFormat;
    pixelFormat.multisamplingLevel = 8;
    pixelFormat.depthBufferBits = 24;
    openGLContext_.setPixelFormat(pixelFormat);
    openGLContext_.setMultisamplingEnabled(true);
    openGLContext_.setRenderer(this);
    openGLContext_.setContinuousRepainting(true);
    openGLContext_.attachTo(*this);
    setOpaque(true);
    startTimerHz(60);
}

void HighwayComponent::setSong(std::shared_ptr<const Song> song)
{
    const juce::ScopedLock sl(renderLock_);
    song_ = std::move(song);
    noteGlow_.clear();
}

void HighwayComponent::setActiveTrackIndex(std::size_t index)
{
    const juce::ScopedLock sl(renderLock_);
    activeTrackIndex_ = index;
}

void HighwayComponent::setGhostNotesVisible(bool visible)
{
    ghostNotesVisible_.store(visible);
}

void HighwayComponent::setGridOpacity(float opacity)
{
    gridOpacity_.store(juce::jlimit(0.0f, 1.0f, opacity));
}

void HighwayComponent::setStringOpacity(float opacity)
{
    stringOpacity_.store(juce::jlimit(0.0f, 1.0f, opacity));
}

void HighwayComponent::setNumberOpacity(float opacity)
{
    numberOpacity_.store(juce::jlimit(0.0f, 1.0f, opacity));
}

void HighwayComponent::paint(juce::Graphics& g)
{
    if (!openGLContext_.isAttached())
        g.fillAll(juce::Colours::black);
}

void HighwayComponent::resized()
{
}

void HighwayComponent::newOpenGLContextCreated()
{
    rebuildShader();
    buildDigitAtlas();
}

void HighwayComponent::openGLContextClosing()
{
    digitTexture_.reset();
    shader_.reset();
    positionAttribute_.reset();
    texCoordAttribute_.reset();
    colourUniform_.reset();
    mvpUniform_.reset();
    useTexUniform_.reset();
    glyphTexUniform_.reset();
    roundnessUniform_.reset();
    glowSpreadUniform_.reset();
    glowOriginUniform_.reset();
    glowFullUniform_.reset();
    glowSoftUniform_.reset();
    useFogUniform_.reset();
    fogStartUniform_.reset();
    fogEndUniform_.reset();
}

void HighwayComponent::rebuildShader()
{
    shader_ = std::make_unique<juce::OpenGLShaderProgram>(openGLContext_);

    if (!shader_->addVertexShader(kVertexShader) || !shader_->addFragmentShader(kFragmentShader)
        || !shader_->link())
    {
        shader_.reset();
        return;
    }

    positionAttribute_ = std::make_unique<juce::OpenGLShaderProgram::Attribute>(*shader_, "position");
    texCoordAttribute_ = std::make_unique<juce::OpenGLShaderProgram::Attribute>(*shader_, "texCoord");
    colourUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "colour");
    mvpUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "mvp");
    useTexUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "useTex");
    glyphTexUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "glyphTex");
    roundnessUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "roundness");
    glowSpreadUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "glowSpread");
    glowOriginUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "glowOrigin");
    glowFullUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "glowFull");
    glowSoftUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "glowSoft");
    useFogUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "useFog");
    fogStartUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "fogStart");
    fogEndUniform_ = std::make_unique<juce::OpenGLShaderProgram::Uniform>(*shader_, "fogEnd");
}

void HighwayComponent::buildDigitAtlas()
{
    using namespace juce::gl;

    constexpr int kCell = 128;
    digitAtlasWidth_ = kCell * kGlyphCount;
    digitAtlasHeight_ = kCell;

    juce::Image atlas(juce::Image::ARGB, digitAtlasWidth_, digitAtlasHeight_, true);
    {
        juce::Graphics g(atlas);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(),
                                               static_cast<float>(kCell) * 0.82f,
                                               juce::Font::bold)));
        g.setColour(juce::Colours::white);
        for (int i = 0; i < kGlyphCount; ++i)
            g.drawText(juce::String::charToString(static_cast<juce::juce_wchar>(kGlyphChars[i])),
                       juce::Rectangle<int>(i * kCell, 0, kCell, kCell),
                       juce::Justification::centred, false);
    }

    {
        juce::Image::BitmapData pixels(atlas, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < pixels.height; ++y)
        {
            for (int x = 0; x < pixels.width; ++x)
            {
                const auto c = pixels.getPixelColour(x, y);
                const auto cover = c.getAlpha() < 255
                    ? c.getAlpha()
                    : static_cast<juce::uint8>(juce::jmax(c.getRed(), c.getGreen(), c.getBlue()));
                pixels.setPixelColour(x, y, juce::Colour::fromRGBA(cover, cover, cover, cover));
            }
        }
    }

    digitTexture_ = std::make_unique<juce::OpenGLTexture>();
    digitTexture_->loadImage(atlas);
    digitTexture_->bind();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    digitTexture_->unbind();

    const auto texW = static_cast<float>(juce::jmax(1, digitTexture_->getWidth()));
    {
        juce::Image::BitmapData pixels(atlas, juce::Image::BitmapData::readOnly);
        for (int i = 0; i < kGlyphCount; ++i)
        {
            int x0 = kCell;
            int x1 = 0;
            for (int y = 0; y < kCell; ++y)
            {
                for (int x = 0; x < kCell; ++x)
                {
                    if (pixels.getPixelColour(i * kCell + x, y).getAlpha() < 12)
                        continue;
                    x0 = juce::jmin(x0, x);
                    x1 = juce::jmax(x1, x + 1);
                }
            }

            if (x1 <= x0)
            {
                x0 = static_cast<int>(kCell * 0.28f);
                x1 = static_cast<int>(kCell * 0.72f);
            }

            x0 = juce::jmax(0, x0 - 2);
            x1 = juce::jmin(kCell, x1 + 2);
            glyphU0_[i] = (static_cast<float>(i * kCell + x0) + 0.5f) / texW;
            glyphU1_[i] = (static_cast<float>(i * kCell + x1) - 0.5f) / texW;
            glyphInkWidth_[i] = static_cast<float>(x1 - x0) / static_cast<float>(kCell);
        }
    }
}

void HighwayComponent::timerCallback()
{
    transport_.advanceFrame();
}

void HighwayComponent::updateCamera(float aspect)
{
    const auto projection = makePerspective(0.50f, juce::jmax(0.2f, aspect), 0.35f, 80.0f);
    const auto view = makeLookAt(kCameraEye, kCameraTarget, { 0.0f, 1.0f, 0.0f });
    mvp_ = projection * view;
}

juce::Colour HighwayComponent::stringColour(int stringIndex) const
{
    static const juce::Colour colours[] = {
        juce::Colour(0xffe74c3c),
        juce::Colour(0xfff1c40f),
        juce::Colour(0xff3498db),
        juce::Colour(0xffe67e22),
        juce::Colour(0xff2ecc71),
        juce::Colour(0xff9b59b6),
    };

    return colours[juce::jlimit(0, 5, stringIndex)];
}

juce::Colour HighwayComponent::gridColour(float localAlpha) const
{
    return juce::Colour(0xff1f5860).withAlpha(juce::jlimit(0.0f, 1.0f, localAlpha * gridOpacity_.load()));
}

juce::Colour HighwayComponent::stringLineColour(int stringIndex, float localAlpha) const
{
    return stringColour(stringIndex).withAlpha(juce::jlimit(0.0f, 1.0f, localAlpha * stringOpacity_.load()));
}

float HighwayComponent::fretWireX(int fret) const
{
    const auto t = scaleFromNut(fret) / scaleFromNut(kMaxFret);
    const auto nut = kBoardLeft + kOpenLane;
    const auto last = kBoardRight - 0.08f;
    return juce::jmap(t, nut, last);
}

float HighwayComponent::noteFretX(int fret) const
{
    const auto f = juce::jlimit(0, kMaxFret, fret);
    if (f <= 0)
        return 0.5f * (kBoardLeft + 0.06f + fretWireX(0));

    return 0.5f * (fretWireX(f - 1) + fretWireX(f));
}

float HighwayComponent::fretPositionX(float fret) const
{
    if (!std::isfinite(fret))
        return noteFretX(0);

    const auto f = juce::jlimit(0.0f, static_cast<float>(kMaxFret), fret);
    const auto a = juce::jlimit(0, kMaxFret, static_cast<int>(std::floor(static_cast<double>(f))));
    const auto b = juce::jmin(kMaxFret, a + 1);
    return juce::jmap(f - static_cast<float>(a), noteFretX(a), noteFretX(b));
}

float HighwayComponent::fretCellWidth(int fret) const
{
    const auto f = juce::jlimit(0, kMaxFret, fret);
    if (f <= 0)
        return std::abs(fretWireX(0) - (kBoardLeft + 0.06f));

    return std::abs(fretWireX(f) - fretWireX(f - 1));
}

float HighwayComponent::stringToY(int stringIndex) const
{
    return juce::jmap(static_cast<float>(juce::jlimit(0, 5, stringIndex)), 0.0f, 5.0f, 0.34f, -0.34f);
}

float HighwayComponent::timeToZ(double deltaSec) const
{
    return kHitZ + static_cast<float>(deltaSec / kLookAheadSec) * (kFarZ - kHitZ);
}

const Note* HighwayComponent::lastBoxedNoteBefore(const Note& note, bool ghost, bool sameStringOnly) const
{
    const Track* track = song_ != nullptr ? song_->trackAt(activeTrackIndex_) : nullptr;
    if (ghost && song_ != nullptr)
    {
        if (const auto partner = song_->ghostPartnerIndex(activeTrackIndex_))
            track = song_->trackAt(*partner);
    }

    const Note* boxed = nullptr;
    if (track == nullptr)
        return nullptr;

    for (const auto& candidate : track->notes)
    {
        if (candidate.fret <= 0)
            continue;
        if (sameStringOnly && candidate.stringIndex != note.stringIndex)
            continue;
        if (candidate.timeSec >= note.timeSec - 1.0e-4)
            continue;
        if (boxed == nullptr || candidate.timeSec > boxed->timeSec)
            boxed = &candidate;
    }

    return boxed;
}

float HighwayComponent::openNoteFollowX(const Note& note, bool ghost) const
{
    const auto* boxed = lastBoxedNoteBefore(note, ghost, true);
    if (boxed == nullptr)
        boxed = lastBoxedNoteBefore(note, ghost, false);
    if (boxed == nullptr)
        return noteFretX(5);

    if (hasTechnique(boxed->techniques, Technique::slide) && boxed->slideTo >= 0)
        return fretPositionX(static_cast<float>(boxed->slideTo));

    return noteFretX(boxed->fret);
}

int HighwayComponent::openNoteFollowFret(const Note& note, bool ghost) const
{
    const auto* boxed = lastBoxedNoteBefore(note, ghost, true);
    if (boxed == nullptr)
        boxed = lastBoxedNoteBefore(note, ghost, false);
    if (boxed == nullptr)
        return 5;
    if (hasTechnique(boxed->techniques, Technique::slide) && boxed->slideTo >= 0)
        return juce::jmax(1, boxed->slideTo);
    return juce::jmax(1, boxed->fret);
}

void HighwayComponent::drawTris(const std::vector<float>& packed, juce::Colour colour, int mode)
{
    using namespace juce::gl;

    if (shader_ == nullptr || positionAttribute_ == nullptr || packed.size() < 9)
        return;

    if (useTexUniform_ != nullptr)
        useTexUniform_->set(0.0f);
    if (roundnessUniform_ != nullptr)
        roundnessUniform_->set(0.0f);
    if (glowSpreadUniform_ != nullptr)
        glowSpreadUniform_->set(0.0f);

    glVertexAttribPointer(positionAttribute_->attributeID, 3, GL_FLOAT, GL_FALSE, 0, packed.data());
    glEnableVertexAttribArray(positionAttribute_->attributeID);
    if (texCoordAttribute_ != nullptr)
    {
        glDisableVertexAttribArray(texCoordAttribute_->attributeID);
        glVertexAttrib2f(texCoordAttribute_->attributeID, 0.0f, 0.0f);
    }
    colourUniform_->set(colour.getFloatRed(), colour.getFloatGreen(), colour.getFloatBlue(), colour.getFloatAlpha());
    glDrawArrays(mode, 0, static_cast<GLsizei>(packed.size() / 3));
    glDisableVertexAttribArray(positionAttribute_->attributeID);
}

void HighwayComponent::drawQuad3(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, juce::Colour colour)
{
    std::vector<float> packed {
        a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z,
        a.x, a.y, a.z, c.x, c.y, c.z, d.x, d.y, d.z
    };
    drawTris(packed, colour, juce::gl::GL_TRIANGLES);
}

void HighwayComponent::drawUvQuad3(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                                   juce::Colour colour, float roundness)
{
    using namespace juce::gl;

    if (shader_ == nullptr || positionAttribute_ == nullptr || texCoordAttribute_ == nullptr
        || static_cast<GLint>(texCoordAttribute_->attributeID) < 0)
        return;

    const float packed[] = {
        a.x, a.y, a.z,  b.x, b.y, b.z,  c.x, c.y, c.z,
        a.x, a.y, a.z,  c.x, c.y, c.z,  d.x, d.y, d.z
    };
    const float uvs[] = {
        0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,
        0.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f
    };

    if (useTexUniform_ != nullptr)
        useTexUniform_->set(0.0f);
    if (roundnessUniform_ != nullptr)
        roundnessUniform_->set(roundness);

    glVertexAttribPointer(positionAttribute_->attributeID, 3, GL_FLOAT, GL_FALSE, 0, packed);
    glEnableVertexAttribArray(positionAttribute_->attributeID);
    glVertexAttribPointer(texCoordAttribute_->attributeID, 2, GL_FLOAT, GL_FALSE, 0, uvs);
    glEnableVertexAttribArray(texCoordAttribute_->attributeID);
    colourUniform_->set(colour.getFloatRed(), colour.getFloatGreen(), colour.getFloatBlue(), colour.getFloatAlpha());
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(positionAttribute_->attributeID);
    glDisableVertexAttribArray(texCoordAttribute_->attributeID);
    if (roundnessUniform_ != nullptr)
        roundnessUniform_->set(0.0f);
}

void HighwayComponent::drawBox(const Vec3& centre, const Vec3& half, juce::Colour colour)
{
    const auto x0 = centre.x - half.x;
    const auto x1 = centre.x + half.x;
    const auto y0 = centre.y - half.y;
    const auto y1 = centre.y + half.y;
    const auto z0 = centre.z - half.z;
    const auto z1 = centre.z + half.z;

    const Vec3 lbf { x0, y0, z0 }, rbf { x1, y0, z0 }, rtf { x1, y1, z0 }, ltf { x0, y1, z0 };
    const Vec3 lbb { x0, y0, z1 }, rbb { x1, y0, z1 }, rtb { x1, y1, z1 }, ltb { x0, y1, z1 };

    drawQuad3(ltf, rtf, rtb, ltb, colour.brighter(0.28f)); // top
    drawQuad3(lbf, rbf, rtf, ltf, colour);                 // front (toward camera)
    drawQuad3(rbf, rbb, rtb, rtf, colour.darker(0.22f));   // right
    drawQuad3(lbb, lbf, ltf, ltb, colour.darker(0.28f));   // left
    drawQuad3(rbb, lbb, ltb, rtb, colour.darker(0.45f));   // back
}

void HighwayComponent::drawRoundedPlate(const Vec3& centre, const Vec3& half, juce::Colour colour, float roundness)
{
    const auto x0 = centre.x - half.x;
    const auto x1 = centre.x + half.x;
    const auto y0 = centre.y - half.y;
    const auto y1 = centre.y + half.y;
    const auto z0 = centre.z - half.z;
    const auto z1 = centre.z + half.z;
    const auto r = juce::jlimit(0.18f, 0.92f, roundness);

    drawUvQuad3({ x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 },
                colour.brighter(0.18f), r);
    if (half.y > 0.014f)
        drawUvQuad3({ x0, y0, z0 }, { x1, y0, z0 }, { x1, y1, z0 }, { x0, y1, z0 },
                    colour, r);
}

void HighwayComponent::drawLine3(const Vec3& a, const Vec3& b, float radius, juce::Colour colour)
{
    const auto dir = b - a;
    const auto len = dir.length();
    if (len < 1.0e-4f)
        return;

    const auto n = dir / len;
    Vec3 side { 0.0f, 1.0f, 0.0f };
    if (std::abs(n * side) > 0.9f)
        side = { 1.0f, 0.0f, 0.0f };
    const auto u = (n ^ side).normalised() * radius;
    const auto v = (n ^ u.normalised()).normalised() * radius;

    drawQuad3(a + u, b + u, b - u, a - u, colour);
    drawQuad3(a + v, b + v, b - v, a - v, colour);
}

void HighwayComponent::drawDiscXY(const Vec3& centre, float radius, juce::Colour colour)
{
    constexpr int kSegments = 24;
    std::vector<float> packed;
    packed.reserve(static_cast<std::size_t>(kSegments) * 9);

    for (int i = 0; i < kSegments; ++i)
    {
        const auto a0 = juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(kSegments);
        const auto a1 = juce::MathConstants<float>::twoPi * static_cast<float>(i + 1) / static_cast<float>(kSegments);
        packed.insert(packed.end(), {
            centre.x, centre.y, centre.z,
            centre.x + std::cos(a0) * radius, centre.y + std::sin(a0) * radius, centre.z,
            centre.x + std::cos(a1) * radius, centre.y + std::sin(a1) * radius, centre.z
        });
    }

    drawTris(packed, colour, juce::gl::GL_TRIANGLES);
}

void HighwayComponent::drawDiscXZ(const Vec3& centre, float radius, juce::Colour colour)
{
    constexpr int kSegments = 22;
    std::vector<float> packed;
    packed.reserve(static_cast<std::size_t>(kSegments) * 9);

    for (int i = 0; i < kSegments; ++i)
    {
        const auto a0 = juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(kSegments);
        const auto a1 = juce::MathConstants<float>::twoPi * static_cast<float>(i + 1) / static_cast<float>(kSegments);
        packed.insert(packed.end(), {
            centre.x, centre.y, centre.z,
            centre.x + std::cos(a0) * radius, centre.y, centre.z + std::sin(a0) * radius,
            centre.x + std::cos(a1) * radius, centre.y, centre.z + std::sin(a1) * radius
        });
    }

    drawTris(packed, colour, juce::gl::GL_TRIANGLES);
}

void HighwayComponent::drawStringFretDots()
{
    const auto pearl = juce::Colour(0xffd9eef2);
    const auto pearlCore = juce::Colours::white.withAlpha(0.78f);
    const auto z = kHitZ + 0.028f;

    for (int fret = 1; fret <= kMaxFret; ++fret)
    {
        const auto dots = inlayDotCount(fret);
        if (dots == 0)
            continue;

        const auto x = noteFretX(fret);
        float yPositions[2] {};
        if (dots == 1)
        {
            yPositions[0] = 0.5f * (stringToY(2) + stringToY(3));
        }
        else
        {
            yPositions[0] = 0.5f * (stringToY(1) + stringToY(2));
            yPositions[1] = 0.5f * (stringToY(3) + stringToY(4));
        }

        for (int d = 0; d < dots; ++d)
        {
            const auto y = yPositions[d];
            constexpr float kDotR = 0.022f;
            drawDiscXY({ x, y, z }, kDotR, pearl.withAlpha(0.92f));
            drawDiscXY({ x, y, z - 0.006f }, kDotR * 0.42f, pearlCore);
        }
    }
}

void HighwayComponent::drawHighwayFretDots()
{
    const auto colour = juce::Colours::white.withAlpha(0.28f * gridOpacity_.load());
    const auto y = kBoardY + 0.008f;
    const auto z = kHitZ + (kFarZ - kHitZ) * 0.19f;
    constexpr float kRadius = 0.055f;
    constexpr float kPairOffset = 0.16f;

    for (int fret = 1; fret <= kMaxFret; ++fret)
    {
        const auto dots = inlayDotCount(fret);
        if (dots == 0)
            continue;

        const auto xMid = noteFretX(fret);
        float zPos[2] { z, z };
        if (dots == 2)
        {
            zPos[0] = z - kPairOffset;
            zPos[1] = z + kPairOffset;
        }

        for (int d = 0; d < dots; ++d)
            drawDiscXZ({ xMid, y, zPos[d] }, kRadius, colour);
    }
}

void HighwayComponent::drawHitFretWires()
{
    const auto yTop = stringToY(0) + 0.045f;
    const auto yBot = stringToY(5) - 0.045f;
    const auto z = kHitZ + 0.032f;

    for (int fret = 0; fret <= kMaxFret; ++fret)
    {
        const auto x = fretWireX(fret);
        const auto inlay = fret == 0 || inlayDotCount(fret) > 0;
        drawLine3({ x, yTop, z }, { x, yBot, z }, fret == 0 ? 0.010f : (inlay ? 0.0065f : 0.0038f),
                  fret == 0 ? juce::Colours::white.withAlpha(0.78f * gridOpacity_.load())
                            : gridColour(inlay ? 0.52f : 0.28f));
    }
}

void HighwayComponent::drawAtlasGlyph(int index, const Vec3& origin, const Vec3& axisU, const Vec3& axisV,
                                      juce::Colour colour)
{
    using namespace juce::gl;

    if (shader_ == nullptr || positionAttribute_ == nullptr || texCoordAttribute_ == nullptr
        || digitTexture_ == nullptr || digitTexture_->getTextureID() == 0
        || static_cast<GLint>(texCoordAttribute_->attributeID) < 0)
        return;

    const auto d = juce::jlimit(0, kGlyphCount - 1, index);
    const auto texH = static_cast<float>(juce::jmax(1, digitTexture_->getHeight()));
    const auto imageH = static_cast<float>(juce::jmax(1, digitAtlasHeight_));
    const auto u0 = glyphU0_[d];
    const auto u1 = glyphU1_[d];
    const auto vTop = 1.0f - 2.0f / texH;
    const auto vBot = 1.0f - imageH / texH + 2.0f / texH;

    const auto lift = Vec3 { 0.0f, 0.006f, 0.008f };
    const auto p00 = origin + lift;
    const auto p10 = origin + axisU + lift;
    const auto p01 = origin + axisV + lift;
    const auto p11 = origin + axisU + axisV + lift;

    const float packed[] = {
        p00.x, p00.y, p00.z,  p10.x, p10.y, p10.z,  p11.x, p11.y, p11.z,
        p00.x, p00.y, p00.z,  p11.x, p11.y, p11.z,  p01.x, p01.y, p01.z
    };
    const float uvs[] = {
        u0, vBot,  u1, vBot,  u1, vTop,
        u0, vBot,  u1, vTop,  u0, vTop
    };

    if (useTexUniform_ != nullptr)
        useTexUniform_->set(1.0f);
    if (roundnessUniform_ != nullptr)
        roundnessUniform_->set(0.0f);
    if (glyphTexUniform_ != nullptr)
        glyphTexUniform_->set(0);
    glActiveTexture(GL_TEXTURE0);
    digitTexture_->bind();

    glVertexAttribPointer(positionAttribute_->attributeID, 3, GL_FLOAT, GL_FALSE, 0, packed);
    glEnableVertexAttribArray(positionAttribute_->attributeID);
    glVertexAttribPointer(texCoordAttribute_->attributeID, 2, GL_FLOAT, GL_FALSE, 0, uvs);
    glEnableVertexAttribArray(texCoordAttribute_->attributeID);
    colourUniform_->set(colour.getFloatRed(), colour.getFloatGreen(), colour.getFloatBlue(), colour.getFloatAlpha());
    glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEnable(GL_DEPTH_TEST);
    glDisableVertexAttribArray(positionAttribute_->attributeID);
    glDisableVertexAttribArray(texCoordAttribute_->attributeID);
    digitTexture_->unbind();
    if (useTexUniform_ != nullptr)
        useTexUniform_->set(0.0f);
}

void HighwayComponent::drawDigit(int digit, const Vec3& origin, const Vec3& axisU, const Vec3& axisV,
                                 juce::Colour colour)
{
    drawAtlasGlyph(digit, origin, axisU, axisV, colour);
}

void HighwayComponent::drawTechniqueLetter(char letter, const Vec3& centre, const Vec3& half, juce::Colour colour)
{
    const auto index = glyphIndexForChar(letter);
    if (index < 0)
        return;

    const auto w = 0.072f;
    const auto h = 0.078f;
    const Vec3 origin { centre.x - w * 0.5f, centre.y + half.y + 0.012f, centre.z - h * 0.35f };
    drawAtlasGlyph(index, origin, { w, 0.0f, 0.0f }, { 0.0f, 0.0f, h }, colour);
}

void HighwayComponent::drawDiamondPlate(const Vec3& centre, const Vec3& half, juce::Colour colour)
{
    const Vec3 n { centre.x, centre.y, centre.z - half.z };
    const Vec3 e { centre.x + half.x, centre.y, centre.z };
    const Vec3 s { centre.x, centre.y, centre.z + half.z };
    const Vec3 w { centre.x - half.x, centre.y, centre.z };
    drawQuad3(n, e, s, w, colour);
}

void HighwayComponent::drawChevron(const Vec3& tip, const Vec3& left, const Vec3& right, juce::Colour colour)
{
    std::vector<float> packed {
        tip.x, tip.y, tip.z, left.x, left.y, left.z, right.x, right.y, right.z
    };
    drawTris(packed, colour, juce::gl::GL_TRIANGLES);
}

void HighwayComponent::drawRibbon(const Vec3& from, const Vec3& to, float halfWidth, juce::Colour colour,
                                  float roundness)
{
    const auto along = to - from;
    if (along.length() < 1.0e-4f)
        return;

    Vec3 side { along.z, 0.0f, -along.x };
    if (side.length() < 1.0e-4f)
        side = { 1.0f, 0.0f, 0.0f };
    side = side.normalised() * halfWidth;

    if (roundness > 0.001f)
        drawUvQuad3(from - side, from + side, to + side, to - side, colour, roundness);
    else
        drawQuad3(from - side, from + side, to + side, to - side, colour);
}

void HighwayComponent::drawFretNumberUnder(int fret, const Vec3& centre, const Vec3& half, juce::Colour colour)
{
    using namespace juce::gl;

    if (colour.getFloatAlpha() < 0.03f)
        return;

    const auto digitH = 0.145f;
    const auto inkWidth = [this, digitH](int digit) -> float
    {
        const auto i = juce::jlimit(0, kAtlasGlyphCount - 1, digit);
        const auto frac = glyphInkWidth_[i] > 0.01f ? glyphInkWidth_[i] : 0.42f;
        return digitH * frac;
    };
    const auto gap = 0.012f;
    const auto tens = fret / 10;
    const auto ones = fret % 10;
    const auto width = fret >= 10 ? inkWidth(tens) + gap + inkWidth(ones) : inkWidth(fret);

    const Vec3 anchor { centre.x, centre.y - half.y - 0.014f, centre.z };
    auto toCam = kCameraEye - anchor;
    if (toCam.length() < 1.0e-4f)
        toCam = { 0.0f, 0.2f, -1.0f };
    toCam = toCam.normalised();

    const Vec3 right { 1.0f, 0.0f, 0.0f };
    auto visUp = right ^ toCam;
    if (visUp.length() < 1.0e-4f)
        visUp = { 0.0f, 1.0f, 0.0f };
    visUp = visUp.normalised();

    const Vec3 axisV = visUp * digitH;
    const auto x0 = centre.x - width * 0.5f;
    const Vec3 origin { x0, anchor.y - axisV.y, anchor.z - axisV.z };

    const auto pad = 0.014f;
    const Vec3 padU = right * pad;
    const Vec3 padV = visUp * pad;
    const auto b0 = origin - padU - padV * 0.15f;
    const Vec3 bgU = right * (width + pad * 2.0f);

    glDisable(GL_DEPTH_TEST);
    drawQuad3(b0, b0 + bgU,
              b0 + bgU + axisV + padV,
              b0 + axisV + padV,
              juce::Colours::black.withAlpha(0.62f));

    if (fret >= 10)
    {
        const auto w0 = inkWidth(tens);
        const auto w1 = inkWidth(ones);
        drawDigit(tens, origin, right * w0, axisV, colour);
        drawDigit(ones, origin + right * (w0 + gap), right * w1, axisV, colour);
    }
    else
    {
        drawDigit(fret, origin, right * inkWidth(fret), axisV, colour);
    }
    glEnable(GL_DEPTH_TEST);
}

void HighwayComponent::drawHitBloom(float x, float y, juce::Colour colour, float spread, float halfX, bool fullString)
{
    using namespace juce::gl;

    if (spread < 0.018f || glowSpreadUniform_ == nullptr)
        return;

    const auto stringA = stringOpacity_.load();
    const auto halo = colour.brighter(0.70f).interpolatedWith(juce::Colours::white, 0.16f)
                          .withAlpha((fullString ? 0.72f : 0.82f) * stringA);
    const auto core = colour.brighter(1.05f).interpolatedWith(juce::Colours::white, 0.28f)
                          .withAlpha((fullString ? 0.95f : 0.92f) * stringA);

    const auto stringHalfX = (kBoardRight - kBoardLeft) * 0.495f;
    const auto localHalf = halfX * 2.15f;
    const auto x0 = fullString ? -stringHalfX : (x - localHalf);
    const auto x1 = fullString ? stringHalfX : (x + localHalf);
    const auto coreLeft = fullString ? x0 : (x - localHalf * 0.78f);
    const auto coreRight = fullString ? x1 : (x + localHalf * 0.78f);
    const auto originU = fullString ? saturate01((x - x0) / juce::jmax(1.0e-4f, x1 - x0)) : 0.5f;
    const auto yHalf = 0.0090f;
    const auto zHalf = 0.011f;
    const auto yLift = 0.0008f;

    glowSpreadUniform_->set(spread);
    if (glowOriginUniform_ != nullptr)
        glowOriginUniform_->set(originU);
    if (glowFullUniform_ != nullptr)
        glowFullUniform_->set(fullString ? 1.0f : 0.0f);

    glDisable(GL_DEPTH_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    drawUvQuad3({ x0, y + yLift, kHitZ - zHalf },
                { x1, y + yLift, kHitZ - zHalf },
                { x1, y + yLift, kHitZ + zHalf },
                { x0, y + yLift, kHitZ + zHalf },
                halo, 0.0f);
    drawUvQuad3({ coreLeft, y - yHalf, kHitZ },
                { coreRight, y - yHalf, kHitZ },
                { coreRight, y + yHalf, kHitZ },
                { coreLeft, y + yHalf, kHitZ },
                core, 0.0f);

    glowSpreadUniform_->set(0.0f);
    if (glowFullUniform_ != nullptr)
        glowFullUniform_->set(0.0f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_DEPTH_TEST);
}

void HighwayComponent::drawNoteBox(const Note& note, double playhead, juce::Colour colour, float glow,
                                   double durationSec, const Note* previousOnString, NotePass pass, bool ghost)
{
    const auto startDelta = note.timeSec - playhead;
    const auto endDelta = note.timeSec + durationSec - playhead;
    const auto holding = startDelta <= 0.02 && endDelta > 0.0;
    const auto hopo = hasTechnique(note.techniques, Technique::hammerOn)
        || hasTechnique(note.techniques, Technique::pullOff);
    const auto isSlide = hasTechnique(note.techniques, Technique::slide) && note.slideTo >= 0;
    const auto isBend = hasTechnique(note.techniques, Technique::bend) && note.maxBend > 0.01f;
    const auto isHarmonic = hasTechnique(note.techniques, Technique::harmonic);
    const auto isMute = hasTechnique(note.techniques, Technique::palmMute)
        || hasTechnique(note.techniques, Technique::mute);
    const auto isVibrato = hasTechnique(note.techniques, Technique::vibrato);
    const auto isTap = hasTechnique(note.techniques, Technique::tap);
    const auto isAccent = hasTechnique(note.techniques, Technique::accent);
    const auto unpitched = hasTechnique(note.techniques, Technique::unpitchedSlide);

    constexpr float kHeadZ = 0.10f;
    constexpr float kSustainClipZ = kHitZ - 0.08f;
    const auto zHead = timeToZ(startDelta);
    const auto zTailFar = juce::jmin(kFarZ, timeToZ(endDelta));
    if (!std::isfinite(zHead) || !std::isfinite(zTailFar))
        return;
    if (pass != NotePass::bloom
        && (zTailFar < kSustainClipZ || zHead - kHeadZ * 0.5f > kFarZ))
        return;

    const auto isOpen = note.fret <= 0 && !isSlide;
    const auto followFret = isOpen ? openNoteFollowFret(note, ghost) : juce::jmax(1, note.fret);
    const auto xStart = isOpen ? openNoteFollowX(note, ghost) : noteFretX(note.fret);
    const auto y = stringToY(note.stringIndex);
    const auto halfX = juce::jlimit(0.016f, 0.13f, fretCellWidth(followFret) * 0.38f);
    const auto halfY = 0.026f;
    const auto headHalfZ = kHeadZ * 0.5f;
    const auto slideX = isSlide ? fretPositionX(static_cast<float>(note.slideTo)) : xStart;
    const auto x = xStart;
    const auto zTailFull0 = zHead + headHalfZ;
    const auto zTailFull1 = zTailFar;

    auto highlightX = xStart;
    if (isSlide)
    {
        const auto span = juce::jmax(0.001f, zTailFull1 - zHead);
        const auto t = juce::jlimit(0.0f, 1.0f, (kHitZ - zHead) / span);
        highlightX = juce::jmap(t, xStart, slideX);
    }
    else
    {
        if (isVibrato)
            highlightX += std::sin(kHitZ * 5.2f) * halfX * 0.55f;
        if (isBend)
        {
            const auto bendT = (zTailFull1 > zTailFull0 + 1.0e-4f)
                ? juce::jlimit(0.0f, 1.0f, (kHitZ - zTailFull0) / (zTailFull1 - zTailFull0))
                : 0.0f;
            highlightX += bendT * note.maxBend * fretCellWidth(note.fret) * 0.55f;
        }
    }

    Vec3 headHalf { halfX, halfY, headHalfZ };
    if (ghost)
        headHalf = { halfX * 0.90f, halfY * 0.88f, headHalfZ };
    const Vec3 centre { x, y + headHalf.y, zHead };
    auto boxColour = ghost ? juce::Colour(0xffc2c2c2) : colour;
    if (isMute && !ghost)
        boxColour = boxColour.withMultipliedSaturation(0.48f);

    const auto numberFade = smoother01(-0.05f, 0.10f, static_cast<float>(startDelta));
    const auto gemHitFade = zHead >= kHitZ
        ? 1.0f
        : saturate01((zHead - kSustainClipZ) / juce::jmax(0.04f, kHitZ - kSustainClipZ));
    const auto bloom = stringLitSpread(startDelta, endDelta, durationSec);

    if (startDelta < 0.18 && startDelta > 0.0 && !ghost)
        boxColour = boxColour.brighter(0.18f * (1.0f - static_cast<float>(startDelta) / 0.18f));
    if (glow > 0.01f && !ghost)
        boxColour = boxColour.brighter(glow * 0.35f);

    if (pass == NotePass::bloom)
    {
        if (ghost)
            return;

        const auto key = noteKey(note.stringIndex, note.fret, note.timeSec);
        auto& glowState = noteGlow_[key];
        glowState.bloomX = highlightX;
        glowState.haveBloomX = true;

        drawHitBloom(highlightX, y, boxColour, bloom, juce::jmax(halfX, fretCellWidth(followFret) * 0.58f),
                     isOpen);
        return;
    }

    if (pass == NotePass::labels)
    {
        if (ghost)
            return;

        auto drawFretNumber = true;
        if (const auto* track = song_ != nullptr ? song_->trackAt(activeTrackIndex_) : nullptr)
        {
            for (const auto& other : track->notes)
            {
                if (other.fret != note.fret)
                    continue;
                if (std::abs(other.timeSec - note.timeSec) > 0.03)
                    continue;
                if (other.stringIndex > note.stringIndex)
                {
                    drawFretNumber = false;
                    break;
                }
            }

            if (drawFretNumber)
            {
                auto earlierVisible = 0;
                for (const auto& other : track->notes)
                {
                    if (other.stringIndex != note.stringIndex || other.fret != note.fret)
                        continue;
                    if (other.timeSec >= note.timeSec - 1.0e-4)
                        continue;

                    const auto otherStart = other.timeSec - playhead;
                    const auto otherEnd = other.timeSec + juce::jmax(0.04, other.durationSec) - playhead;
                    if (otherEnd < -0.08 || otherStart > kLookAheadSec)
                        continue;
                    // Front gem is at the strings: let the next number start fading in.
                    if (otherStart < 0.28)
                        continue;

                    ++earlierVisible;
                    if (earlierVisible >= 2)
                    {
                        drawFretNumber = false;
                        break;
                    }
                }
            }
        }

        const auto key = noteKey(note.stringIndex, note.fret, note.timeSec);
        auto& glowState = noteGlow_[key];
        const auto wantNumber = drawFretNumber && !isOpen;
        glowState.numberAlpha += ((wantNumber ? 1.0f : 0.0f) - glowState.numberAlpha) * 0.16f;
        if (!wantNumber && glowState.numberAlpha < 0.03f)
            glowState.numberAlpha = 0.0f;

        if (glowState.numberAlpha > 0.03f)
            drawFretNumberUnder(note.fret, centre, headHalf,
                                 juce::Colours::white.withAlpha(0.98f * numberFade * glowState.numberAlpha
                                                             * numberOpacity_.load()));

        char marker = 0;
        if (hasTechnique(note.techniques, Technique::hammerOn))
            marker = 'H';
        else if (hasTechnique(note.techniques, Technique::pullOff))
            marker = 'P';
        else if (isTap)
            marker = 'T';
        else if (isBend)
            marker = 'B';
        else if (isSlide)
            marker = 'S';
        else if (isVibrato)
            marker = 'V';

        if (marker != 0)
            drawTechniqueLetter(marker, centre, headHalf,
                                juce::Colours::white.withAlpha(0.95f * numberFade * numberOpacity_.load()));
        return;
    }

    const auto ghostMul = ghost ? 0.42f : 1.0f;
    const auto headAlpha = (holding ? 0.52f : 0.38f) * gemHitFade * ghostMul;
    const auto gemColour = boxColour.withAlpha(headAlpha);

    if (isOpen)
    {
        const auto lineA = (holding ? 0.90f : 0.78f) * gemHitFade * ghostMul;
        if (lineA > 0.03f && glowSpreadUniform_ != nullptr)
        {
            const auto gemW = juce::jlimit(0.055f, 0.28f, fretCellWidth(followFret) * 0.92f);
            const auto halfLen = gemW * 1.2f;
            const auto yHalf = 0.016f;

            glowSpreadUniform_->set(1.0f);
            if (glowFullUniform_ != nullptr)
                glowFullUniform_->set(0.0f);
            if (glowOriginUniform_ != nullptr)
                glowOriginUniform_->set(0.5f);
            if (glowSoftUniform_ != nullptr)
                glowSoftUniform_->set(0.82f);

            drawUvQuad3({ x - halfLen, y - yHalf, zHead },
                        { x + halfLen, y - yHalf, zHead },
                        { x + halfLen, y + yHalf, zHead },
                        { x - halfLen, y + yHalf, zHead },
                        boxColour.withAlpha(lineA), 0.0f);

            glowSpreadUniform_->set(0.0f);
            if (glowSoftUniform_ != nullptr)
                glowSoftUniform_->set(0.0f);
        }
        return;
    }

    if (gemHitFade > 0.03f)
    {
        if (isAccent && !ghost)
            drawRoundedPlate(centre, { headHalf.x * 1.22f, headHalf.y, headHalf.z * 1.18f },
                             juce::Colours::white.withAlpha(0.22f * gemHitFade), 0.70f);

        if (isHarmonic)
            drawDiamondPlate(centre, { headHalf.x * 1.05f, headHalf.y, headHalf.z * 1.15f }, gemColour);
        else
            drawRoundedPlate(centre, headHalf, gemColour, hopo ? 0.82f : 0.62f);

        if (hopo && !ghost)
            drawRoundedPlate({ centre.x, centre.y + 0.004f, centre.z },
                             { headHalf.x * 0.42f, headHalf.y * 0.35f, headHalf.z * 0.42f },
                             juce::Colours::black.withAlpha(0.50f * gemHitFade), 0.85f);

        if (isMute && !ghost)
        {
            const auto yx = centre.y + headHalf.y + 0.006f;
            drawLine3({ centre.x - headHalf.x * 0.7f, yx, centre.z - headHalf.z * 0.55f },
                      { centre.x + headHalf.x * 0.7f, yx, centre.z + headHalf.z * 0.55f },
                      0.006f, juce::Colours::white.withAlpha(0.85f * gemHitFade));
            drawLine3({ centre.x + headHalf.x * 0.7f, yx, centre.z - headHalf.z * 0.55f },
                      { centre.x - headHalf.x * 0.7f, yx, centre.z + headHalf.z * 0.55f },
                      0.006f, juce::Colours::white.withAlpha(0.85f * gemHitFade));
        }
    }

    const auto tailAlphaMul = juce::jmax(gemHitFade, startDelta < 0.0 ? 0.70f : 0.0f) * ghostMul;
    const auto tailY = y + 0.012f;
    const auto zTailVis0 = juce::jmax(zTailFull0, kSustainClipZ);
    const auto sustainPast = [](float z)
    {
        if (z >= kHitZ)
            return 1.0f;
        return saturate01((z - kSustainClipZ) / juce::jmax(0.04f, kHitZ - kSustainClipZ));
    };

    if (!isSlide && tailAlphaMul > 0.03f && zTailFull1 > zTailVis0 + 0.06f)
    {
        const auto baseAlpha = (holding ? 0.34f : 0.22f) * tailAlphaMul;
        constexpr int kSegs = 16;
        auto prevZ = zTailVis0;
        auto prevX = x;
        auto prevBendT = (zTailFull1 > zTailFull0 + 1.0e-4f)
            ? juce::jlimit(0.0f, 1.0f, (zTailVis0 - zTailFull0) / (zTailFull1 - zTailFull0))
            : 0.0f;
        if (isVibrato)
            prevX += std::sin(prevZ * 5.2f) * halfX * 0.55f;
        if (isBend)
            prevX += prevBendT * note.maxBend * fretCellWidth(note.fret) * 0.55f;

        for (int s = 1; s <= kSegs; ++s)
        {
            const auto t = static_cast<float>(s) / static_cast<float>(kSegs);
            const auto z = juce::jmap(t, zTailVis0, zTailFull1);
            const auto bendT = (zTailFull1 > zTailFull0 + 1.0e-4f)
                ? juce::jlimit(0.0f, 1.0f, (z - zTailFull0) / (zTailFull1 - zTailFull0))
                : t;
            auto nx = x;
            if (isVibrato)
                nx += std::sin(z * 5.2f) * halfX * 0.55f;
            if (isBend)
                nx += bendT * note.maxBend * fretCellWidth(note.fret) * 0.55f;

            const auto a = baseAlpha * 0.5f * (sustainPast(prevZ) + sustainPast(z));
            if (a > 0.02f)
                drawRibbon({ prevX, tailY, prevZ }, { nx, tailY, z },
                           halfX * ((isVibrato || isBend) ? 0.42f : 0.55f),
                           boxColour.darker(0.08f).withAlpha(a), 0.0f);
            prevX = nx;
            prevZ = z;
        }
    }

    if (isSlide && tailAlphaMul > 0.03f && zTailFull1 > zTailFull0 + 0.06f)
    {
        const auto z0 = juce::jmax(zHead, kSustainClipZ);
        const auto z1 = zTailFull1;
        if (z1 > z0 + 0.05f)
        {
            const auto span = juce::jmax(0.001f, zTailFull1 - zHead);
            const auto t0 = juce::jlimit(0.0f, 1.0f, (z0 - zHead) / span);
            const auto t1 = juce::jlimit(0.0f, 1.0f, (z1 - zHead) / span);
            const auto x0 = juce::jmap(t0, xStart, slideX);
            const auto x1 = juce::jmap(t1, xStart, slideX);
            const auto a = (unpitched ? 0.28f : 0.40f) * tailAlphaMul
                * 0.5f * (sustainPast(z0) + sustainPast(z1));
            drawRibbon({ x0, y + 0.02f, z0 }, { x1, y + 0.02f, z1 },
                       halfX * (unpitched ? 0.28f : 0.40f),
                       boxColour.brighter(ghost ? 0.0f : 0.25f).withAlpha(a), 0.35f);

            const auto dir = slideX >= xStart ? 1.0f : -1.0f;
            const Vec3 tip { x1 + dir * halfX * 0.35f, y + 0.024f, z1 };
            drawChevron(tip,
                        { x1 - dir * halfX * 0.25f, y + 0.024f, z1 - 0.05f },
                        { x1 - dir * halfX * 0.25f, y + 0.024f, z1 + 0.05f },
                        boxColour.brighter(ghost ? 0.0f : 0.45f).withAlpha(0.7f * tailAlphaMul * sustainPast(z1)));
        }
    }

    if (isBend && !ghost)
    {
        const auto dir = note.maxBend >= 0.0f ? 1.0f : -1.0f;
        const auto tipX = centre.x + dir * (headHalf.x + 0.04f);
        drawChevron({ tipX, centre.y + headHalf.y + 0.01f, centre.z },
                    { centre.x + dir * headHalf.x * 0.15f, centre.y + headHalf.y + 0.01f, centre.z - 0.035f },
                    { centre.x + dir * headHalf.x * 0.15f, centre.y + headHalf.y + 0.01f, centre.z + 0.035f },
                    juce::Colours::white.withAlpha(0.85f * gemHitFade));
    }

    if (hopo && previousOnString != nullptr && !ghost)
    {
        const auto prevZ = timeToZ(previousOnString->timeSec - playhead);
        if (prevZ > kHitZ - 0.2f && prevZ < kFarZ)
        {
            const auto px = noteFretX(previousOnString->fret);
            const auto py = stringToY(previousOnString->stringIndex) + 0.018f;
            drawRibbon({ px, py, prevZ }, { x, y + 0.018f, zHead }, 0.008f,
                       colour.brighter(0.4f).withAlpha(0.55f * gemHitFade));
        }
    }
}

void HighwayComponent::drawScene()
{
    const juce::ScopedLock sl(renderLock_);

    using namespace juce::gl;

    if (shader_ == nullptr || positionAttribute_ == nullptr || mvpUniform_ == nullptr)
        return;

    shader_->use();
    mvpUniform_->setMatrix4(mvp_.mat, 1, juce::gl::GL_FALSE);
    if (useTexUniform_ != nullptr)
        useTexUniform_->set(0.0f);
    if (glyphTexUniform_ != nullptr)
        glyphTexUniform_->set(0);
    if (roundnessUniform_ != nullptr)
        roundnessUniform_->set(0.0f);
    if (glowSpreadUniform_ != nullptr)
        glowSpreadUniform_->set(0.0f);
    if (glowOriginUniform_ != nullptr)
        glowOriginUniform_->set(0.5f);
    if (glowFullUniform_ != nullptr)
        glowFullUniform_->set(0.0f);
    if (useFogUniform_ != nullptr)
        useFogUniform_->set(0.0f);
    if (fogStartUniform_ != nullptr)
        fogStartUniform_->set(kHitZ + (kGridFarZ - kHitZ) * 0.32f);
    if (fogEndUniform_ != nullptr)
        fogEndUniform_->set(kGridFarZ);

    const auto floor = juce::Colour(0xff050505);

    if (useFogUniform_ != nullptr)
        useFogUniform_->set(1.0f);

    drawQuad3({ kBoardLeft, kBoardY, kHitZ }, { kBoardRight, kBoardY, kHitZ },
              { kBoardRight, kBoardY, kGridFarZ }, { kBoardLeft, kBoardY, kGridFarZ },
              floor.withAlpha(0.96f));

    for (int fret = 0; fret <= kMaxFret; ++fret)
    {
        const auto x = fretWireX(fret);
        const auto inlay = fret == 0 || inlayDotCount(fret) > 0;
        drawLine3({ x, kBoardY + 0.004f, kHitZ }, { x, kBoardY + 0.004f, kGridFarZ },
                  fret == 0 ? 0.014f : (inlay ? 0.010f : 0.0055f),
                  fret == 0 ? juce::Colours::white.withAlpha(0.55f * gridOpacity_.load())
                            : gridColour(inlay ? 0.28f : 0.14f));
    }

    const auto bpm = song_ != nullptr ? song_->bpmAt(transport_.getPositionSec()) : 120.0;
    const auto beatSec = 60.0 / juce::jmax(40.0, bpm);
    const auto playhead = transport_.getPositionSec();
    const auto gridLookAheadSec = kLookAheadSec * (kGridFarZ - kHitZ) / (kFarZ - kHitZ);
    const auto firstBeat = static_cast<int>(std::ceil((playhead - 0.25) / beatSec));
    const auto lastBeat = firstBeat + static_cast<int>(std::ceil(gridLookAheadSec / beatSec)) + 2;
    for (int beatIndex = firstBeat; beatIndex <= lastBeat; ++beatIndex)
    {
        if (beatIndex < 0)
            continue;
        const auto t = static_cast<double>(beatIndex) * beatSec - playhead;
        const auto z = timeToZ(t);
        if (z < kHitZ - 0.25f || z > kGridFarZ)
            continue;
        const auto strong = (beatIndex % 4) == 0;
        drawLine3({ kBoardLeft, kBoardY + 0.004f, z }, { kBoardRight, kBoardY + 0.004f, z },
                  strong ? 0.012f : 0.006f, gridColour(strong ? 0.32f : 0.12f));
    }

    drawHighwayFretDots();

    if (useFogUniform_ != nullptr)
        useFogUniform_->set(0.0f);

    drawLine3({ kBoardLeft, kBoardY + 0.006f, kHitZ }, { kBoardRight, kBoardY + 0.006f, kHitZ },
              0.010f, juce::Colours::white.withAlpha(0.22f * gridOpacity_.load()));

    const auto* track = song_ != nullptr ? song_->trackAt(activeTrackIndex_) : nullptr;
    if (track != nullptr)
    {
        glDepthMask(GL_FALSE);

        const auto visitNotes = [&](const Track& source, NotePass pass, bool updateGlow, bool ghost)
        {
            for (std::size_t n = source.notes.size(); n > 0; --n)
            {
                const auto i = n - 1;
                const auto& note = source.notes[i];
                if (!std::isfinite(note.timeSec) || !std::isfinite(note.durationSec))
                    continue;

                auto durationSec = note.durationSec;
                for (std::size_t j = i + 1; j < source.notes.size(); ++j)
                {
                    const auto& next = source.notes[j];
                    if (next.timeSec - note.timeSec > kLookAheadSec + 8.0)
                        break;
                    if (next.stringIndex == note.stringIndex)
                    {
                        durationSec = juce::jmin(durationSec, next.timeSec - note.timeSec - 0.04);
                        break;
                    }
                }
                durationSec = juce::jmax(0.04, durationSec);

                const auto startDelta = note.timeSec - playhead;
                const auto endDelta = note.timeSec + durationSec - playhead;
                const auto keepBehind = pass == NotePass::bloom ? -3.20 : (pass == NotePass::body ? -0.22 : -0.08);
                if (endDelta < keepBehind || startDelta > kLookAheadSec)
                    continue;

                const auto key = noteKey(note.stringIndex, note.fret, note.timeSec);
                auto& glow = noteGlow_[key];
                if (updateGlow)
                {
                    if (startDelta <= 0.04 && endDelta > 0.0)
                        glow.hitGlow = 1.0f;
                    else
                        glow.hitGlow = juce::jmax(0.0f, glow.hitGlow - 0.012f);
                }

                const Note* previousOnString = nullptr;
                if (pass == NotePass::body && !ghost)
                {
                    for (std::size_t j = i; j > 0; --j)
                    {
                        const auto& candidate = source.notes[j - 1];
                        if (note.timeSec - candidate.timeSec > 1.6)
                            break;
                        if (candidate.stringIndex == note.stringIndex)
                        {
                            previousOnString = &candidate;
                            break;
                        }
                    }
                }

                const auto colour = ghost ? juce::Colour(0xffc2c2c2) : stringColour(note.stringIndex);
                drawNoteBox(note, playhead, colour, ghost ? 0.0f : glow.hitGlow, durationSec,
                            previousOnString, pass, ghost);
            }
        };

        if (ghostNotesVisible_.load())
        {
            if (const auto partner = song_->ghostPartnerIndex(activeTrackIndex_))
            {
                if (const auto* ghostTrack = song_->trackAt(*partner))
                    visitNotes(*ghostTrack, NotePass::body, false, true);
            }
        }

        visitNotes(*track, NotePass::body, true, false);
        visitNotes(*track, NotePass::labels, false, false);

        glDepthMask(GL_TRUE);
    }

    const auto stringHalfX = (kBoardRight - kBoardLeft) * 0.495f;
    for (int s = 0; s < 6; ++s)
    {
        const auto y = stringToY(s);
        const auto g = kStringGauge[s];
        drawBox({ 0.0f, y, kHitZ }, { stringHalfX, 0.0042f * g, 0.010f * g }, stringLineColour(s, 0.98f));
        drawBox({ 0.0f, y, kHitZ }, { stringHalfX, 0.0075f * g, 0.0035f * g },
                stringColour(s).brighter(0.65f).withAlpha(0.16f * stringOpacity_.load()));
    }

    drawStringFretDots();
    drawHitFretWires();

    if (track != nullptr)
    {
        glDepthMask(GL_FALSE);
        const auto visitBloom = [&]()
        {
            for (std::size_t n = track->notes.size(); n > 0; --n)
            {
                const auto i = n - 1;
                const auto& note = track->notes[i];
                if (!std::isfinite(note.timeSec) || !std::isfinite(note.durationSec))
                    continue;

                auto durationSec = note.durationSec;
                for (std::size_t j = i + 1; j < track->notes.size(); ++j)
                {
                    const auto& next = track->notes[j];
                    if (next.timeSec - note.timeSec > kLookAheadSec + 8.0)
                        break;
                    if (next.stringIndex == note.stringIndex)
                    {
                        durationSec = juce::jmin(durationSec, next.timeSec - note.timeSec - 0.04);
                        break;
                    }
                }
                durationSec = juce::jmax(0.04, durationSec);

                const auto startDelta = note.timeSec - playhead;
                const auto endDelta = note.timeSec + durationSec - playhead;
                if (endDelta < -0.40 || startDelta > 0.10)
                    continue;

                drawNoteBox(note, playhead, stringColour(note.stringIndex), 0.0f, durationSec,
                            nullptr, NotePass::bloom, false);
            }
        };
        visitBloom();
        glDepthMask(GL_TRUE);
    }
}

void HighwayComponent::renderOpenGL()
{
    using namespace juce::gl;

    jassert(juce::OpenGLHelpers::isContextActive());
    const auto desktopScale = static_cast<float>(openGLContext_.getRenderingScale());
    const auto width = juce::jmax(1, juce::roundToInt(desktopScale * static_cast<float>(getWidth())));
    const auto height = juce::jmax(1, juce::roundToInt(desktopScale * static_cast<float>(getHeight())));

    glViewport(0, 0, width, height);
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    updateCamera(static_cast<float>(width) / static_cast<float>(height));
    try
    {
        drawScene();
    }
    catch (const std::exception& ex)
    {
        juce::Logger::writeToLog(juce::String("drawScene: ") + ex.what());
    }
}

} // namespace toanjam
