#include "score/PlayOrder.h"

#include <algorithm>
#include <bit>

namespace toanjam
{

namespace
{

constexpr int kMaxPasses = 32;                    // one per alternate ending bit
constexpr std::size_t kMaxPlayedMeasures = 20000; // stops nested repeats in a damaged file

struct Repeat
{
    int first = 0;
    int last = 0; // includes the final ending, which often has no closing sign
    int passes = 1;
};

class PlayOrder
{
public:
    explicit PlayOrder(const std::vector<MeasureHeader>& measures) : measures_(measures)
    {
        findEndings();
        findRepeats();
        play({ 0, count() - 1, 1 }, 0, true);
    }

    std::vector<int> take() { return std::move(order_); }

private:
    int count() const { return static_cast<int>(measures_.size()); }
    const MeasureHeader& at(int index) const { return measures_[static_cast<std::size_t>(index)]; }

    // Only the first measure of an ending has to be marked; the mark lasts to the closing sign.
    void findEndings()
    {
        std::uint32_t current = 0;
        for (const auto& measure : measures_)
        {
            if (measure.alternateEndings != 0)
                current = measure.alternateEndings;
            else if (measure.repeatOpen)
                current = 0;
            endings_.push_back(current);
            if (measure.repeatCloseCount > 0)
                current = 0;
        }
    }

    void findRepeats()
    {
        std::vector<Repeat> open;
        auto implicitStart = 0; // a closing sign without an opening one goes back to here
        for (int i = 0; i < count(); ++i)
        {
            if (at(i).repeatOpen)
                open.push_back({ i, i, 1 });
            if (at(i).repeatCloseCount <= 0)
                continue;

            if (open.empty())
                open.push_back({ implicitStart, i, 1 });
            auto& repeat = open.back();
            repeat.last = i;
            repeat.passes = std::max(repeat.passes, at(i).repeatCloseCount);
            if (endings_[static_cast<std::size_t>(i)] != 0 && startsEnding(i + 1))
            {
                if (endingHasClose(i + 1))
                    continue;
                repeat.last = endOfMarks(i + 1);
            }

            for (int m = repeat.first; m <= repeat.last; ++m)
                repeat.passes = std::max(repeat.passes, static_cast<int>(std::bit_width(at(m).alternateEndings)));
            repeat.passes = std::min(repeat.passes, kMaxPasses);
            implicitStart = repeat.last + 1;
            repeats_.push_back(repeat);
            open.pop_back();
        }
    }

    bool startsEnding(int index) const
    {
        return index < count() && at(index).alternateEndings != 0 && !at(index).repeatOpen;
    }

    bool endingHasClose(int index) const
    {
        for (int i = index; i < count(); ++i)
        {
            if (i > index && (at(i).repeatOpen || startsEnding(i)) && at(i).alternateEndings != at(index).alternateEndings)
                return false;
            if (at(i).repeatCloseCount > 0)
                return true;
        }
        return false;
    }

    int endOfMarks(int index) const
    {
        auto last = index;
        while (startsEnding(last + 1) && at(last + 1).alternateEndings == at(index).alternateEndings)
            ++last;
        return last;
    }

    void play(const Repeat& range, int pass, bool wholeScore)
    {
        for (int i = range.first; i <= range.last && order_.size() < kMaxPlayedMeasures;)
        {
            const auto ending = wholeScore ? 0u : endings_[static_cast<std::size_t>(i)];
            if (ending != 0 && (ending >> pass & 1u) == 0)
            {
                ++i;
                continue;
            }

            const auto inner = std::find_if(repeats_.begin(), repeats_.end(), [&](const Repeat& r)
            {
                return r.first == i && r.last <= range.last && (wholeScore || r.last < range.last || r.first > range.first);
            });
            if (inner == repeats_.end())
            {
                order_.push_back(i++);
                continue;
            }
            for (int innerPass = 0; innerPass < inner->passes; ++innerPass)
                play(*inner, innerPass, false);
            i = inner->last + 1;
        }
    }

    const std::vector<MeasureHeader>& measures_;
    std::vector<std::uint32_t> endings_;
    std::vector<Repeat> repeats_;
    std::vector<int> order_;
};

} // namespace

std::vector<int> playOrder(const std::vector<MeasureHeader>& measures)
{
    return PlayOrder(measures).take();
}

} // namespace toanjam
