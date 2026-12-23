#include <JuceHeader.h>

#include <iostream>

namespace
{
struct ConsoleRunner final : juce::UnitTestRunner
{
    void logMessage(const juce::String& message) override { std::cout << message << std::endl; }
};
} // namespace

// Optional argument: run only the tests whose category matches it.
int main(int argc, char* argv[])
{
    juce::SystemStats::setApplicationCrashHandler([](void*) { std::cout << juce::SystemStats::getStackBacktrace() << std::endl; });
    juce::ScopedJuceInitialiser_GUI gui;
    ConsoleRunner runner;
    runner.setAssertOnFailure(false);
    if (argc > 1)
        runner.runTestsInCategory(argv[1]);
    else
        runner.runAllTests();

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult(i)->failures;
    std::cout << (failures == 0 ? "All tests passed" : "FAILURES: " + std::to_string(failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
