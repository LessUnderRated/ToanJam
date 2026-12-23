#include "highway/OffscreenGlContext.h"

#include <JuceHeader.h>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace toanjam::highway
{

#if JUCE_WINDOWS

struct OffscreenGlContext::Impl
{
    HWND window = nullptr;
    HDC device = nullptr;
    HGLRC context = nullptr;

    ~Impl()
    {
        wglMakeCurrent(nullptr, nullptr);
        if (context != nullptr)
            wglDeleteContext(context);
        if (window != nullptr)
        {
            ReleaseDC(window, device);
            DestroyWindow(window);
        }
    }
};

OffscreenGlContext::OffscreenGlContext()
{
    auto impl = std::make_unique<Impl>();
    // WGL needs a window to take its pixel format from; this one is never shown.
    impl->window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (impl->window == nullptr)
        return;
    impl->device = GetDC(impl->window);

    PIXELFORMATDESCRIPTOR format {};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    if (!SetPixelFormat(impl->device, ChoosePixelFormat(impl->device, &format), &format))
        return;

    // The function that makes a core context can only be looked up with an old one current.
    const auto old = wglCreateContext(impl->device);
    if (old == nullptr)
        return;
    wglMakeCurrent(impl->device, old);
    using CreateContext = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
    const auto create = reinterpret_cast<CreateContext>(
        reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
    if (create != nullptr)
    {
        constexpr int kMajor = 0x2091, kMinor = 0x2092, kProfile = 0x9126, kCore = 1;
        const int attributes[] = { kMajor, 3, kMinor, 2, kProfile, kCore, 0 };
        impl->context = create(impl->device, nullptr, attributes);
    }
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(old);

    if (impl->context != nullptr && wglMakeCurrent(impl->device, impl->context))
    {
        juce::gl::loadFunctions();
        impl_ = std::move(impl);
    }
}

#else

struct OffscreenGlContext::Impl
{
};

OffscreenGlContext::OffscreenGlContext() = default;

#endif

OffscreenGlContext::~OffscreenGlContext() = default;

} // namespace toanjam::highway
