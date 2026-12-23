#pragma once

#include <atomic>
#include <map>

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "song/SongTypes.h"

namespace toanjam
{

class HighwayComponent final : public juce::Component,
                               private juce::OpenGLRenderer,
                               private juce::Timer
{
public:
    explicit HighwayComponent(TransportEngine& transport);

    void setSong(std::shared_ptr<const Song> song);
    void setActiveTrackIndex(std::size_t index);
    void setGhostNotesVisible(bool visible);
    bool isGhostNotesVisible() const { return ghostNotesVisible_.load(); }
    void setGridOpacity(float opacity);
    void setStringOpacity(float opacity);
    void setNumberOpacity(float opacity);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    using Vec3 = juce::Vector3D<float>;
    using Mat4 = juce::Matrix3D<float>;

    struct NoteDrawState
    {
        float hitGlow = 0.0f;
        float bloomX = 0.0f;
        bool haveBloomX = false;
        float numberAlpha = 0.0f;
    };

    enum class NotePass
    {
        body,
        labels,
        bloom
    };

    void newOpenGLContextCreated() override;
    void openGLContextClosing() override;
    void renderOpenGL() override;
    void timerCallback() override;

    void rebuildShader();
    void buildDigitAtlas();
    void updateCamera(float aspect);
    void drawScene();

    juce::Colour stringColour(int stringIndex) const;
    juce::Colour gridColour(float localAlpha) const;
    juce::Colour stringLineColour(int stringIndex, float localAlpha) const;
    float fretWireX(int fret) const;
    float noteFretX(int fret) const;
    float fretPositionX(float fret) const;
    float fretCellWidth(int fret) const;
    float stringToY(int stringIndex) const;
    float timeToZ(double deltaSec) const;
    float openNoteFollowX(const Note& note, bool ghost) const;
    int openNoteFollowFret(const Note& note, bool ghost) const;
    const Note* lastBoxedNoteBefore(const Note& note, bool ghost, bool sameStringOnly) const;

    void drawTris(const std::vector<float>& packed, juce::Colour colour, int mode);
    void drawQuad3(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, juce::Colour colour);
    void drawUvQuad3(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, juce::Colour colour,
                     float roundness);
    void drawBox(const Vec3& centre, const Vec3& half, juce::Colour colour);
    void drawRoundedPlate(const Vec3& centre, const Vec3& half, juce::Colour colour, float roundness);
    void drawLine3(const Vec3& a, const Vec3& b, float radius, juce::Colour colour);
    void drawDiscXY(const Vec3& centre, float radius, juce::Colour colour);
    void drawDiscXZ(const Vec3& centre, float radius, juce::Colour colour);
    void drawStringFretDots();
    void drawHighwayFretDots();
    void drawHitFretWires();
    void drawAtlasGlyph(int index, const Vec3& origin, const Vec3& axisU, const Vec3& axisV, juce::Colour colour);
    void drawDigit(int digit, const Vec3& origin, const Vec3& axisU, const Vec3& axisV, juce::Colour colour);
    void drawTechniqueLetter(char letter, const Vec3& centre, const Vec3& half, juce::Colour colour);
    void drawDiamondPlate(const Vec3& centre, const Vec3& half, juce::Colour colour);
    void drawChevron(const Vec3& tip, const Vec3& left, const Vec3& right, juce::Colour colour);
    void drawRibbon(const Vec3& from, const Vec3& to, float halfWidth, juce::Colour colour, float roundness = 0.0f);
    void drawFretNumberUnder(int fret, const Vec3& centre, const Vec3& half, juce::Colour colour);
    void drawHitBloom(float x, float y, juce::Colour colour, float spread, float halfX, bool fullString);
    void drawNoteBox(const Note& note, double playhead, juce::Colour colour, float glow, double durationSec,
                     const Note* previousOnString, NotePass pass, bool ghost);

    TransportEngine& transport_;
    juce::OpenGLContext openGLContext_;
    std::unique_ptr<juce::OpenGLShaderProgram> shader_;
    std::unique_ptr<juce::OpenGLShaderProgram::Attribute> positionAttribute_;
    std::unique_ptr<juce::OpenGLShaderProgram::Attribute> texCoordAttribute_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> colourUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> mvpUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> useTexUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> glyphTexUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> roundnessUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> glowSpreadUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> glowOriginUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> glowFullUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> glowSoftUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> useFogUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> fogStartUniform_;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> fogEndUniform_;
    std::unique_ptr<juce::OpenGLTexture> digitTexture_;
    int digitAtlasWidth_ = 0;
    int digitAtlasHeight_ = 0;
    static constexpr int kAtlasGlyphCount = 18;
    float glyphU0_[kAtlasGlyphCount] {};
    float glyphU1_[kAtlasGlyphCount] {};
    float glyphInkWidth_[kAtlasGlyphCount] {};

    Mat4 mvp_ {};
    juce::CriticalSection renderLock_;
    std::shared_ptr<const Song> song_;
    std::size_t activeTrackIndex_ = 0;
    std::atomic<bool> ghostNotesVisible_ { false };
    std::map<std::uint64_t, NoteDrawState> noteGlow_;
    std::atomic<float> gridOpacity_ { 0.42f };
    std::atomic<float> stringOpacity_ { 0.70f };
    std::atomic<float> numberOpacity_ { 1.00f };

    static constexpr float kLookAheadSec = 7.4f;
    static constexpr float kLookBehindSec = 0.22f;
    static constexpr float kHitZ = 1.05f;
    static constexpr float kFarZ = 34.0f;
    static constexpr float kGridFarZ = 52.0f;
    static constexpr float kBoardY = -0.48f;
    static constexpr float kBoardLeft = -2.55f;
    static constexpr float kBoardRight = 2.55f;
    static constexpr float kOpenLane = 0.22f;
    static constexpr int kMaxFret = 22;
};

} // namespace toanjam
