#pragma once

#include <array>

namespace toanjam
{

// Last safety before the speakers. Looks one millisecond ahead so gain is already down when
// a peak arrives; below the ceiling samples pass through untouched, only delayed.
class Limiter
{
public:
    static constexpr float ceiling = 0.97f;

    void prepare(double sampleRate);
    int latencyFrames() const { return lookahead_; }
    void process(float* left, float* right, int frames);

private:
    static constexpr int kMaxLookahead = 256;

    int lookahead_ = 48;
    int index_ = 0;
    int peakHold_ = 0;
    float heldPeak_ = 0.0f;
    float gain_ = 1.0f;
    float attackStep_ = 0.0f;
    float release_ = 0.0f;
    std::array<float, kMaxLookahead> left_ {};
    std::array<float, kMaxLookahead> right_ {};
};

} // namespace toanjam
