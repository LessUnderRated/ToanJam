#pragma once

#include <array>
#include <vector>

#include "fx/dsp/Unit.h"

namespace toanjam::fx
{

// Doubles the rate and halves it again with a polyphase half-band filter made of allpasses,
// after Laurent de Soras' HIIR and juce::dsp::FilterDesign. It adds a few samples of delay
// where a linear-phase filter would add dozens.
class RateDoubler
{
public:
    void prepare(double highRate, double passBandHz);
    void reset();
    double delay() const { return delay_; } // of one pass at low frequencies, in samples at the high rate

    void up(const Pair* low, Pair* high, int lowCount);
    void down(const Pair* high, Pair* low, int lowCount);

private:
    static constexpr int kMaxStages = 6;

    struct Branch
    {
        int stages = 0;
        std::array<double, kMaxStages> coefficients {};
        std::array<Pair, kMaxStages> x {}, y {};

        Pair process(Pair sample)
        {
            for (int i = 0; i < stages; ++i)
            {
                const auto s = static_cast<std::size_t>(i);
                const auto out = x[s] + coefficients[s] * (sample - y[s]);
                x[s] = sample;
                y[s] = out;
                sample = out;
            }
            return sample;
        }
    };

    std::array<Branch, 2> up_, down_;
    double delay_ = 0.0;
};

// Runs a distorting process fast enough that the overtones it makes do not fold back into the
// audible range: about 350-400 kHz inside, whatever the sound card runs at.
class Oversampler
{
public:
    void prepare(const Clock& clock);
    void reset();

    int factor() const { return 1 << stages_; }
    double highRate() const { return highRate_; }
    // What the filters add there and back at guitar frequencies, in samples at the outer rate.
    double delay() const;

    // process(Pair* samples, int count) sees the signal at the high rate.
    template <typename Process>
    void run(Pair* samples, int count, Process&& process)
    {
        const Pair* source = samples;
        for (int i = 0; i < stages_; ++i)
        {
            auto& buffer = buffers_[static_cast<std::size_t>(i)];
            bands_[static_cast<std::size_t>(i)].up(source, buffer.data(), count << i);
            source = buffer.data();
        }
        process(buffers_[static_cast<std::size_t>(stages_ - 1)].data(), count << stages_);
        for (int i = stages_ - 1; i >= 0; --i)
            bands_[static_cast<std::size_t>(i)].down(buffers_[static_cast<std::size_t>(i)].data(),
                                                     i > 0 ? buffers_[static_cast<std::size_t>(i - 1)].data() : samples, count << i);
    }

private:
    static constexpr int kMaxStages = 3;

    int stages_ = kMaxStages;
    double highRate_ = 0.0;
    std::array<RateDoubler, kMaxStages> bands_;
    std::array<std::vector<Pair>, kMaxStages> buffers_;
};

} // namespace toanjam::fx
