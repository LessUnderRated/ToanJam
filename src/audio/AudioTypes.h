#pragma once

#include <array>
#include <cstddef>

namespace toanjam
{

constexpr int kMaxScoreTracks = 64; // later tracks are silent

// Mixer strips. Score tracks follow at ChannelId::track(i).
struct ChannelId
{
    enum Fixed { master, metronome, backing, playAlong, pluginHost, firstTrack };
    int value = master;

    ChannelId() = default;
    ChannelId(Fixed fixed) : value(fixed) {}
    static ChannelId track(std::size_t index)
    {
        ChannelId id;
        id.value = firstTrack + static_cast<int>(index);
        return id;
    }
    bool operator==(const ChannelId&) const = default;
};

constexpr int kNumStrips = ChannelId::firstTrack + kMaxScoreTracks;

struct ChannelState
{
    float gain = 1.0f; // linear, 0-1.5
    float pan = 0.0f;  // -1 left, 1 right
    bool muted = false;
    bool solo = false;
};

struct LoopRegion
{
    double startSec = 0.0;
    double endSec = 0.0;
    bool enabled = false;

    bool isActive() const { return enabled && endSec > startSec + 0.05; }
};

// Raises the playback rate each time the loop comes round.
struct SpeedTrainer
{
    bool enabled = false;
    double startRate = 0.6;
    double targetRate = 1.0;
    double step = 0.05;
    int repeatsPerStep = 1;
};

// Low shelf, three bells and a high shelf on the backing track. Flat is a true bypass.
struct BackingEq
{
    static constexpr int bandCount = 5;
    static constexpr std::array<float, bandCount> frequencies { 80.0f, 250.0f, 1000.0f, 3500.0f, 10000.0f };

    std::array<float, bandCount> gainDb {}; // -15 to 15
};

// Which side of the open input pair the play-along channel listens to. One side alone is
// heard in the centre.
enum class InputSide
{
    left,
    right,
    both
};

} // namespace toanjam
