#pragma once

#include <complex>
#include <memory>
#include <vector>

#include "fx/dsp/Unit.h"

namespace toanjam::fx
{

// An impulse response made ready for Convolver. Never changes once built, so any number of
// convolvers can share it.
class Impulse
{
public:
    static constexpr int kPart = 64;

    explicit Impulse(const std::vector<float>& taps);

    int parts() const { return parts_; } // after the first one, which is kept as plain taps
    const std::vector<double>& head() const { return head_; }
    const std::complex<float>* spectrum(int part) const { return spectra_.data() + part * 2 * kPart; }

private:
    int parts_ = 0;
    std::vector<double> head_;
    std::vector<std::complex<float>> spectra_;
};

// Convolution without delay: the first taps are done sample by sample, the rest in blocks with
// the FFT. Left and right travel as the real and imaginary part of one signal, since the
// impulse response is the same for both.
class Convolver
{
public:
    void prepare(int maxParts);
    void reset();
    void setImpulse(const Impulse* impulse) { impulse_ = impulse; } // follow with reset()

    void process(Pair* samples, int count);

private:
    static constexpr int kPart = Impulse::kPart;
    static constexpr int kSize = 2 * kPart;
    using Complex = std::complex<float>;

    void finishBlock();

    const Impulse* impulse_ = nullptr;
    juce::dsp::FFT fft_ { 7 };
    int maxParts_ = 0;

    std::vector<Pair> recent_;    // the last taps, written twice so they can be read in one run
    std::vector<Complex> input_;  // the block before and the block being filled
    std::vector<Complex> history_; // spectra of past blocks, newest at newest_
    std::vector<Complex> sum_;
    std::vector<Complex> tail_;   // what past blocks add to the current one
    int filled_ = 0;              // of the current block
    int newest_ = 0;
    int known_ = 0;               // blocks since reset
};

} // namespace toanjam::fx
