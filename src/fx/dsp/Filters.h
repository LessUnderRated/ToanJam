#pragma once

#include <array>
#include <cmath>
#include <numbers>

#include "fx/dsp/Pair.h"

namespace toanjam::fx
{

inline double fromDb(double db) { return std::pow(10.0, db * 0.05); }

// Gain in decibels at a frequency of the analogue filters that Svf follows, for drawing.
double bellDbAt(double hz, double centreHz, double q, double db);
double lowShelfDbAt(double hz, double cornerHz, double db);
double highShelfDbAt(double hz, double cornerHz, double db);
double lowPassDbAt(double hz, double cornerHz); // second order; a high pass is its mirror image

// First order low pass; the high pass is what it leaves behind.
class OnePole
{
public:
    void set(double sampleRate, double hz) { a_ = 1.0 - std::exp(-2.0 * std::numbers::pi * std::min(hz, sampleRate * 0.49) / sampleRate); }
    void reset() { y_ = 0.0; }

    Pair lowPass(Pair x) { return y_ += a_ * (x - y_); }
    Pair highPass(Pair x) { return x - lowPass(x); }

private:
    Pair a_ = 1.0;
    Pair y_;
};

// Second order state variable filter after Andrew Simper (Cytomic), "Linear Trapezoidal
// Integrated SVF". A new setting is reached in a straight line over `frames` samples, or at
// once with 0, so a moving knob makes no steps.
class Svf
{
public:
    void lowPass(double sampleRate, double hz, int frames = 0, double q = 0.7071)
    {
        aim(warp(sampleRate, hz), 1.0 / q, { 0.0, 0.0, 1.0 }, frames);
    }

    void highPass(double sampleRate, double hz, int frames = 0, double q = 0.7071)
    {
        aim(warp(sampleRate, hz), 1.0 / q, { 1.0, -1.0 / q, -1.0 }, frames);
    }

    void bell(double sampleRate, double hz, double q, double db, int frames = 0)
    {
        const auto a = std::pow(10.0, db / 40.0);
        const auto k = 1.0 / (q * a);
        aim(warp(sampleRate, hz), k, { 1.0, k * (a * a - 1.0), 0.0 }, frames);
    }

    void lowShelf(double sampleRate, double hz, double db, int frames = 0)
    {
        const auto a = std::pow(10.0, db / 40.0);
        aim(warp(sampleRate, hz) / std::sqrt(a), kShelf, { 1.0, (a - 1.0) * kShelf, a * a - 1.0 }, frames);
    }

    void highShelf(double sampleRate, double hz, double db, int frames = 0)
    {
        const auto a = std::pow(10.0, db / 40.0);
        aim(warp(sampleRate, hz) * std::sqrt(a), kShelf, { a * a, (1.0 - a) * a * kShelf, 1.0 - a * a }, frames);
    }

    void reset() { s1_ = s2_ = 0.0; }

    void process(Pair* samples, int count)
    {
        const auto moving = std::min(count, left_);
        for (int i = 0; i < moving; ++i)
        {
            for (std::size_t c = 0; c < now_.size(); ++c)
                now_[c] += slope_[c];
            samples[i] = next(samples[i]);
        }
        left_ -= moving;
        for (int i = moving; i < count; ++i)
            samples[i] = next(samples[i]);
    }

private:
    static constexpr double kShelf = 1.0 / 0.7071;

    static double warp(double sampleRate, double hz) { return std::tan(std::numbers::pi * std::min(hz / sampleRate, 0.49)); }

    void aim(double g, double k, const std::array<double, 3>& mix, int frames)
    {
        const auto a = 1.0 / (1.0 + g * (g + k));
        const std::array<Pair, 6> target { a, g * a, g * g * a, mix[0], mix[1], mix[2] };
        left_ = frames;
        if (frames == 0)
            now_ = target;
        else
            for (std::size_t c = 0; c < target.size(); ++c)
                slope_[c] = (target[c] - now_[c]) * (1.0 / frames);
    }

    Pair next(Pair x)
    {
        const auto v3 = x - s2_;
        const auto v1 = now_[0] * s1_ + now_[1] * v3;
        const auto v2 = s2_ + now_[1] * s1_ + now_[2] * v3;
        s1_ = v1 + v1 - s1_;
        s2_ = v2 + v2 - s2_;
        return now_[3] * x + now_[4] * v1 + now_[5] * v2;
    }

    std::array<Pair, 6> now_ { 1.0, 0.0, 0.0, 1.0, 0.0, 0.0 }; // three of the filter, then the mix of its outputs
    std::array<Pair, 6> slope_ {};
    int left_ = 0;
    Pair s1_, s2_;
};

} // namespace toanjam::fx
