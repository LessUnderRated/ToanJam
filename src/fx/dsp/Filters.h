#pragma once

#include <cmath>
#include <numbers>

#include "fx/dsp/Pair.h"

namespace toanjam::fx
{

inline double fromDb(double db) { return std::pow(10.0, db * 0.05); }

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
// Integrated SVF". It stays quiet and stable while its settings move.
class Svf
{
public:
    void lowPass(double sampleRate, double hz, double q = 0.7071)
    {
        tune(warp(sampleRate, hz), 1.0 / q);
        mix(0.0, 0.0, 1.0);
    }

    void highPass(double sampleRate, double hz, double q = 0.7071)
    {
        tune(warp(sampleRate, hz), 1.0 / q);
        mix(1.0, -1.0 / q, -1.0);
    }

    void bell(double sampleRate, double hz, double q, double db)
    {
        const auto a = std::pow(10.0, db / 40.0);
        const auto k = 1.0 / (q * a);
        tune(warp(sampleRate, hz), k);
        mix(1.0, k * (a * a - 1.0), 0.0);
    }

    void lowShelf(double sampleRate, double hz, double db, double q = 0.7071)
    {
        const auto a = std::pow(10.0, db / 40.0);
        tune(warp(sampleRate, hz) / std::sqrt(a), 1.0 / q);
        mix(1.0, (a - 1.0) / q, a * a - 1.0);
    }

    void highShelf(double sampleRate, double hz, double db, double q = 0.7071)
    {
        const auto a = std::pow(10.0, db / 40.0);
        tune(warp(sampleRate, hz) * std::sqrt(a), 1.0 / q);
        mix(a * a, (1.0 - a) * a / q, 1.0 - a * a);
    }

    void reset() { s1_ = s2_ = 0.0; }

    Pair process(Pair x)
    {
        const auto v3 = x - s2_;
        const auto v1 = a1_ * s1_ + a2_ * v3;
        const auto v2 = s2_ + a2_ * s1_ + a3_ * v3;
        s1_ = v1 + v1 - s1_;
        s2_ = v2 + v2 - s2_;
        return m0_ * x + m1_ * v1 + m2_ * v2;
    }

    void process(Pair* samples, int count)
    {
        for (int i = 0; i < count; ++i)
            samples[i] = process(samples[i]);
    }

private:
    static double warp(double sampleRate, double hz)
    {
        return std::tan(std::numbers::pi * std::min(hz / sampleRate, 0.49));
    }

    void tune(double g, double k)
    {
        const auto a1 = 1.0 / (1.0 + g * (g + k));
        a1_ = a1;
        a2_ = g * a1;
        a3_ = g * g * a1;
    }

    void mix(double m0, double m1, double m2)
    {
        m0_ = m0;
        m1_ = m1;
        m2_ = m2;
    }

    Pair a1_ = 1.0, a2_, a3_;
    Pair m0_ = 1.0, m1_, m2_;
    Pair s1_, s2_;
};

} // namespace toanjam::fx
