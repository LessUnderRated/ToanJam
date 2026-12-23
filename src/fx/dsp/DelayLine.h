#pragma once

#include <vector>

#include "fx/dsp/Unit.h"

namespace toanjam::fx
{

// Remembers the past. Clearing it only forgets how much is known, so it costs nothing however
// long the line is.
class DelayLine
{
public:
    void prepare(int longest)
    {
        frames_.assign(static_cast<std::size_t>(juce::nextPowerOfTwo(longest + 4)), {});
        mask_ = static_cast<int>(frames_.size()) - 1;
        clear();
    }

    void clear() { known_ = 0; }

    void push(Pair x)
    {
        at_ = (at_ + 1) & mask_;
        frames_[static_cast<std::size_t>(at_)] = { static_cast<float>(x.left()), static_cast<float>(x.right()) };
        known_ = juce::jmin(known_ + 1, mask_);
    }

    // What was pushed `ago` pushes back; 1 is the latest.
    Pair read(int ago) const
    {
        const auto frame = frameAt(ago);
        return { frame.left, frame.right };
    }

    // Between samples, with a place of its own for either side. From 2 up.
    Pair read(double agoLeft, double agoRight) const
    {
        return { between(agoLeft, &Frame::left), between(agoRight, &Frame::right) };
    }

private:
    struct Frame
    {
        float left = 0.0f, right = 0.0f;
    };

    Frame frameAt(int ago) const
    {
        return ago <= known_ ? frames_[static_cast<std::size_t>((at_ + 1 - ago) & mask_)] : Frame();
    }

    // Four point Hermite interpolation.
    double between(double ago, float Frame::*side) const
    {
        const auto whole = static_cast<int>(ago);
        const auto t = ago - whole;
        const double before = frameAt(whole - 1).*side, a = frameAt(whole).*side;
        const double b = frameAt(whole + 1).*side, after = frameAt(whole + 2).*side;
        const auto c1 = 0.5 * (b - before);
        const auto c2 = before - 2.5 * a + 2.0 * b - 0.5 * after;
        const auto c3 = 0.5 * (after - before) + 1.5 * (a - b);
        return ((c3 * t + c2) * t + c1) * t + a;
    }

    std::vector<Frame> frames_;
    int mask_ = 0;
    int at_ = 0;
    int known_ = 0;
};

// A place on a delay line that moves by fading from the old place to the new one, so changing
// a delay time neither clicks nor bends the pitch.
class FadingTap
{
public:
    void prepare(const Clock& clock) { step_ = 1.0 / (0.03 * clock.sampleRate); }

    void aim(int ago, bool jump)
    {
        if (jump)
        {
            now_ = ago;
            fade_ = 1.0;
        }
        if (fade_ >= 1.0 && ago != now_)
        {
            next_ = ago;
            fade_ = 0.0;
        }
    }

    Pair read(const DelayLine& line)
    {
        const auto old = line.read(now_);
        if (fade_ >= 1.0)
            return old;
        fade_ += step_;
        const auto result = old + fade_ * (line.read(next_) - old);
        if (fade_ >= 1.0)
            now_ = next_;
        return result;
    }

private:
    double step_ = 1.0;
    double fade_ = 1.0;
    int now_ = 1;
    int next_ = 1;
};

} // namespace toanjam::fx
