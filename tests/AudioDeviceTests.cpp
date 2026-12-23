#include <JuceHeader.h>

namespace toanjam
{

#if JUCE_WINDOWS
class AudioDeviceTests final : public juce::UnitTest
{
public:
    AudioDeviceTests() : juce::UnitTest("Audio devices", "devices") {}

    void runTest() override
    {
        beginTest("low latency driver types are built in");
        juce::OwnedArray<juce::AudioIODeviceType> types;
        juce::AudioDeviceManager().createAudioDeviceTypes(types);
        juce::StringArray names;
        for (const auto* type : types)
            names.add(type->getTypeName());
        expect(names.contains("ASIO"), names.joinIntoString(", "));
        expect(names.contains("Windows Audio (Low Latency Mode)"), names.joinIntoString(", "));
    }
};

static AudioDeviceTests audioDeviceTests;
#endif

} // namespace toanjam
