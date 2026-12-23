#pragma once

#include <algorithm>
#include <cmath>

namespace toanjam
{

// Second order filter after the RBJ audio EQ cookbook, transposed direct form II.
class Biquad
{
public:
    struct Coefficients { float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f; };

    static Coefficients lowPass(double sampleRate, double hz, double q = 0.7071)
    {
        const Angle a(sampleRate, hz, q);
        return normalised((1.0 - a.cos) * 0.5, 1.0 - a.cos, (1.0 - a.cos) * 0.5, 1.0 + a.alpha, -2.0 * a.cos, 1.0 - a.alpha);
    }

    static Coefficients highPass(double sampleRate, double hz, double q = 0.7071)
    {
        const Angle a(sampleRate, hz, q);
        return normalised((1.0 + a.cos) * 0.5, -1.0 - a.cos, (1.0 + a.cos) * 0.5, 1.0 + a.alpha, -2.0 * a.cos, 1.0 - a.alpha);
    }

    static Coefficients bandPass(double sampleRate, double hz, double q)
    {
        const Angle a(sampleRate, hz, q);
        return normalised(a.alpha, 0.0, -a.alpha, 1.0 + a.alpha, -2.0 * a.cos, 1.0 - a.alpha);
    }

    static Coefficients peak(double sampleRate, double hz, double q, double gainDb)
    {
        const Angle a(sampleRate, hz, q);
        const auto g = std::pow(10.0, gainDb / 40.0);
        return normalised(1.0 + a.alpha * g, -2.0 * a.cos, 1.0 - a.alpha * g, 1.0 + a.alpha / g, -2.0 * a.cos, 1.0 - a.alpha / g);
    }

    static Coefficients lowShelf(double sampleRate, double hz, double gainDb) { return shelf(sampleRate, hz, gainDb, 1.0); }
    static Coefficients highShelf(double sampleRate, double hz, double gainDb) { return shelf(sampleRate, hz, gainDb, -1.0); }

    void set(const Coefficients& coefficients) { c_ = coefficients; }
    void reset() { s1_ = s2_ = 0.0f; }

    float process(float x)
    {
        const auto y = c_.b0 * x + s1_;
        s1_ = c_.b1 * x - c_.a1 * y + s2_;
        s2_ = c_.b2 * x - c_.a2 * y;
        return y;
    }

    void process(float* samples, int count)
    {
        for (int i = 0; i < count; ++i)
            samples[i] = process(samples[i]);
    }

private:
    struct Angle
    {
        Angle(double sampleRate, double hz, double q)
        {
            const auto w = 6.283185307179586 * std::clamp(hz / sampleRate, 1.0e-5, 0.49);
            cos = std::cos(w);
            alpha = std::sin(w) / (2.0 * q);
        }
        double cos, alpha;
    };

    static Coefficients normalised(double b0, double b1, double b2, double a0, double a1, double a2)
    {
        return { static_cast<float>(b0 / a0), static_cast<float>(b1 / a0), static_cast<float>(b2 / a0),
                 static_cast<float>(a1 / a0), static_cast<float>(a2 / a0) };
    }

    // sign is 1 for a low shelf and -1 for a high shelf, which mirrors it.
    static Coefficients shelf(double sampleRate, double hz, double gainDb, double sign)
    {
        const Angle a(sampleRate, hz, 0.7071);
        const auto g = std::pow(10.0, gainDb / 40.0);
        const auto root = 2.0 * std::sqrt(g) * a.alpha;
        const auto c = sign * a.cos;
        return normalised(g * ((g + 1.0) - (g - 1.0) * c + root), sign * 2.0 * g * ((g - 1.0) - (g + 1.0) * c),
                          g * ((g + 1.0) - (g - 1.0) * c - root), (g + 1.0) + (g - 1.0) * c + root,
                          sign * -2.0 * ((g - 1.0) + (g + 1.0) * c), (g + 1.0) + (g - 1.0) * c - root);
    }

    Coefficients c_;
    float s1_ = 0.0f;
    float s2_ = 0.0f;
};

} // namespace toanjam
