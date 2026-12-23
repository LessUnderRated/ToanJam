#pragma once

#include <memory>

#include <JuceHeader.h>

namespace toanjam
{

// Opens a stereo file for writing. The extension picks the format: wav and flac hold 24 bits,
// ogg is about 256 kbit/s. Null with a message when that is not possible.
std::unique_ptr<juce::AudioFormatWriter> createAudioFileWriter(const juce::File& file, double sampleRate, juce::String& error);

} // namespace toanjam
