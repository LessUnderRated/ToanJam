#include "fx/dsp/Convolver.h"

namespace toanjam::fx
{

static_assert((1 << 7) == 2 * Impulse::kPart);

Impulse::Impulse(const std::vector<float>& taps)
{
    const auto count = static_cast<int>(taps.size());
    parts_ = juce::jmax(0, (count - 1) / kPart);
    head_.assign(static_cast<std::size_t>(kPart), 0.0);
    for (int i = 0; i < juce::jmin(count, kPart); ++i)
        head_[static_cast<std::size_t>(i)] = taps[static_cast<std::size_t>(i)];

    const juce::dsp::FFT fft(7);
    spectra_.resize(static_cast<std::size_t>(parts_ * 2 * kPart));
    std::vector<std::complex<float>> block(static_cast<std::size_t>(2 * kPart));
    for (int part = 0; part < parts_; ++part)
    {
        std::fill(block.begin(), block.end(), std::complex<float>());
        const auto start = (part + 1) * kPart;
        for (int i = 0; i < juce::jmin(kPart, count - start); ++i)
            block[static_cast<std::size_t>(i)] = taps[static_cast<std::size_t>(start + i)];
        fft.perform(block.data(), spectra_.data() + part * 2 * kPart, false);
    }
}

void Convolver::prepare(int maxParts)
{
    maxParts_ = juce::jmax(1, maxParts);
    recent_.assign(static_cast<std::size_t>(2 * kPart), {});
    input_.assign(static_cast<std::size_t>(kSize), {});
    history_.assign(static_cast<std::size_t>(maxParts_ * kSize), {});
    sum_.assign(static_cast<std::size_t>(kSize), {});
    tail_.assign(static_cast<std::size_t>(kSize), {});
    reset();
}

void Convolver::reset()
{
    std::fill(recent_.begin(), recent_.end(), Pair());
    std::fill(input_.begin(), input_.end(), Complex());
    std::fill(tail_.begin(), tail_.end(), Complex());
    filled_ = newest_ = known_ = 0;
}

void Convolver::process(Pair* samples, int count)
{
    if (impulse_ == nullptr)
        return;
    const auto* head = impulse_->head().data();
    for (int i = 0; i < count; ++i)
    {
        const auto x = samples[i];
        // Newest first, so tap 0 meets the newest sample.
        const auto at = kPart - 1 - filled_;
        recent_[static_cast<std::size_t>(at)] = recent_[static_cast<std::size_t>(at + kPart)] = x;
        const auto* past = recent_.data() + at;

        Pair a, b, c, d;
        for (int tap = 0; tap < kPart; tap += 4)
        {
            a += head[tap] * past[tap];
            b += head[tap + 1] * past[tap + 1];
            c += head[tap + 2] * past[tap + 2];
            d += head[tap + 3] * past[tap + 3];
        }

        const auto f = static_cast<std::size_t>(filled_);
        input_[f + kPart] = { static_cast<float>(x.left()), static_cast<float>(x.right()) };
        const auto late = tail_[f + kPart];
        samples[i] = a + b + c + d + Pair(late.real(), late.imag());
        if (++filled_ == kPart)
            finishBlock();
    }
}

void Convolver::finishBlock()
{
    filled_ = 0;
    const auto parts = juce::jmin(impulse_->parts(), maxParts_);
    if (parts == 0)
        return;
    newest_ = newest_ == 0 ? maxParts_ - 1 : newest_ - 1;
    known_ = juce::jmin(known_ + 1, parts);
    fft_.perform(input_.data(), history_.data() + newest_ * kSize, false);
    std::copy(input_.begin() + kPart, input_.end(), input_.begin());

    std::fill(sum_.begin(), sum_.end(), Complex());
    auto* sum = reinterpret_cast<float*>(sum_.data());
    for (int part = 0; part < known_; ++part)
    {
        const auto slot = (newest_ + part) % maxParts_;
        const auto* x = reinterpret_cast<const float*>(history_.data() + slot * kSize);
        const auto* h = reinterpret_cast<const float*>(impulse_->spectrum(part));
        for (int i = 0; i < 2 * kSize; i += 2)
        {
            sum[i] += x[i] * h[i] - x[i + 1] * h[i + 1];
            sum[i + 1] += x[i] * h[i + 1] + x[i + 1] * h[i];
        }
    }
    fft_.perform(sum_.data(), tail_.data(), true);
}

} // namespace toanjam::fx
