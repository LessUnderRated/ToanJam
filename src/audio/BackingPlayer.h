#pragma once

#include <array>
#include <memory>

#include "audio/BackingTrack.h"

namespace toanjam
{

// Plays the backing track at any rate without changing its pitch. Two decks let every jump,
// rate change and loop crossfade instead of clicking. At rate 1 a deck copies samples as
// they are; at any other rate it runs a phase vocoder fed ahead by its own latency, so the
// sound stays on the clock. Audio thread only, apart from the constructor and prepare().
class BackingPlayer
{
public:
    BackingPlayer();
    ~BackingPlayer();

    void prepare(double sampleRate);
    void setReader(const BackingReader* reader);

    void play(double songSec, double rate);
    void stop();
    bool isFading() const;

    // Where the next round of a loop starts and how many frames from now. The new round fades
    // in over the end of the old one, so its first note keeps its attack.
    void armLoop(double songSec, double rate, juce::int64 framesAhead);
    void loop(double songSec, double rate); // the moment itself
    void disarmLoop();

    void render(float* left, float* right, int frames); // adds

private:
    class Deck;

    double sampleRate_ = 48000.0;
    int fadeFrames_ = 1;
    const BackingReader* reader_ = nullptr;
    std::array<std::unique_ptr<Deck>, 2> decks_;
    int current_ = 0;
    bool armed_ = false;
};

} // namespace toanjam
