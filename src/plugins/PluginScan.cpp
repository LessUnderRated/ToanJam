#include "plugins/PluginScan.h"

#include <cstdlib>
#include <thread>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace toanjam
{

namespace
{
constexpr auto kSwitch = "--scan-plugin";

// Leaves without running any more of the plugin's code.
[[noreturn]] void endProcess(int code)
{
#if JUCE_WINDOWS
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
#endif
    std::_Exit(code);
}

// The words after the switch: format, plugin file, result file and time limit.
juce::StringArray scanArguments(const juce::String& commandLine)
{
    auto words = juce::StringArray::fromTokens(commandLine, " ", "\"");
    for (auto& word : words)
        word = word.unquoted();
    words.removeEmptyStrings();
    words.removeRange(0, words.indexOf(kSwitch) + 1);
    return words;
}

juce::XmlElement examine(juce::AudioPluginFormatManager& formats, const juce::String& formatName, const juce::String& file)
{
    juce::XmlElement report("SCAN");
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* format : formats.getFormats())
        if (format->getName() == formatName)
            format->findAllTypesForFile(found, file);
    if (found.isEmpty())
    {
        report.setAttribute("problem", "Holds no plugin that works here");
        return report;
    }

    // Some files describe themselves without being loaded, so open one plugin to be sure.
    juce::String problem;
    if (formats.createPluginInstance(*found.getFirst(), 44100.0, 512, problem) == nullptr)
    {
        report.setAttribute("problem", problem.isNotEmpty() ? problem : "Could not be opened");
        return report;
    }
    for (const auto* description : found)
        report.addChildElement(description->createXml().release());
    return report;
}
} // namespace

bool isPluginScanCommand(const juce::String& commandLine)
{
    return juce::StringArray::fromTokens(commandLine, " ", "\"").contains(kSwitch);
}

void runPluginScan(const juce::String& commandLine, std::function<void(juce::AudioPluginFormatManager&)> addFormats)
{
#if JUCE_WINDOWS
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); // crash without a message box
#endif
    const auto arguments = scanArguments(commandLine);
    if (arguments.size() < 4)
        endProcess(2);

    // Should the app be gone by then, nobody else would end a plugin that hangs.
    const auto timeoutMs = juce::jmax(1000, arguments[3].getIntValue());
    std::thread([timeoutMs]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(timeoutMs));
        endProcess(3);
    }).detach();

    juce::AudioPluginFormatManager formats;
    if (addFormats)
        addFormats(formats);
    else
        juce::addDefaultFormatsToManager(formats);

    // Under another name first, so that a result which can be seen is complete.
    const juce::File result(arguments[2]);
    const auto unfinished = result.withFileExtension("part");
    const auto written = examine(formats, arguments[0], arguments[1]).writeTo(unfinished) && unfinished.moveFileTo(result);
    endProcess(written ? 0 : 4);
}

PluginScanCommand PluginScanCommand::thisApp()
{
    return { { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName() } };
}

PluginScanResult scanPluginFile(const PluginScanCommand& command, const juce::String& formatName, const juce::String& file,
                                const std::function<bool()>& shouldStop)
{
    const auto result = juce::File::createTempFile("xml");
    auto words = command.command;
    words.addArray({ kSwitch, formatName, file, result.getFullPathName(), juce::String(command.timeoutMs + 5000) });

    PluginScanResult outcome;
    juce::ChildProcess process;
    if (!process.start(words, 0))
    {
        outcome.problem = "The process that examines plugins did not start";
        return outcome;
    }

    const auto started = juce::Time::getMillisecondCounter();
    while (process.isRunning() && !result.existsAsFile())
    {
        outcome.cancelled = shouldStop();
        if (outcome.cancelled || juce::Time::getMillisecondCounter() - started > static_cast<juce::uint32>(command.timeoutMs))
        {
            process.kill();
            result.withFileExtension("part").deleteFile();
            if (!outcome.cancelled)
                outcome.problem = "Did not answer in time";
            return outcome;
        }
        juce::Thread::sleep(10);
    }

    const auto report = juce::parseXML(result);
    result.deleteFile();
    result.withFileExtension("part").deleteFile();
    if (report == nullptr)
    {
        outcome.problem = "Crashed while it was examined";
        return outcome;
    }
    outcome.problem = report->getStringAttribute("problem");
    for (const auto* child : report->getChildIterator())
        if (juce::PluginDescription description; description.loadFromXml(*child))
            outcome.plugins.push_back(description);
    return outcome;
}

} // namespace toanjam
