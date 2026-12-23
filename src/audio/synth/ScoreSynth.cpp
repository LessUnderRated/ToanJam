#include "audio/synth/ScoreSynth.h"

namespace toanjam
{

ScoreSynth::ScoreSynth(const SongPlan& shape, double sampleRate, std::shared_ptr<const SoundFont> font,
                       const ScoreSynth* replaced)
    : sampleRate_(sampleRate), font_(std::move(font))
{
    const auto reusable = replaced != nullptr && replaced->sampleRate_ == sampleRate && replaced->font_ == font_;
    for (std::size_t i = 0; i < shape.tracks.size(); ++i)
    {
        const auto& track = shape.tracks[i];
        shape_.push_back({ track.midiProgram, track.percussion, track.stringCount, {}, {} });
        if (reusable && i < replaced->tracks_.size() && TrackSynth::sameShape(track, replaced->shape_[i]))
            tracks_.push_back(replaced->tracks_[i]);
        else
            tracks_.push_back(std::make_shared<TrackSynth>(track, sampleRate, static_cast<std::uint32_t>(1 + i * 104729), font_.get()));
    }

    if (replaced != nullptr && replaced->sampleRate_ == sampleRate)
    {
        room_ = replaced->room_;
        return;
    }
    juce::Reverb::Parameters parameters;
    parameters.roomSize = 0.45f;
    parameters.damping = 0.55f;
    parameters.wetLevel = 0.33f;
    parameters.dryLevel = 0.0f;
    parameters.width = 0.9f;
    room_ = std::make_shared<Room>();
    room_->reverb.setSampleRate(sampleRate);
    room_->reverb.setParameters(parameters);
}

bool ScoreSynth::fits(const SongPlan& plan, double sampleRate, const std::shared_ptr<const SoundFont>& font) const
{
    return sampleRate == sampleRate_ && font == font_
        && std::equal(shape_.begin(), shape_.end(), plan.tracks.begin(), plan.tracks.end(), TrackSynth::sameShape);
}

void ScoreSynth::jump(const SongPlan& plan, double songSec)
{
    releaseAll();
    for (std::size_t i = 0; i < tracks_.size(); ++i)
        tracks_[i]->jump(plan.tracks[i], songSec);
}

void ScoreSynth::relocate(const SongPlan& plan, double songSec)
{
    for (std::size_t i = 0; i < tracks_.size(); ++i)
        tracks_[i]->relocate(plan.tracks[i], songSec);
}

void ScoreSynth::releaseAll()
{
    for (auto& track : tracks_)
        track->releaseAll();
}

void ScoreSynth::beginChunk(const SongPlan& plan, const StripArray& strips, bool rolling, double songSec)
{
    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        const auto& strip = strips[static_cast<std::size_t>(ChannelId::firstTrack) + i];
        tracks_[i]->begin(plan.tracks[i], strip.opens() || !strip.isSilent(), rolling, songSec);
    }
}

void ScoreSynth::render(const SongPlan& plan, const PlaySpan& span)
{
    for (std::size_t i = 0; i < tracks_.size(); ++i)
        tracks_[i]->render(plan.tracks[i], span);
}

void ScoreSynth::mixInto(float* left, float* right, int frames, StripArray& strips)
{
    const auto step = 1.0f / static_cast<float>(sampleRate_ * 0.015);
    sendLeft_.fill(0.0f);
    sendRight_.fill(0.0f);
    auto sent = 0.0f;

    std::array<float, kChunkFrames> trackLeft, trackRight;
    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        auto& track = *tracks_[i];
        auto& strip = strips[static_cast<std::size_t>(ChannelId::firstTrack) + i];
        const auto sounding = track.finish(frames);
        if (sounding)
        {
            std::copy_n(track.left(), frames, trackLeft.begin());
            std::copy_n(track.right(), frames, trackRight.begin());
        }
        else
        {
            std::fill_n(trackLeft.begin(), frames, 0.0f);
            std::fill_n(trackRight.begin(), frames, 0.0f);
        }
        strip.process(trackLeft.data(), trackRight.data(), frames, step);

        if (sounding)
        {
            const auto send = track.reverb();
            sent = std::max(sent, send);
            for (int n = 0; n < frames; ++n)
            {
                const auto at = static_cast<std::size_t>(n);
                left[n] += trackLeft[at];
                right[n] += trackRight[at];
                sendLeft_[at] += trackLeft[at] * send;
                sendRight_[at] += trackRight[at] * send;
            }
        }
    }

    if (sent > 0.0f)
        room_->tailFrames = static_cast<int>(sampleRate_ * 2.5);
    if (room_->tailFrames > 0)
    {
        room_->tailFrames -= frames;
        room_->reverb.processStereo(sendLeft_.data(), sendRight_.data(), frames);
        for (int n = 0; n < frames; ++n)
        {
            left[n] += sendLeft_[static_cast<std::size_t>(n)];
            right[n] += sendRight_[static_cast<std::size_t>(n)];
        }
    }
}

} // namespace toanjam
