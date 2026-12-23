#pragma once

#include <array>
#include <memory>
#include <vector>

#include "audio/PlaySpan.h"
#include "audio/SongPlan.h"
#include "audio/synth/AmpModel.h"
#include "audio/synth/DrumKit.h"
#include "audio/synth/SoundFont.h"
#include "audio/synth/StringVoice.h"
#include "audio/synth/ToneVoice.h"

namespace toanjam
{

// Plays one score track: turns note events into voices and the voices into one stereo
// signal. Built on the message thread for a track's shape; the notes may change under it.
class TrackSynth
{
public:
    // font may be null; instruments it lacks use the built-in sounds.
    TrackSynth(const TrackEvents& shape, double sampleRate, std::uint32_t seed, const SoundFont* font);

    static bool sameShape(const TrackEvents& a, const TrackEvents& b);

    // Moves to a new place. Held notes of bowed, blown and keyed sounds are picked up midway.
    void jump(const TrackEvents& plan, double songSec);
    void relocate(const TrackEvents& plan, double songSec); // same place, edited notes
    void releaseAll();
    void silence();

    // Starts a chunk. A track nobody hears costs nothing; one that is opened while the song
    // runs picks up the notes that are still held.
    void begin(const TrackEvents& plan, bool audible, bool rolling, double songSec);
    // Adds this span's voices to the chunk; an inaudible track only lets the notes pass by.
    void render(const TrackEvents& plan, const PlaySpan& span);
    // Finishes the chunk. Returns false when it is silent and left/right hold nothing.
    bool finish(int frames);
    const float* left() const { return left_.data(); }
    const float* right() const { return stereo_ ? right_.data() : left_.data(); }
    float reverb() const { return percussion_ ? 0.09f : instrument_->reverb; }

private:
    void trigger(const TrackEvents& plan, const NoteEvent& note, double heldSec);
    void triggerDrum(const NoteEvent& note);
    void renderVoices(int offset, int frames, double secPerFrame);

    bool percussion_ = false;
    bool stereo_ = false;
    const Instrument* instrument_ = nullptr;
    std::unique_ptr<SoundFontTrack> sampled_; // replaces all the voices below
    std::vector<StringVoice> strings_;
    std::vector<ToneVoice> tones_; // two per string, so a note can ring out under the next
    std::vector<DrumVoice> drums_;
    AmpModel amp_;
    std::size_t cursor_ = 0;
    bool audible_ = false;
    int silentFrames_ = 1 << 20;
    int silentAfter_ = 0;
    std::array<float, kChunkFrames> left_ {};
    std::array<float, kChunkFrames> right_ {};
};

} // namespace toanjam
