#pragma once

#include <algorithm>
#include <cmath>

#if defined(_M_X64) || defined(__SSE2__)
 #include <emmintrin.h>
 #define TOANJAM_FX_SSE2 1
#endif

namespace toanjam::fx
{

// A left and a right sample worked on together, at the price of one.
class Pair
{
public:
    Pair() : Pair(0.0) {}

#if TOANJAM_FX_SSE2
    Pair(double both) : v_(_mm_set1_pd(both)) {}
    Pair(double left, double right) : v_(_mm_set_pd(right, left)) {}

    double left() const { return _mm_cvtsd_f64(v_); }
    double right() const { return _mm_cvtsd_f64(_mm_unpackhi_pd(v_, v_)); }

    friend Pair operator+(Pair a, Pair b) { return _mm_add_pd(a.v_, b.v_); }
    friend Pair operator-(Pair a, Pair b) { return _mm_sub_pd(a.v_, b.v_); }
    friend Pair operator*(Pair a, Pair b) { return _mm_mul_pd(a.v_, b.v_); }
    friend Pair operator/(Pair a, Pair b) { return _mm_div_pd(a.v_, b.v_); }
    friend Pair min(Pair a, Pair b) { return _mm_min_pd(a.v_, b.v_); }
    friend Pair max(Pair a, Pair b) { return _mm_max_pd(a.v_, b.v_); }

private:
    Pair(__m128d v) : v_(v) {}

    __m128d v_;
#else
    Pair(double both) : l_(both), r_(both) {}
    Pair(double left, double right) : l_(left), r_(right) {}

    double left() const { return l_; }
    double right() const { return r_; }

    friend Pair operator+(Pair a, Pair b) { return { a.l_ + b.l_, a.r_ + b.r_ }; }
    friend Pair operator-(Pair a, Pair b) { return { a.l_ - b.l_, a.r_ - b.r_ }; }
    friend Pair operator*(Pair a, Pair b) { return { a.l_ * b.l_, a.r_ * b.r_ }; }
    friend Pair operator/(Pair a, Pair b) { return { a.l_ / b.l_, a.r_ / b.r_ }; }
    friend Pair min(Pair a, Pair b) { return { std::min(a.l_, b.l_), std::min(a.r_, b.r_) }; }
    friend Pair max(Pair a, Pair b) { return { std::max(a.l_, b.l_), std::max(a.r_, b.r_) }; }

private:
    double l_, r_;
#endif

public:
    Pair& operator+=(Pair other) { return *this = *this + other; }
    Pair& operator-=(Pair other) { return *this = *this - other; }
    Pair& operator*=(Pair other) { return *this = *this * other; }

    friend Pair clamp(Pair x, double limit) { return min(max(x, -limit), limit); }
    double mean() const { return 0.5 * (left() + right()); }
    double peak() const { return std::max(std::abs(left()), std::abs(right())); }
    Pair swapped() const { return { right(), left() }; }
};

} // namespace toanjam::fx
