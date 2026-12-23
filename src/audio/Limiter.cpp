#include "audio/Limiter.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

void Limiter::prepare(double sampleRate)
{
    lookahead_ = std::clamp(static_cast<int>(sampleRate * 0.001), 16, kMaxLookahead);
    release_ = 1.0f - std::exp(-1.0f / static_cast<float>(sampleRate * 0.08));
    left_.fill(0.0f);
    right_.fill(0.0f);
    index_ = 0;
    peakHold_ = 0;
    heldPeak_ = 0.0f;
    gain_ = 1.0f;
    attackStep_ = 0.0f;
}

void Limiter::process(float* left, float* right, int frames)
{
    for (int i = 0; i < frames; ++i)
    {
        auto l = std::isfinite(left[i]) ? left[i] : 0.0f;
        auto r = std::isfinite(right[i]) ? right[i] : 0.0f;
        const auto peak = std::max(std::abs(l), std::abs(r));

        if (peak >= heldPeak_)
        {
            heldPeak_ = peak;
            peakHold_ = lookahead_;
        }
        else if (--peakHold_ <= 0)
        {
            // The loudest sample has left the delay; the next loudest still in it takes over.
            heldPeak_ = peak;
            for (std::size_t n = 0; n < static_cast<std::size_t>(lookahead_); ++n)
                heldPeak_ = std::max(heldPeak_, std::max(std::abs(left_[n]), std::abs(right_[n])));
            peakHold_ = lookahead_;
        }

        const auto wanted = heldPeak_ > ceiling ? ceiling / heldPeak_ : 1.0f;
        if (wanted < gain_)
        {
            // Reach the new gain just as the peak leaves the delay.
            attackStep_ = std::max(attackStep_, (gain_ - wanted) / static_cast<float>(lookahead_ - 1));
            gain_ = std::max(wanted, gain_ - attackStep_);
        }
        else
        {
            attackStep_ = 0.0f;
            gain_ += (wanted - gain_) * release_;
            if (gain_ > 0.9999f && wanted == 1.0f)
                gain_ = 1.0f;
        }

        const auto at = static_cast<std::size_t>(index_);
        std::swap(l, left_[at]);
        std::swap(r, right_[at]);
        index_ = (index_ + 1) % lookahead_;
        left[i] = std::clamp(l * gain_, -ceiling, ceiling);
        right[i] = std::clamp(r * gain_, -ceiling, ceiling);
    }
}

} // namespace toanjam
