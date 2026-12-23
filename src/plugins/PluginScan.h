#pragma once

#include <atomic>
#include <functional>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// Plugins are examined in a process of their own, one file at a time, so one that crashes or
// hangs costs nothing but its place in the list. The app starts itself again for this; Main.cpp
// has to hand such a start over before it does anything else.

// True if the app was started only to examine a plugin.
bool isPluginScanCommand(const juce::String& commandLine);

// Examines the plugin the command line names, writes down what it found, and ends the process.
// formats decides which kinds of plugin are understood; none means the kinds the app can host.
[[noreturn]] void runPluginScan(const juce::String& commandLine,
                                std::function<void(juce::AudioPluginFormatManager&)> addFormats = nullptr);

// How to start the process that examines plugins.
struct PluginScanCommand
{
    juce::StringArray command; // the program and its first arguments
    int timeoutMs = 60000;     // for one file

    static PluginScanCommand thisApp();
};

struct PluginScanResult
{
    std::vector<juce::PluginDescription> plugins;
    juce::String problem; // set when there is nothing usable in the file
    bool cancelled = false;
};

// Examines one file and waits for the answer. Ends early once shouldStop returns true.
PluginScanResult scanPluginFile(const PluginScanCommand& command, const juce::String& formatName, const juce::String& file,
                                const std::function<bool()>& shouldStop);

} // namespace toanjam
