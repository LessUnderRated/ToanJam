#include "audio/AudioFileWriter.h"

namespace toanjam
{

std::unique_ptr<juce::AudioFormatWriter> createAudioFileWriter(const juce::File& file, double sampleRate, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto* format = formats.findFormatForFileExtension(file.getFileExtension());
    if (format == nullptr)
    {
        error = "Cannot write " + file.getFileExtension() + " files";
        return nullptr;
    }

    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
    if (static_cast<juce::FileOutputStream&>(*stream).failedToOpen())
    {
        error = "Cannot write to " + file.getFullPathName();
        return nullptr;
    }

    const auto qualities = format->getQualityOptions();
    auto quality = 0;
    while (quality + 1 < qualities.size() && qualities[quality].getIntValue() < 256)
        ++quality;
    auto writer = format->createWriterFor(stream, juce::AudioFormatWriterOptions()
                                                      .withSampleRate(sampleRate)
                                                      .withNumChannels(2)
                                                      .withBitsPerSample(format->isCompressed() && format->getFormatName().containsIgnoreCase("ogg") ? 16 : 24)
                                                      .withQualityOptionIndex(quality));
    if (writer == nullptr)
        error = format->getFormatName() + " does not support " + juce::String(sampleRate, 0) + " Hz";
    return writer;
}

} // namespace toanjam
