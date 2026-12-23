#include "highway/HighwayCapture.h"

#include "highway/GlPipeline.h"
#include "highway/HighwayScene.h"
#include "highway/OffscreenGlContext.h"
#include "highway/PreparedSong.h"

namespace toanjam
{

using namespace juce::gl;

struct HighwayCapture::Impl
{
    highway::OffscreenGlContext context; // first, so that it outlives what was made with it
    highway::HighwayScene scene;
    highway::GlPipeline pipeline;
    std::shared_ptr<const highway::PreparedSong> song = std::make_shared<highway::PreparedSong>();
    GLuint framebuffer = 0;
    GLuint colour = 0;
    int width = 0;
    int height = 0;
    bool ready = false;

    Impl()
    {
        if (!context.isValid())
            return;
        ready = pipeline.create();
        glGenFramebuffers(1, &framebuffer);
        glGenRenderbuffers(1, &colour);
    }

    ~Impl()
    {
        if (!context.isValid())
            return;
        pipeline.destroy();
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteRenderbuffers(1, &colour);
    }

    void bindTarget(int newWidth, int newHeight)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        if (width == newWidth && height == newHeight)
            return;
        width = newWidth;
        height = newHeight;
        glBindRenderbuffer(GL_RENDERBUFFER, colour);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colour);
    }
};

HighwayCapture::HighwayCapture() : impl_(std::make_unique<Impl>()) {}
HighwayCapture::~HighwayCapture() = default;

bool HighwayCapture::isReady() const
{
    return impl_->ready;
}

void HighwayCapture::setSong(const Song& song, std::size_t trackIndex)
{
    impl_->song = highway::prepareSong(song, trackIndex);
}

juce::Image HighwayCapture::render(const Moment& moment, int width, int height, const HighwaySettings& settings)
{
    if (!impl_->ready || width <= 0 || height <= 0)
        return {};

    const auto& track = impl_->song->track;
    highway::FrameState frame;
    frame.playheadSec = moment.timeSec;
    frame.loop = moment.loop;
    frame.countInBeats = moment.countInBeats;
    frame.width = width;
    frame.height = height;
    frame.view = highway::viewFor(track.framingAt(moment.timeSec),
                                  highway::SceneLayout(track.stringCount, track.fretCount, settings),
                                  static_cast<float>(width) / static_cast<float>(height));

    impl_->bindTarget(width, height);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    impl_->scene.build(*impl_->song, settings, frame);
    const auto built = juce::Time::getMillisecondCounterHiRes();
    impl_->pipeline.draw(impl_->scene, frame, settings.glow);
    const auto submitted = juce::Time::getMillisecondCounterHiRes();
    glFinish();
    times_ = { built - start, submitted - built, juce::Time::getMillisecondCounterHiRes() - submitted };

    std::vector<juce::uint32> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());

    juce::Image image(juce::Image::ARGB, width, height, false, juce::SoftwareImageType());
    juce::Image::BitmapData target(image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < height; ++y) // OpenGL counts rows from the bottom
        std::memcpy(target.getLinePointer(height - 1 - y),
                    pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width),
                    static_cast<std::size_t>(width) * sizeof(juce::uint32));
    return image;
}

bool renderHighwayToFile(const Song& song, std::size_t trackIndex, double timeSec, int width, int height,
                         const HighwaySettings& settings, const juce::File& file)
{
    HighwayCapture capture;
    capture.setSong(song, trackIndex);
    HighwayCapture::Moment moment;
    moment.timeSec = timeSec;
    const auto image = capture.render(moment, width, height, settings);
    if (image.isNull())
        return false;
    file.deleteFile();
    juce::FileOutputStream stream(file);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
}

} // namespace toanjam
