#include "audio/synth/SoundFont.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>

#include "audio/synth/GmProgram.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define TSF_IMPLEMENTATION
#define TSF_STATIC
#define TSF_NO_STDIO
#include "../../../third_party/tinysoundfont/tsf.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace toanjam
{

namespace
{
constexpr int kVoices = 48;
constexpr float kGainDb = -8.0f; // brings a typical bank level with the built-in instruments
constexpr int kControlInterval = 64;
constexpr float kBendRange = 24.0f;
constexpr int kDrumBank = 128;

// Players share their bank through a plain counter.
std::mutex& bankMutex()
{
    static std::mutex mutex;
    return mutex;
}
} // namespace

std::shared_ptr<const SoundFont> SoundFont::load(const juce::File& file)
{
    juce::MemoryBlock data;
    if (!file.loadFileAsData(data) || data.getSize() < 12 || data.getSize() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return nullptr;
    auto* bank = tsf_load_memory(data.getData(), static_cast<int>(data.getSize()));
    return bank != nullptr ? std::shared_ptr<const SoundFont>(new SoundFont(bank, file)) : nullptr;
}

SoundFont::~SoundFont()
{
    const std::lock_guard lock(bankMutex());
    tsf_close(bank_);
}

std::unique_ptr<SoundFontTrack> SoundFontTrack::create(const SoundFont& font, const TrackEvents& shape, double sampleRate)
{
    const std::lock_guard lock(bankMutex());
    if (tsf_get_presetindex(font.bank_, shape.percussion ? kDrumBank : 0, shape.percussion ? 0 : shape.midiProgram) < 0)
        return nullptr;
    auto* player = tsf_copy(font.bank_);
    return player != nullptr ? std::unique_ptr<SoundFontTrack>(new SoundFontTrack(player, shape, sampleRate)) : nullptr;
}

// Claims all memory now; the audio thread only reuses it.
SoundFontTrack::SoundFontTrack(tsf* player, const TrackEvents& shape, double sampleRate)
    : player_(player)
    , percussion_(shape.percussion)
    , sampleRate_(sampleRate)
    , strings_(static_cast<std::size_t>(shape.percussion ? kMaxStrings : shape.stringCount))
{
    tsf_set_output(player_, TSF_STEREO_UNWEAVED, static_cast<int>(sampleRate), kGainDb);
    tsf_set_max_voices(player_, kVoices);
    for (int channel = 0; channel < static_cast<int>(strings_.size()) * 2; ++channel)
    {
        if (percussion_)
            tsf_channel_set_bank_preset(player_, channel, kDrumBank, 0);
        else
            tsf_channel_set_bank_preset(player_, channel, 0, shape.midiProgram);
        tsf_channel_set_pitchrange(player_, channel, kBendRange);
    }
}

SoundFontTrack::~SoundFontTrack()
{
    const std::lock_guard lock(bankMutex());
    tsf_close(player_);
}

void SoundFontTrack::stop(String& string)
{
    if (std::exchange(string.held, false))
        tsf_channel_note_off(player_, string.channel, string.key);
}

void SoundFontTrack::start(const NoteEvent& note, const PitchPoint* curves, double heldSec)
{
    const auto index = static_cast<std::size_t>(note.stringIndex) % strings_.size();
    auto& string = strings_[index];
    const auto sameSound = !percussion_ && string.held && note.attack != Attack::pick;

    const auto has = [&note](Technique technique) { return hasTechnique(note.techniques, technique); };
    string.pitch.start(note, curves, 0.0f);
    string.pitch.advance(heldSec, 0.0);
    string.lengthSec = has(Technique::mute) ? 0.04f : has(Technique::palmMute) ? std::min(note.lengthSec, 0.12f) : note.lengthSec;
    if (percussion_)
        string.lengthSec = std::max(string.lengthSec, 0.3f);
    if (sameSound)
        return;

    // The two channels of a string take turns, so a bend does not tug at the note before it.
    stop(string);
    string.channel = string.channel == static_cast<int>(index) * 2 ? string.channel + 1 : static_cast<int>(index) * 2;
    string.overtone = 12.0f * std::log2(static_cast<float>(note.harmonic));
    string.key = std::clamp(juce::roundToInt(note.pitch + string.overtone), 0, 127);
    string.held = true;
    tsf_channel_set_pitchwheel(player_, string.channel, 8192);
    tsf_channel_note_on(player_, string.channel, string.key, std::min(note.velocity, 1.0f));
}

void SoundFontTrack::releaseAll()
{
    for (auto& string : strings_)
        stop(string);
}

void SoundFontTrack::silence()
{
    for (auto& string : strings_)
        string.held = false;
    for (int channel = 0; channel < static_cast<int>(strings_.size()) * 2; ++channel)
        tsf_channel_sounds_off_all(player_, channel);
}

bool SoundFontTrack::isActive() const
{
    return tsf_active_voice_count(player_) > 0;
}

void SoundFontTrack::render(float* left, float* right, int frames, double songSecPerFrame)
{
    if (!isActive())
        return;
    for (int done = 0; done < frames;)
    {
        const auto count = std::min(kControlInterval, frames - done);
        for (auto& string : strings_)
        {
            if (!string.held)
                continue;
            if (static_cast<float>(string.pitch.songAge()) >= string.lengthSec)
            {
                stop(string);
                continue;
            }
            if (!percussion_)
            {
                const auto bend = string.pitch.pitch() + string.overtone - static_cast<float>(string.key);
                tsf_channel_set_pitchwheel(player_, string.channel,
                                           std::clamp(juce::roundToInt(8192.0f * (1.0f + bend / kBendRange)), 0, 16383));
            }
            string.pitch.advance(songSecPerFrame * count, count / sampleRate_);
        }
        tsf_render_float(player_, scratch_.data(), count, 0);
        for (int i = 0; i < count; ++i)
        {
            left[done + i] += scratch_[static_cast<std::size_t>(i)];
            right[done + i] += scratch_[static_cast<std::size_t>(count + i)];
        }
        done += count;
    }
}

} // namespace toanjam
