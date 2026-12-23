#include "app/FileAssociation.h"

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#endif

namespace toanjam
{

void associatePsarcFiles()
{
#if JUCE_WINDOWS
    const auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const auto quotedCommand = "\"" + exe.getFullPathName() + "\" \"%1\"";
    const auto iconFile = exe.getSiblingFile("ToanJam.ico");
    const auto iconValue = iconFile.existsAsFile() ? iconFile.getFullPathName()
                                                   : exe.getFullPathName() + ",0";

    // Windows keeps an earlier "always open with" choice here, and it wins over ours.
    juce::WindowsRegistry::deleteKey(
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.psarc\\UserChoice");

    juce::WindowsRegistry::registerFileAssociation(".psarc",
                                                   "ToanJam.psarc",
                                                   "ToanJam Song",
                                                   exe,
                                                   0,
                                                   true);

    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\.psarc\\", "ToanJam.psarc");
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\ToanJam.psarc\\DefaultIcon\\", iconValue);
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\ToanJam.psarc\\shell\\open\\command\\",
        quotedCommand);
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\.psarc\\OpenWithProgids\\ToanJam.psarc",
        juce::String());
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Classes\\Applications\\ToanJam.exe\\shell\\open\\command\\",
        quotedCommand);
    juce::WindowsRegistry::setValue(
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.psarc\\OpenWithProgids\\ToanJam.psarc",
        juce::String());
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
#endif
}

void applyTitleBarTheme(juce::Component& window, bool dark)
{
#if JUCE_WINDOWS
    if (auto* handle = static_cast<HWND>(window.getWindowHandle()))
    {
        const BOOL useDark = dark ? TRUE : FALSE;
        ::DwmSetWindowAttribute(handle, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &useDark, sizeof(useDark));
    }
#else
    juce::ignoreUnused(window, dark);
#endif
}

} // namespace toanjam
