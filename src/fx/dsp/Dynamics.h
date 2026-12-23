#pragma once

#include "fx/dsp/Unit.h"

namespace toanjam::fx
{

// Input trim and noise gate. The gate listens to the guitar itself, so it opens on a pick
// and stays open while a note rings, whatever the effects behind it do.
class InputStage final : public Unit
{
public:
    void prepare(const Clock& clock) override;
    void reset() override;
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

    bool isGateOpen() const { return open_; }

private:
    Clock clock_;
    GainGlide gain_;
    double openAt_ = 0.0;
    double closeAt_ = 0.0;
    double fall_ = 0.0;    // of the level follower, per sample
    double attack_ = 0.0;
    double release_ = 0.0;
    int holdFrames_ = 0;

    double level_ = 0.0;
    double gate_ = 0.0;
    int held_ = 0;
    bool open_ = false;
};

// Feed-forward compressor with a soft knee, after Giannoulis, Massberg and Reiss, "Digital
// Dynamic Range Compressor Design" (JAES 2012). Both sides are turned down together.
class Compressor final : public Unit
{
public:
    void prepare(const Clock& clock) override;
    void reset() override { held_ = reductionDb_ = 0.0; }
    void control(const FxValues& values, bool jump) override;
    void process(Pair* samples, int count) override;

    double reductionDb() const { return reductionDb_; }

private:
    double wantedDb(double levelDb) const;

    Clock clock_;
    Glide threshold_;
    Glide slope_; // 1 - 1 / ratio
    GainGlide level_;
    double attack_ = 0.0;
    double release_ = 0.0;
    double held_ = 0.0;
    double reductionDb_ = 0.0;
};

} // namespace toanjam::fx
