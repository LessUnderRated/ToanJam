#pragma once

#include <memory>

namespace toanjam::highway
{

// An OpenGL 3.2 core context with no visible window, current on the thread that made it.
class OffscreenGlContext
{
public:
    OffscreenGlContext();
    ~OffscreenGlContext();

    bool isValid() const { return impl_ != nullptr; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace toanjam::highway
