#include "audio/synth/TrackSynth.h"

#include <algorithm>

namespace toanjam
{

namespace
{
constexpr std::size_t kDrumVoices = 20;
constexpr std::size_t kHeldNoteSearch = 256;
constexpr double kHeldNoteMinSec = 0.08;

std::size_t firstNoteFrom(const TrackEvents& plan, double songSec)
{
    const auto it = std::lower_bound(plan.notes.begin(), plan.notes.end(), songSec,
                                     [](const NoteEvent& note, double t) { return note.startSec < t; });
    return static_cast<std::size_t>(it - plan.notes.begin());
}
} // namespace

TrackSynth::TrackSynth(const TrackEvents& shape, double sampleRate, std::uint32_t seed, const SoundFont* font)
    : percussion_(shape.percussion)
    , instrument_(&instrumentFor(shape.midiProgram))
    , sampled_(font != nullptr ? SoundFontTrack::create(*font, shape, sampleRate) : nullptr)
    , silentAfter_(static_cast<int>(sampleRate * 0.05))
{
    stereo_ = percussion_ || sampled_ != nullptr;
    if (sampled_ != nullptr)
        return;

    const auto strings = static_cast<std::size_t>(shape.stringCount);
    if (percussion_)
        drums_.resize(kDrumVoices);
    else if (instrument_->kind == Instrument::Kind::string)
        strings_.resize(strings);
    else
        tones_.resize(strings * 2);

    for (auto& voice : strings_)
        voice.prepare(sampleRate, seed += 7919);
    for (auto& voice : tones_)
        voice.prepare(sampleRate, seed += 7919);
    for (auto& voice : drums_)
        voice.prepare(sampleRate, seed += 7919);
    if (!strings_.empty())
        amp_.prepare(sampleRate, instrument_->amp);
}

bool TrackSynth::sameShape(const TrackEvents& a, const TrackEvents& b)
{
    return a.percussion == b.percussion && a.midiProgram == b.midiProgram && a.stringCount == b.stringCount;
}

void TrackSynth::relocate(const TrackEvents& plan, double songSec)
{
    cursor_ = firstNoteFrom(plan, songSec);
}

void TrackSynth::jump(const TrackEvents& plan, double songSec)
{
    cursor_ = firstNoteFrom(plan, songSec - kSnapToleranceSec);
    if (!audible_ || percussion_ || instrument_->kind != Instrument::Kind::tone)
        return;

    std::uint32_t seen = 0;
    const auto oldest = cursor_ > kHeldNoteSearch ? cursor_ - kHeldNoteSearch : 0;
    for (auto i = cursor_; i > oldest; --i)
    {
        const auto& note = plan.notes[i - 1];
        const auto bit = 1u << note.stringIndex;
        if ((seen & bit) == 0 && note.startSec + note.lengthSec > songSec + kHeldNoteMinSec)
            trigger(plan, note, songSec - note.startSec);
        seen |= bit;
    }
}

void TrackSynth::releaseAll()
{
    if (sampled_ != nullptr)
        sampled_->releaseAll();
    for (auto& voice : strings_)
        voice.release();
    for (auto& voice : tones_)
        voice.release();
}

void TrackSynth::silence()
{
    if (sampled_ != nullptr)
        sampled_->silence();
    for (auto& voice : strings_)
        if (voice.isActive())
            voice.silence();
    for (auto& voice : tones_)
        voice.silence();
    for (auto& voice : drums_)
        voice.silence();
}

void TrackSynth::trigger(const TrackEvents& plan, const NoteEvent& note, double heldSec)
{
    if (sampled_ != nullptr)
    {
        sampled_->start(note, plan.curves.data(), heldSec);
        return;
    }
    if (percussion_)
    {
        triggerDrum(note);
        return;
    }

    const auto* curves = plan.curves.data();
    if (!strings_.empty())
    {
        strings_[static_cast<std::size_t>(note.stringIndex) % strings_.size()].start(note, curves, instrument_->string);
        return;
    }

    const auto pair = static_cast<std::size_t>(note.stringIndex) * 2 % tones_.size();
    auto* current = &tones_[pair];
    auto* other = &tones_[pair + 1];
    if (other->isActive() && !other->isReleased())
        std::swap(current, other);
    if (note.attack == Attack::pick && current->isActive())
    {
        current->release();
        current = other;
    }
    current->start(note, curves, instrument_->tone);
    if (heldSec > 0.0)
        current->skipAhead(heldSec);
}

void TrackSynth::triggerDrum(const NoteEvent& note)
{
    const auto& patch = drumPatchFor(static_cast<int>(note.pitch));
    DrumVoice* quietest = &drums_.front();
    for (auto& voice : drums_)
    {
        if (patch.chokeGroup != 0 && voice.isActive() && voice.chokeGroup() == patch.chokeGroup)
            voice.choke();
        if (!voice.isActive())
            quietest = &voice;
        else if (quietest->isActive() && voice.level() < quietest->level())
            quietest = &voice;
    }
    quietest->start(patch, note.velocity);
}

void TrackSynth::begin(const TrackEvents& plan, bool audible, bool rolling, double songSec)
{
    if (audible)
    {
        left_.fill(0.0f);
        right_.fill(0.0f);
    }
    if (audible == audible_)
        return;
    audible_ = audible;
    if (!audible)
        silence();
    else if (rolling)
        jump(plan, songSec);
}

void TrackSynth::renderVoices(int offset, int frames, double secPerFrame)
{
    if (frames <= 0)
        return;
    auto* left = left_.data() + offset;
    if (sampled_ != nullptr)
        sampled_->render(left, right_.data() + offset, frames, secPerFrame);
    for (auto& voice : strings_)
        voice.render(left, frames, secPerFrame);
    for (auto& voice : tones_)
        voice.render(left, frames, secPerFrame);
    for (auto& voice : drums_)
        voice.render(left, right_.data() + offset, frames);
}

void TrackSynth::render(const TrackEvents& plan, const PlaySpan& span)
{
    auto done = 0;
    while (span.rolling && cursor_ < plan.notes.size())
    {
        const auto& note = plan.notes[cursor_];
        if (note.startSec >= span.endSec)
            break;
        const auto frame = span.frameOf(note.startSec);
        if (frame >= span.frames)
            break;
        ++cursor_;
        if (!audible_)
            continue;
        renderVoices(span.offset + done, frame - done, span.secPerFrame);
        done = std::max(done, frame);
        trigger(plan, note, 0.0);
    }
    renderVoices(span.offset + done, span.frames - done, span.secPerFrame);
}

bool TrackSynth::finish(int frames)
{
    if (!audible_)
        return false;
    const auto active = [](const auto& voices)
    {
        return std::any_of(voices.begin(), voices.end(), [](const auto& voice) { return voice.isActive(); });
    };
    if (active(strings_) || active(tones_) || active(drums_) || (sampled_ != nullptr && sampled_->isActive()))
        silentFrames_ = 0;
    else if (silentFrames_ < silentAfter_)
        silentFrames_ += frames; // lets the filters behind the strings settle
    else
        return false;

    if (!strings_.empty())
        amp_.process(left_.data(), frames);
    return true;
}

} // namespace toanjam
