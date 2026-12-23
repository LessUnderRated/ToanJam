#pragma once

namespace toanjam
{

// Maps song time to pixels on a strip that zooms and scrolls.
class TimeAxis
{
public:
    static constexpr double kFinestSecPerPixel = 0.003;

    void setWidth(float width);
    void setDuration(double durationSec);

    float width() const { return width_; }
    double duration() const { return durationSec_; }
    double start() const { return startSec_; }
    double end() const { return startSec_ + secPerPixel_ * static_cast<double>(width_); }
    double secPerPixel() const { return secPerPixel_; }

    float xAt(double timeSec) const { return static_cast<float>((timeSec - startSec_) / secPerPixel_); }
    double timeAt(float x) const { return startSec_ + static_cast<double>(x) * secPerPixel_; }

    void showAll();
    bool showsAll() const;
    void zoomAround(float x, double factor); // above 1 zooms in; the time under x stays put
    void zoomTo(double secPerPixel);
    void scrollTo(double startSec);
    bool reveal(double timeSec); // turns the page when the time is out of sight

    // A round number of seconds that puts ruler labels at least minPixels apart.
    double rulerStep(float minPixels) const;

private:
    void clamp();
    double coarsest() const;

    float width_ = 1.0f;
    double durationSec_ = 1.0;
    double startSec_ = 0.0;
    double secPerPixel_ = 0.02;
};

} // namespace toanjam
