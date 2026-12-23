#pragma once

#include <array>
#include <optional>
#include <vector>

namespace toanjam
{

struct TunerReading
{
    int midi = 69;          // the note aimed at
    double targetHz = 440.0;
    double cents = 0.0;     // positive = sharp
    int stringIndex = -1;   // -1 in chromatic mode
};

double pitchToHz(double midi, double referenceHz);

TunerReading readChromatic(double frequencyHz, double referenceHz);
// Against the closest open string, or a chosen one.
TunerReading readString(double frequencyHz, double referenceHz, const std::vector<int>& openPitches,
                        std::optional<int> chosenString);

// Steadies the needle: the median of the last few readings, starting afresh when the note
// changes. A single stray reading is ignored.
class PitchSmoother
{
public:
    double add(double frequencyHz); // returns the steadied frequency
    void reset() { count_ = 0; strays_ = 0; }

private:
    std::array<double, 7> recent_ {};
    int count_ = 0;
    int next_ = 0;
    int strays_ = 0;
};

} // namespace toanjam
