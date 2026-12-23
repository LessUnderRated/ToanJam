#pragma once

#include <array>
#include <optional>
#include <type_traits>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

enum class FxModule { input, compressor, drive, amp, cabinet, equaliser, modulation, delay, reverb, output };
constexpr int kFxModuleCount = 10;

enum class FxParam
{
    inputGain, gateThreshold, gateRelease,
    compThreshold, compRatio, compAttack, compRelease, compLevel,
    driveType, driveAmount, driveTone, driveLevel,
    ampVoicing, ampGain, ampBass, ampMid, ampTreble, ampPresence, ampVolume,
    cabModel, cabMic, cabLowCut, cabHighCut,
    eqLow, eqLowMid, eqMid, eqHighMid, eqHigh,
    modType, modRate, modDepth, modFeedback, modMix,
    delayTime, delaySync, delayFeedback, delayTone, delayPingPong, delayMix,
    reverbType, reverbDecay, reverbPreDelay, reverbTone, reverbMix,
    outputLevel
};
constexpr int kFxParamCount = static_cast<int>(FxParam::outputLevel) + 1;

// Values of the parameters that hold a choice.
enum class DriveType { overdrive, distortion, fuzz };
enum class AmpVoicing { clean, crunch, highGain, bass };
enum class CabModel { open12, twin12, vintage412, modern412, bass410, bass115, ownFile };
enum class ModType { chorus, flanger, phaser, tremolo };
enum class ReverbType { room, plate, hall };

struct FxModuleInfo
{
    const char* key; // in preset files
    const char* name;  // short, for the chain
    const char* title; // in full
    const char* help;
};

struct FxParamInfo
{
    FxModule module;
    const char* key; // in preset files, within its module
    const char* name;
    const char* help;
    float low;
    float high;
    float initial;
    float centre;     // the value in the middle of a knob's travel
    const char* unit; // "dB", "ms", "Hz", "s", "%", ":1", or empty for a 0-10 dial
    std::vector<const char*> choices = {}; // named steps, when it is not continuous

    bool isChoice() const { return !choices.empty(); }
};

const FxModuleInfo& infoFor(FxModule module);
const FxParamInfo& infoFor(FxParam param);
const std::vector<FxParam>& paramsOf(FxModule module);

juce::String textFor(FxParam param, float value);
std::optional<float> valueFromText(FxParam param, const juce::String& text);

// Everything the audio thread needs to know to make a sound.
struct FxValues
{
    std::array<float, kFxParamCount> params {};
    std::array<bool, kFxModuleCount> enabled {};
    std::array<FxModule, kFxModuleCount> order {}; // input stays first and output last

    FxValues();

    float operator[](FxParam param) const { return params[static_cast<std::size_t>(param)]; }
    float& operator[](FxParam param) { return params[static_cast<std::size_t>(param)]; }
    template <typename Choice>
    Choice choice(FxParam param) const { return static_cast<Choice>(static_cast<int>((*this)[param])); }

    bool isOn(FxModule module) const { return enabled[static_cast<std::size_t>(module)]; }
    void setOn(FxModule module, bool on) { enabled[static_cast<std::size_t>(module)] = on; }

    // Sets a parameter to the nearest value it can have.
    void set(FxParam param, float value);
    // Puts a module at a place in the chain; input and output cannot be moved or passed.
    void move(FxModule module, int position);
    int positionOf(FxModule module) const;

    bool operator==(const FxValues&) const = default;
};
static_assert(std::is_trivially_copyable_v<FxValues>);

struct FxSettings : FxValues
{
    juce::String cabinetFile; // name of a file in the impulse folder, for CabModel::ownFile

    bool operator==(const FxSettings&) const = default;
};

// Whether a control does anything with the other settings as they are.
bool hasEffect(FxParam param, const FxValues& values);

// Length of a delay with the given setting of delaySync, or nothing when it is not synced.
std::optional<double> syncedDelaySec(float delaySync, double bpm);

} // namespace toanjam
