#include "theory/Voicings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <utility>

namespace toanjam::theory
{

namespace
{
constexpr std::size_t kMaxStrings = 12;

// Frets are wider apart near the nut, so the hand covers fewer of them there.
int reachFrom(int fret)
{
    return fret < 5 ? 3 : 4;
}

// One finger press: a single string or a barre.
struct Press
{
    int fret = 0;
    int fromString = 0;
    int toString = 0;
    bool barre = false;
};

// The search tries many thousand shapes, so this stays off the heap.
struct Presses
{
    std::array<Press, 4> items {};
    int count = 0;

    // False once the hand has run out of fingers.
    bool add(const Press& press)
    {
        if (count == static_cast<int>(items.size()))
            return false;
        items[static_cast<std::size_t>(count++)] = press;
        return true;
    }
};

// Picks increasing finger numbers for presses ordered by fret.
struct FingerChoice
{
    std::array<int, 4> fingers {};
    double cost = 1.0e9;
};

FingerChoice chooseFingers(const Presses& presses)
{
    FingerChoice best;
    const auto count = presses.count;
    const auto lowest = presses.items.front().fret;

    for (unsigned mask = 1; mask < 16; ++mask)
    {
        FingerChoice choice;
        auto used = 0;
        for (int finger = 1; finger <= 4; ++finger)
            if ((mask >> (finger - 1)) & 1u)
            {
                if (used < count)
                    choice.fingers[static_cast<std::size_t>(used)] = finger;
                ++used;
            }
        if (used != count)
            continue;

        auto playable = true;
        choice.cost = 0.0;
        for (int i = 0; i < count; ++i)
        {
            const auto& press = presses.items[static_cast<std::size_t>(i)];
            const auto finger = choice.fingers[static_cast<std::size_t>(i)];
            choice.cost += 0.35 * std::abs(finger - 1 - (press.fret - lowest)) + (finger == 4 ? 0.15 : 0.0);
            if (press.barre && finger > 1)
                choice.cost += finger == 3 ? 0.4 : 1.5;
            if (i == 0)
                continue;

            const auto& previous = presses.items[static_cast<std::size_t>(i - 1)];
            const auto gap = press.fret - previous.fret;
            const auto fingersApart = finger - choice.fingers[static_cast<std::size_t>(i - 1)];
            const auto widest = fingersApart + (finger - fingersApart == 1 ? 1 : (press.fret > 7 ? 1 : 0));
            playable = playable && gap <= widest;
            choice.cost += 0.6 * std::max(0, gap - fingersApart);
        }
        if (playable && choice.cost < best.cost)
            best = choice;
    }
    return best;
}

// Neighbouring strings stopped at the same fret.
struct Run
{
    int fret = 0;
    int fromString = 0;
    int toString = 0;
};

// Lowest fret first, then lowest string.
std::span<const Run> findRuns(const std::vector<int>& frets, std::array<Run, kMaxStrings>& storage)
{
    std::size_t count = 0;
    for (int s = 0; s < static_cast<int>(frets.size()); ++s)
    {
        const auto fret = frets[static_cast<std::size_t>(s)];
        if (fret <= 0)
            continue;
        if (count > 0 && storage[count - 1].fret == fret && storage[count - 1].toString == s - 1)
            storage[count - 1].toString = s;
        else
            storage[count++] = { fret, s, s };
    }
    std::sort(storage.begin(), storage.begin() + static_cast<std::ptrdiff_t>(count), [](const Run& a, const Run& b)
    { return a.fret != b.fret ? a.fret < b.fret : a.fromString < b.fromString; });
    return { storage.data(), count };
}
} // namespace

std::optional<Fingering> fingerShape(const std::vector<int>& frets)
{
    if (frets.size() > kMaxStrings)
        return std::nullopt;

    Fingering best;
    best.fingers.assign(frets.size(), 0);
    for (std::size_t s = 0; s < frets.size(); ++s)
        if (frets[s] < 0)
            best.fingers[s] = -1;

    std::array<Run, kMaxStrings> storage;
    const auto runs = findRuns(frets, storage);
    if (runs.empty())
        return best;
    const auto lowest = runs.front().fret;
    const auto span = runs.back().fret - lowest;
    if (span > reachFrom(lowest))
        return std::nullopt;

    auto found = false;
    const auto tryPresses = [&](const Presses& presses)
    {
        const auto choice = chooseFingers(presses);
        auto effort = choice.cost + 0.4 * presses.count + 0.35 * span;
        for (const auto& press : presses.items)
        {
            // Laying a finger flat to save just one other is rarely worth it.
            const auto notes = press.barre ? std::count(frets.begin() + press.fromString, frets.begin() + press.toString + 1, press.fret) : 0;
            effort += press.barre ? (notes > 2 ? 0.6 : 1.2) : 0.0;
        }
        if (choice.cost >= 1.0e9 || (found && effort >= best.effort))
            return;

        found = true;
        best.effort = effort;
        best.barres.clear();
        for (std::size_t i = 0; i < static_cast<std::size_t>(presses.count); ++i)
        {
            const auto& press = presses.items[i];
            for (int s = press.fromString; s <= press.toString; ++s)
                if (frets[static_cast<std::size_t>(s)] == press.fret)
                    best.fingers[static_cast<std::size_t>(s)] = choice.fingers[i];
            if (press.barre)
                best.barres.push_back({ choice.fingers[i], press.fret, press.fromString, press.toString });
        }
    };

    // Every run is held by one flat finger or by separate ones; try each mix.
    const auto tryRuns = [&](const Presses& held, std::size_t firstRun)
    {
        for (unsigned barreMask = 0; barreMask < (1u << (runs.size() - firstRun)); ++barreMask)
        {
            auto presses = held;
            auto valid = true;
            for (std::size_t r = firstRun; r < runs.size() && valid; ++r)
            {
                const auto& run = runs[r];
                if ((barreMask >> (r - firstRun)) & 1u)
                    valid = run.toString > run.fromString && presses.add({ run.fret, run.fromString, run.toString, true });
                else
                    for (int s = run.fromString; s <= run.toString && valid; ++s)
                        valid = presses.add({ run.fret, s, s, false });
            }
            if (valid)
                tryPresses(presses);
        }
    };
    tryRuns({}, 0);

    // The index finger can also lie under higher fretted strings to join runs on its fret.
    const auto lowestRuns = static_cast<std::size_t>(
        std::count_if(runs.begin(), runs.end(), [=](const Run& run) { return run.fret == lowest; }));
    if (lowestRuns > 1)
    {
        const auto from = runs.front().fromString;
        const auto to = runs[lowestRuns - 1].toString;
        if (std::all_of(frets.begin() + from, frets.begin() + to + 1, [=](int fret) { return fret >= lowest; }))
            {
            Presses index;
            index.add({ lowest, from, to, true });
            tryRuns(index, lowestRuns);
        }
    }
    return found ? std::optional(best) : std::nullopt;
}

int Voicing::lowestFret() const
{
    auto lowest = 0;
    for (const auto fret : frets)
        if (fret > 0 && (lowest == 0 || fret < lowest))
            lowest = fret;
    return lowest;
}

int Voicing::highestFret() const
{
    return frets.empty() ? 0 : std::max(0, *std::max_element(frets.begin(), frets.end()));
}

int Voicing::firstDiagramFret() const
{
    return highestFret() <= 4 ? 1 : std::max(1, lowestFret());
}

namespace
{
class VoicingSearch
{
public:
    VoicingSearch(const Chord& chord, const std::vector<int>& openPitches, const VoicingOptions& options)
        : chord_(chord), open_(openPitches), options_(options), strings_(static_cast<int>(openPitches.size())),
          frets_(openPitches.size(), -1)
    {
        for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
            if (chord.intervalOf(pitchClass) || chord.bass == pitchClass)
                tones_[static_cast<std::size_t>(pitchClass)] = true;
        for (const auto interval : chord.type->intervals)
        {
            const auto bit = 1u << pitchClassOf(chord.root.pitchClass() + interval.semitones);
            wanted_ |= bit;
            if (!chord.type->canOmit(interval))
                required_ |= bit;
        }
        powerChord_ = chord.type->intervals.size() < 3;
        fullNotes_ = powerChord_ ? 3 : 5;
    }

    std::vector<Voicing> run()
    {
        for (int base = 0; base <= options_.lastFret; ++base)
        {
            base_ = base;
            top_ = base == 0 ? 0 : std::min(options_.lastFret, base + reachFrom(base));
            place(0, 0u, 0, 0, false);
        }
        return pickVaried();
    }

private:
    void place(int string, unsigned sounding, int notes, int innerMutes, bool usesBase)
    {
        if (string == strings_)
        {
            if ((sounding & required_) == required_ && (base_ == 0 || usesBase))
                keep(sounding, notes, innerMutes);
            return;
        }

        const auto index = static_cast<std::size_t>(string);
        const auto tryFret = [&](int fret)
        {
            const auto pitchClass = pitchClassOf(open_[index] + fret);
            if (!tones_[static_cast<std::size_t>(pitchClass)])
                return;
            if (notes == 0 && chord_.bass && pitchClass != *chord_.bass)
                return;
            // Muted strings only count as inner ones once a higher string sounds again.
            const auto skipped = notes > 0 ? pendingMutes_ : 0;
            if (innerMutes + skipped > 1)
                return;
            frets_[index] = fret;
            const auto pending = std::exchange(pendingMutes_, 0);
            place(string + 1, sounding | (1u << pitchClass), notes + 1, innerMutes + skipped, usesBase || fret == base_);
            pendingMutes_ = pending;
            frets_[index] = -1;
        };

        ++pendingMutes_;
        place(string + 1, sounding, notes, innerMutes, usesBase);
        --pendingMutes_;
        tryFret(0);
        for (int fret = std::max(1, base_); fret <= top_; ++fret)
            tryFret(fret);
    }

    void keep(unsigned sounding, int notes, int innerMutes)
    {
        const auto needed = std::min(3, static_cast<int>(chord_.type->intervals.size()));
        if (notes < needed)
            return;
        const auto fingering = fingerShape(frets_);
        if (!fingering)
            return;

        Voicing voicing { frets_, fingering->fingers, fingering->barres, fingering->effort };
        auto first = -1;
        auto last = -1;
        auto openStrings = 0;
        auto muddy = 0;
        for (int s = 0; s < strings_; ++s)
        {
            const auto fret = frets_[static_cast<std::size_t>(s)];
            if (fret < 0)
                continue;
            const auto pitch = open_[static_cast<std::size_t>(s)] + fret;
            if (last >= 0)
            {
                const auto below = open_[static_cast<std::size_t>(last)] + frets_[static_cast<std::size_t>(last)];
                if (pitch == below)
                    voicing.cost += 1.5; // the same note twice wastes a finger
                muddy += below < 45 && pitch - below < 7 ? 1 : 0;
            }
            first = first < 0 ? s : first;
            last = s;
            openStrings += fret == 0 ? 1 : 0;
        }

        const auto lowest = voicing.lowestFret();
        const auto bassClass = pitchClassOf(open_[static_cast<std::size_t>(first)] + frets_[static_cast<std::size_t>(first)]);
        voicing.cost += 0.22 * std::max(0, lowest - 1);
        voicing.cost += 2.5 * innerMutes;
        voicing.cost += powerChord_ ? 0.0 : 1.1 * (strings_ - 1 - last);
        voicing.cost -= 0.9 * std::min(notes, fullNotes_) + (powerChord_ ? 0.0 : 0.4 * std::max(0, notes - fullNotes_));
        voicing.cost += (sounding & wanted_) == wanted_ ? 0.0 : 1.2;
        voicing.cost += openStrings > 0 && lowest > 4 ? 1.5 + 0.2 * lowest : 0.0;
        voicing.cost += 1.2 * muddy;
        if (!chord_.bass && bassClass != chord_.root.pitchClass())
            voicing.cost += 4.0;
        found_.push_back(std::move(voicing));
    }

    // Best first, but near copies of a shape already listed give way to different ones and
    // shapes that only leave strings out of a listed one are dropped.
    std::vector<Voicing> pickVaried()
    {
        std::vector<Voicing> chosen;
        while (static_cast<int>(chosen.size()) < options_.maxCount && !found_.empty())
        {
            const auto best = std::min_element(found_.begin(), found_.end(),
                                               [](const Voicing& a, const Voicing& b) { return a.cost < b.cost; });
            chosen.push_back(std::move(*best));
            found_.erase(best);

            const auto& listed = chosen.back().frets;
            const auto stringsChanged = [&listed](const Voicing& candidate)
            {
                auto count = 0;
                for (std::size_t s = 0; s < listed.size(); ++s)
                    count += candidate.frets[s] >= 0 && candidate.frets[s] != listed[s] ? 1 : 0;
                return count;
            };
            std::erase_if(found_, [&](const Voicing& candidate) { return stringsChanged(candidate) == 0; });
            for (auto& candidate : found_)
                candidate.cost += stringsChanged(candidate) == 1 ? 1.0 : 0.0;
        }
        return chosen;
    }

    const Chord& chord_;
    const std::vector<int>& open_;
    const VoicingOptions options_;
    const int strings_;
    std::vector<int> frets_;
    std::array<bool, 12> tones_ {};
    unsigned wanted_ = 0;
    unsigned required_ = 0;
    bool powerChord_ = false;
    int fullNotes_ = 5; // more notes than this hardly make a chord sound fuller
    int base_ = 0;
    int top_ = 0;
    int pendingMutes_ = 0;
    std::vector<Voicing> found_;
};
} // namespace

std::vector<Voicing> findVoicings(const Chord& chord, const std::vector<int>& openPitches, const VoicingOptions& options)
{
    if (openPitches.empty() || openPitches.size() > kMaxStrings)
        return {};
    return VoicingSearch(chord, openPitches, options).run();
}

} // namespace toanjam::theory
