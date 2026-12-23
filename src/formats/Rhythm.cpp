#include "formats/Rhythm.h"

#include <algorithm>
#include <array>

namespace toanjam::formats
{

namespace
{
constexpr int kBeat = kTicksPerQuarter;
constexpr int kShortest = kTicksPerQuarter / 16; // a 64th note

constexpr std::array<std::pair<int, int>, 9> kTuplets { {
    { 3, 2 }, { 5, 4 }, { 6, 4 }, { 7, 4 }, { 9, 8 }, { 10, 8 }, { 11, 8 }, { 12, 8 }, { 13, 8 },
} };

int baseTicks(int denominator) { return kTicksPerQuarter * 4 / denominator; }

// Whether one symbol may cover the span without hiding the beat inside it.
bool readsWell(int start, int length, const Duration& duration)
{
    const auto base = baseTicks(duration.denominator);
    if (duration.dots == 0)
        return start % (base / 2) == 0;
    return start % base == 0 || (start + length) % (base * 2) == 0;
}

// Covers a span lying on the 64th note grid.
void splitPlain(int start, int length, std::vector<Duration>& out)
{
    if (const auto whole = exactDuration(length); whole && whole->tupletNotes == 1 && readsWell(start, length, *whole))
    {
        out.push_back(*whole);
        return;
    }
    while (length >= kShortest)
    {
        for (int denominator = 1; denominator <= 64; denominator *= 2)
        {
            const auto base = baseTicks(denominator);
            if (start % base != 0 || base > length)
                continue;
            const auto dotted = base + base / 2 <= length && start % (base * 2) == 0 && denominator < 64;
            const Duration duration { denominator, dotted ? 1 : 0 };
            out.push_back(duration);
            start += duration.ticks();
            length -= duration.ticks();
            break;
        }
    }
}

// Covers a span inside one beat that is divided into sixteenth triplets or finer.
void splitTriplet(int start, int length, std::vector<Duration>& out)
{
    constexpr std::array<int, 4> denominators { 4, 8, 16, 32 };
    if (const auto whole = exactDuration(length);
        whole && whole->dots == 0 && (whole->tupletNotes == 3 || start % (kBeat / 2) == 0))
    {
        out.push_back(*whole);
        return;
    }
    while (length >= Duration { 32, 0, 3, 2 }.ticks())
    {
        for (const auto denominator : denominators)
        {
            const Duration duration { denominator, 0, 3, 2 };
            const auto ticks = duration.ticks();
            if (ticks > length || (start % ticks != 0 && denominator != 32))
                continue;
            out.push_back(duration);
            start += ticks;
            length -= ticks;
            break;
        }
    }
}
} // namespace

Duration makeDuration(int denominator, int dots, int tupletNotes, int tupletSpace)
{
    while (denominator > 64)
    {
        denominator /= 2;
        tupletNotes *= 2;
    }
    return { denominator, dots, tupletNotes, tupletSpace };
}

int voiceTicks(const Voice& voice)
{
    auto total = 0;
    for (const auto& beat : voice.beats)
        total += beat.duration.ticks();
    return total;
}

std::optional<Duration> exactDuration(int ticks)
{
    for (int dots = 0; dots <= 2; ++dots)
        for (int denominator = 1; denominator <= 64; denominator *= 2)
            if (const Duration duration { denominator, dots }; duration.ticks() == ticks)
                return duration;
    for (int dots = 0; dots <= 1; ++dots)
        for (const auto& [notes, space] : kTuplets)
            for (int denominator = 1; denominator <= 64; denominator *= 2)
                if (const Duration duration { denominator, dots, notes, space }; duration.ticks() == ticks)
                    return duration;
    return std::nullopt;
}

std::vector<Duration> durationsFor(int start, int length)
{
    std::vector<Duration> result;
    const auto onPlainGrid = [](int ticks) { return ticks % kShortest == 0; };
    const auto onTripletGrid = [](int ticks) { return ticks % (kBeat / 12) == 0; };

    if (length < kShortest / 2)
        return result;
    if (onPlainGrid(start) && onPlainGrid(length))
    {
        splitPlain(start, length, result);
        return result;
    }

    // Quarter and half note triplets start on a multiple of their own length.
    constexpr int quarterTriplet = kBeat * 2 / 3;
    if (start % quarterTriplet == 0 && (length == quarterTriplet || length == quarterTriplet * 2))
        return { *exactDuration(length) };

    // Neighbouring beats may be divided differently, so each gets symbols of its own.
    for (auto from = start; from < start + length;)
    {
        const auto to = std::min(start + length, (from / kBeat + 1) * kBeat);
        if (onPlainGrid(from) && onPlainGrid(to))
            splitPlain(from, to - from, result);
        else if (onTripletGrid(from) && onTripletGrid(to))
            splitTriplet(from % kBeat, to - from, result);
        else if (const auto exact = exactDuration(to - from))
            result.push_back(*exact);
        else if (to - from >= kShortest / 2)
            splitPlain(0, std::max(1, (to - from + kShortest / 2) / kShortest) * kShortest, result);
        from = to;
    }
    return result;
}

void appendRests(Voice& voice, int start, int length)
{
    for (const auto& duration : durationsFor(start, length))
    {
        Beat rest;
        rest.duration = duration;
        voice.beats.push_back(std::move(rest));
    }
}

Voice joinBeats(std::vector<PlacedBeat> beats, int measureTicks)
{
    Voice voice;
    auto cursor = 0;
    for (auto& placed : beats)
    {
        appendRests(voice, cursor, placed.start - cursor);
        cursor = std::max(cursor, placed.start) + placed.beat.duration.ticks();
        voice.beats.push_back(std::move(placed.beat));
    }
    if (!voice.beats.empty())
        appendRests(voice, cursor, measureTicks - cursor);
    return voice;
}

} // namespace toanjam::formats
