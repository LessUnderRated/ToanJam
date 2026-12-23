#pragma once

#include <array>

#include "audio/PlaySpan.h"
#include "audio/SongPlan.h"

namespace toanjam
{

// Clicks on the song's own beat grid, and counts in before the start.
class Metronome
{
public:
    void prepare(double sampleRate);
    void silence();

    void jump(const SongPlan& plan, double songSec);
    void relocate(const SongPlan& plan, double songSec);
    void render(const SongPlan& plan, const PlaySpan& span, bool audible, float* left, float* right);

    // Sets up whole measures of clicks that lead into songSec at the tempo found there.
    // Returns how long they take in frames.
    double startCountIn(const SongPlan& plan, double songSec, int measures, double rate);
    void stopCountIn() { countLeft_ = 0; }
    double countInFramesPerBeat() const { return framesPerBeat_; }
    void renderCountIn(int offset, int frames, float* left, float* right);

private:
    struct Click
    {
        float phase = 0.0f;
        float step = 0.0f;
        float level = 0.0f;
    };

    void strike(bool accent);
    void renderClicks(int offset, int frames, float* left, float* right);

    double sampleRate_ = 48000.0;
    float decay_ = 0.0f;
    std::array<Click, 3> clicks_ {};
    std::size_t nextClick_ = 0;
    std::size_t cursor_ = 0;
    double untilCount_ = 0.0;
    double framesPerBeat_ = 0.0;
    int countLeft_ = 0;
    int countBeat_ = 0;
    int beatsPerMeasure_ = 4;
};

} // namespace toanjam
