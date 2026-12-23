#include "fx/dsp/Filters.h"

#include <complex>

namespace toanjam::fx
{

namespace
{
double inDb(std::complex<double> response) { return 20.0 * std::log10(std::abs(response) + 1.0e-12); }
} // namespace

double bellDbAt(double hz, double centreHz, double q, double db)
{
    const std::complex<double> s(0.0, hz / centreHz);
    const auto a = std::pow(10.0, db / 40.0);
    return inDb((s * s + s * a / q + 1.0) / (s * s + s / (a * q) + 1.0));
}

double lowShelfDbAt(double hz, double cornerHz, double db)
{
    const std::complex<double> s(0.0, hz / cornerHz);
    const auto a = std::pow(10.0, db / 40.0);
    const auto middle = std::sqrt(2.0 * a) * s;
    return inDb(a * (s * s + middle + a) / (a * s * s + middle + 1.0));
}

double highShelfDbAt(double hz, double cornerHz, double db) { return lowShelfDbAt(cornerHz, hz, db); }

double lowPassDbAt(double hz, double cornerHz) { return -10.0 * std::log10(1.0 + std::pow(hz / cornerHz, 4.0)); }

} // namespace toanjam::fx
