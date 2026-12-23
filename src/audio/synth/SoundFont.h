#pragma once

#include <array>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "audio/PlaySpan.h"
#include "audio/SongPlan.h"
#include "audio/synth/PitchCurve.h"

struct tsf;

namespace toanjam
{

// A General MIDI bank of recorded instruments (.sf2) that can replace the built-in sounds.
class SoundFont
{
public:
    // Any thread; big banks take a moment. Null when the file is not a readable SoundFont.
    static std::shared_ptr<const SoundFont> load(const juce::File& file);
    ~SoundFont();

    juce::File file() const { return file_; }

private:
    friend class SoundFontTrack;
    SoundFont(tsf* bank, juce::File file) : bank_(bank), file_(std::move(file)) {}

    tsf* bank_;
    juce::File file_;
};

// Plays one track from a bank. A string that is bent, slid or hammered keeps its recording
// and moves the pitch under it.
class SoundFontTrack
{
public:
    // Null when the bank lacks the instrument.
    static std::unique_ptr<SoundFontTrack> create(const SoundFont& font, const TrackEvents& shape, double sampleRate);
    ~SoundFontTrack();

    void start(const NoteEvent& note, const PitchPoint* curves, double heldSec);
    void releaseAll();
    void silence();
    bool isActive() const;
    void render(float* left, float* right, int frames, double songSecPerFrame); // adds

private:
    struct String
    {
        PitchCurve pitch;
        float lengthSec = 0.0f;
        float overtone = 0.0f; // semitones a harmonic sounds above the fretted pitch
        int key = 0;
        int channel = 0;
        bool held = false;
    };

    SoundFontTrack(tsf* player, const TrackEvents& shape, double sampleRate);
    void stop(String& string);

    tsf* player_;
    bool percussion_;
    double sampleRate_;
    std::vector<String> strings_;
    std::array<float, 2 * kChunkFrames> scratch_ {};
};

} // namespace toanjam
