#include "audio/Metronome.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr float kAccentHz = 1760.0f;
constexpr float kBeatHz = 1175.0f;
constexpr float kAccentLevel = 0.55f;
constexpr float kBeatLevel = 0.36f;
constexpr double kOnBeatTolerance = 0.02; // of a beat
} // namespace

void Metronome::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    decay_ = std::exp(-1.0f / static_cast<float>(sampleRate * 0.011));
    silence();
}

void Metronome::silence()
{
    clicks_.fill({});
    countLeft_ = 0;
}

void Metronome::relocate(const SongPlan& plan, double songSec)
{
    const auto it = std::lower_bound(plan.beats.begin(), plan.beats.end(), songSec,
                                     [](const BeatMarker& beat, double t) { return beat.timeSec < t; });
    cursor_ = static_cast<std::size_t>(it - plan.beats.begin());
}

void Metronome::jump(const SongPlan& plan, double songSec)
{
    relocate(plan, songSec - kSnapToleranceSec);
}

void Metronome::strike(bool accent)
{
    auto& click = clicks_[nextClick_];
    nextClick_ = (nextClick_ + 1) % clicks_.size();
    click = { 0.0f, (accent ? kAccentHz : kBeatHz) * 6.2831853f / static_cast<float>(sampleRate_),
              accent ? kAccentLevel : kBeatLevel };
}

void Metronome::renderClicks(int offset, int frames, float* left, float* right)
{
    for (auto& click : clicks_)
    {
        if (click.level < 1.0e-4f)
            continue;
        for (int i = offset; i < offset + frames; ++i)
        {
            // A cosine starts at full level, so the click lands exactly on the beat.
            const auto out = click.level * (0.75f * std::cos(click.phase) + 0.25f * std::cos(click.phase * 2.76f));
            click.phase += click.step;
            click.level *= decay_;
            left[i] += out;
            right[i] += out;
        }
    }
}

void Metronome::render(const SongPlan& plan, const PlaySpan& span, bool audible, float* left, float* right)
{
    auto done = 0;
    while (span.rolling && cursor_ < plan.beats.size())
    {
        const auto& beat = plan.beats[cursor_];
        if (beat.timeSec >= span.endSec)
            break;
        const auto frame = span.frameOf(beat.timeSec);
        if (frame >= span.frames)
            break;
        ++cursor_;
        if (!audible)
            continue;
        renderClicks(span.offset + done, frame - done, left, right);
        done = frame;
        strike(beat.beatInMeasure == 0);
    }
    renderClicks(span.offset + done, span.frames - done, left, right);
}

double Metronome::startCountIn(const SongPlan& plan, double songSec, int measures, double rate)
{
    const auto grid = plan.gridAt(songSec);
    beatsPerMeasure_ = std::max(1, grid.beatsPerMeasure);
    framesPerBeat_ = grid.beatSec / rate * sampleRate_;
    countLeft_ = measures * beatsPerMeasure_;

    // Keep the clicks on the grid when starting between two beats.
    auto whole = std::floor(grid.beatInMeasure);
    auto part = grid.beatInMeasure - whole;
    if (part > 1.0 - kOnBeatTolerance)
    {
        whole += 1.0;
        part = 0.0;
    }
    else if (part < kOnBeatTolerance)
    {
        part = 0.0;
    }
    untilCount_ = part > 0.0 ? (1.0 - part) * framesPerBeat_ : 0.0;
    countBeat_ = static_cast<int>(whole) + (part > 0.0 ? 1 : 0);
    countBeat_ = (countBeat_ % beatsPerMeasure_ + beatsPerMeasure_) % beatsPerMeasure_;
    return measures * beatsPerMeasure_ * framesPerBeat_;
}

void Metronome::renderCountIn(int offset, int frames, float* left, float* right)
{
    auto done = 0;
    while (countLeft_ > 0)
    {
        const auto frame = static_cast<int>(untilCount_ + 0.5);
        if (frame >= frames - done)
            break;
        renderClicks(offset + done, frame, left, right);
        done += frame;
        untilCount_ += framesPerBeat_ - frame;
        strike(countBeat_ == 0);
        countBeat_ = (countBeat_ + 1) % beatsPerMeasure_;
        --countLeft_;
    }
    renderClicks(offset + done, frames - done, left, right);
    untilCount_ -= frames - done;
}

} // namespace toanjam
