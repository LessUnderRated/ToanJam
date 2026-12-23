#include "fx/FxSettings.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr std::array<FxModuleInfo, kFxModuleCount> kModules { {
    { "input", "Input", "Input", "Trims the guitar's level and shuts out noise between notes" },
    { "compressor", "Comp", "Compressor", "Evens out loud and quiet notes and lengthens sustain" },
    { "drive", "Drive", "Drive", "Overdrive, distortion or fuzz in front of the amp" },
    { "amp", "Amp", "Amp", "The amplifier's preamp, tone controls and power stage" },
    { "cabinet", "Cab", "Cabinet", "Speaker cabinet and microphone, or your own impulse response" },
    { "eq", "EQ", "Equaliser", "Five bands to fit the sound to the guitar and the song" },
    { "modulation", "Mod", "Modulation", "Chorus, flanger, phaser or tremolo" },
    { "delay", "Delay", "Delay", "Echoes, free or in time with the song" },
    { "reverb", "Reverb", "Reverb", "The room around the sound" },
    { "output", "Output", "Output", "Level of the whole chain" } } };

const std::vector<FxParamInfo>& paramTable()
{
    using M = FxModule;
    static const std::vector<FxParamInfo> table {
        { M::input, "gain", "Gain", "Level before anything else. Raise it for quiet pickups", -24, 24, 0, 0, "dB" },
        { M::input, "gate", "Gate", "Playing softer than this is silenced. Fully left turns the gate off", -90, -20, -90, -55, "dB" },
        { M::input, "release", "Release", "How long the gate takes to close", 20, 600, 120, 120, "ms" },

        { M::compressor, "threshold", "Threshold", "Louder than this is turned down", -50, 0, -24, -25, "dB" },
        { M::compressor, "ratio", "Ratio", "How strongly loud notes are held back", 1, 20, 4, 4, ":1" },
        { M::compressor, "attack", "Attack", "How quickly it reacts. Slower lets more of the pick through", 0.2f, 100, 12, 10, "ms" },
        { M::compressor, "release", "Release", "How quickly it lets go", 20, 1000, 160, 160, "ms" },
        { M::compressor, "level", "Level", "Makes up for the level it takes away", -12, 24, 4, 6, "dB" },

        { M::drive, "type", "Type", "Overdrive is mild, distortion is hard, fuzz is wild", 0, 2, 0, 1, "", { "Overdrive", "Distortion", "Fuzz" } },
        { M::drive, "drive", "Drive", "Amount of dirt", 0, 10, 4, 5, "" },
        { M::drive, "tone", "Tone", "Darker to the left, brighter to the right", 0, 10, 5, 5, "" },
        { M::drive, "level", "Level", "Pushes the amp harder", -24, 18, 0, 0, "dB" },

        { M::amp, "voicing", "Voicing", "The kind of amplifier", 0, 3, 0, 1, "", { "Clean", "Crunch", "High gain", "Bass" } },
        { M::amp, "gain", "Gain", "Drives the preamp stages", 0, 10, 4, 5, "" },
        { M::amp, "bass", "Bass", "Low end. 5 is the voicing's own balance", 0, 10, 5, 5, "" },
        { M::amp, "mid", "Mid", "Body and cut. 5 is the voicing's own balance", 0, 10, 5, 5, "" },
        { M::amp, "treble", "Treble", "Bite. 5 is the voicing's own balance", 0, 10, 5, 5, "" },
        { M::amp, "presence", "Presence", "Air above the treble, added by the power stage", 0, 10, 5, 5, "" },
        { M::amp, "volume", "Volume", "Loudness without changing the distortion", -30, 12, 0, -6, "dB" },

        { M::cabinet, "model", "Cabinet", "Speakers and box", 0, 6, 0, 3, "",
          { "Open 1x12", "Twin 2x12", "Vintage 4x12", "Modern 4x12", "Bass 4x10", "Bass 1x15", "Own file" } },
        { M::cabinet, "mic", "Mic", "From the bright centre of the cone to its dark edge", 0, 100, 35, 50, "%" },
        { M::cabinet, "lowCut", "Low cut", "Takes out rumble below this", 20, 400, 60, 90, "Hz" },
        { M::cabinet, "highCut", "High cut", "Takes out fizz above this", 2000, 20000, 12000, 6500, "Hz" },

        { M::equaliser, "low", "80", "Low end around 80 Hz", -15, 15, 0, 0, "dB" },
        { M::equaliser, "lowMid", "250", "Warmth and mud around 250 Hz", -15, 15, 0, 0, "dB" },
        { M::equaliser, "mid", "750", "Body around 750 Hz", -15, 15, 0, 0, "dB" },
        { M::equaliser, "highMid", "2.2k", "Attack around 2.2 kHz", -15, 15, 0, 0, "dB" },
        { M::equaliser, "high", "6k", "Air and fizz above 6 kHz", -15, 15, 0, 0, "dB" },

        { M::modulation, "type", "Type", "The kind of movement", 0, 3, 0, 1, "", { "Chorus", "Flanger", "Phaser", "Tremolo" } },
        { M::modulation, "rate", "Rate", "Speed of the movement", 0.05f, 10, 0.8f, 1, "Hz" },
        { M::modulation, "depth", "Depth", "Width of the movement", 0, 100, 50, 50, "%" },
        { M::modulation, "feedback", "Feedback", "Makes flanger and phaser ring. Chorus and tremolo do not use it", 0, 90, 20, 45, "%" },
        { M::modulation, "mix", "Mix", "Balance of the plain and the moving sound", 0, 100, 50, 50, "%" },

        { M::delay, "time", "Time", "Time between echoes when they are not synced", 20, 2000, 380, 350, "ms" },
        { M::delay, "sync", "Sync", "Echoes as a note value at the song's tempo", 0, 8, 0, 4, "",
          { "Free", "1/2", "1/4 dotted", "1/4", "1/4 triplet", "1/8 dotted", "1/8", "1/8 triplet", "1/16" } },
        { M::delay, "feedback", "Feedback", "How many echoes follow", 0, 95, 35, 45, "%" },
        { M::delay, "tone", "Tone", "Darker to the left, brighter to the right", 0, 10, 5, 5, "" },
        { M::delay, "pingPong", "Pattern", "Echoes in place, or bouncing from side to side", 0, 1, 0, 1, "", { "Straight", "Ping-pong" } },
        { M::delay, "mix", "Mix", "Level of the echoes against the guitar", 0, 100, 30, 50, "%" },

        { M::reverb, "type", "Type", "Size and character of the space", 0, 2, 0, 1, "", { "Room", "Plate", "Hall" } },
        { M::reverb, "decay", "Decay", "Time until the sound has died away", 0.2f, 10, 1.4f, 2, "s" },
        { M::reverb, "preDelay", "Pre-delay", "Gap before the reverb starts", 0, 150, 10, 40, "ms" },
        { M::reverb, "tone", "Tone", "Darker to the left, brighter to the right", 0, 10, 5, 5, "" },
        { M::reverb, "mix", "Mix", "Level of the reverb against the guitar", 0, 100, 25, 50, "%" },

        { M::output, "level", "Level", "Loudness of the whole chain", -40, 12, 0, -8, "dB" } };
    return table;
}

constexpr std::array<double, 9> kSyncBeats { 0.0, 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25 }; // in quarter notes
} // namespace

const FxModuleInfo& infoFor(FxModule module) { return kModules[static_cast<std::size_t>(module)]; }
const FxParamInfo& infoFor(FxParam param) { return paramTable()[static_cast<std::size_t>(param)]; }

const std::vector<FxParam>& paramsOf(FxModule module)
{
    static const auto lists = []
    {
        std::array<std::vector<FxParam>, kFxModuleCount> result;
        jassert(paramTable().size() == static_cast<std::size_t>(kFxParamCount));
        for (int i = 0; i < kFxParamCount; ++i)
            result[static_cast<std::size_t>(infoFor(static_cast<FxParam>(i)).module)].push_back(static_cast<FxParam>(i));
        return result;
    }();
    return lists[static_cast<std::size_t>(module)];
}

juce::String textFor(FxParam param, float value)
{
    const auto& info = infoFor(param);
    if (info.isChoice())
        return info.choices[static_cast<std::size_t>(juce::jlimit(0, static_cast<int>(info.choices.size()) - 1, juce::roundToInt(value)))];
    if (param == FxParam::gateThreshold && value <= info.low)
        return "Off";

    const juce::String unit(info.unit);
    if (unit.isEmpty())
        return juce::String(value, 1);
    if (unit == "dB")
        return (value > 0.04f && info.low < 0.0f && info.high > 0.0f ? "+" : "") + juce::String(std::abs(value) < 0.05f ? 0.0f : value, 1) + " dB";
    if (unit == "Hz" && value >= 1000.0f)
        return juce::String(value * 0.001f, 1) + " kHz";
    if (unit == ":1")
        return (value < 10.0f ? juce::String(value, 1) : juce::String(juce::roundToInt(value))) + unit;
    if (unit == "%")
        return juce::String(juce::roundToInt(value)) + unit;
    const auto places = unit == "Hz" && param != FxParam::modRate ? 0 : value < 1.0f ? 2 : value < 10.0f ? 1 : 0;
    return (places == 0 ? juce::String(juce::roundToInt(value)) : juce::String(value, places)) + " " + unit;
}

std::optional<float> valueFromText(FxParam param, const juce::String& text)
{
    const auto& info = infoFor(param);
    const auto typed = text.trim();
    for (std::size_t i = 0; i < info.choices.size(); ++i)
        if (typed.equalsIgnoreCase(info.choices[i]))
            return static_cast<float>(i);
    if (param == FxParam::gateThreshold && typed.equalsIgnoreCase("off"))
        return info.low;
    if (info.isChoice() || !typed.containsAnyOf("0123456789"))
        return std::nullopt;

    auto value = typed.replaceCharacter(',', '.').getFloatValue();
    const juce::String unit(info.unit);
    if (unit == "Hz" && typed.containsIgnoreCase("k"))
        value *= 1000.0f;
    if (unit == "ms" && typed.endsWithIgnoreCase("s") && !typed.endsWithIgnoreCase("ms"))
        value *= 1000.0f;
    return juce::jlimit(info.low, info.high, value);
}

FxValues::FxValues()
{
    for (int i = 0; i < kFxParamCount; ++i)
        params[static_cast<std::size_t>(i)] = infoFor(static_cast<FxParam>(i)).initial;
    for (int i = 0; i < kFxModuleCount; ++i)
        order[static_cast<std::size_t>(i)] = static_cast<FxModule>(i);
    for (const auto module : { FxModule::input, FxModule::amp, FxModule::cabinet, FxModule::output })
        setOn(module, true);
}

void FxValues::set(FxParam param, float value)
{
    const auto& info = infoFor(param);
    if (std::isnan(value))
        value = info.initial;
    value = juce::jlimit(info.low, info.high, value);
    // No finer than a preset file keeps it, so what is saved is exactly what was heard.
    const auto whole = info.isChoice() || value >= 1000.0f;
    (*this)[param] = whole ? std::round(value) : std::round(value * 1000.0f) / 1000.0f;
}

int FxValues::positionOf(FxModule module) const
{
    return static_cast<int>(std::find(order.begin(), order.end(), module) - order.begin());
}

void FxValues::move(FxModule module, int position)
{
    if (module == FxModule::input || module == FxModule::output)
        return;
    const auto from = order.begin() + positionOf(module);
    const auto to = order.begin() + juce::jlimit(1, kFxModuleCount - 2, position);
    if (from < to)
        std::rotate(from, from + 1, to + 1);
    else
        std::rotate(to, from, from + 1);
}

bool hasEffect(FxParam param, const FxValues& values)
{
    const auto movement = values.choice<ModType>(FxParam::modType);
    switch (param)
    {
        case FxParam::modFeedback: return movement == ModType::flanger || movement == ModType::phaser;
        case FxParam::modMix: return movement != ModType::tremolo;
        case FxParam::delayTime: return values[FxParam::delaySync] < 0.5f;
        case FxParam::gateRelease: return values[FxParam::gateThreshold] > infoFor(FxParam::gateThreshold).low;
        default: return true;
    }
}

std::optional<double> syncedDelaySec(float delaySync, double bpm)
{
    const auto beats = kSyncBeats[static_cast<std::size_t>(delaySync)];
    return beats > 0.0 && bpm > 0.0 ? std::optional(beats * 60.0 / bpm) : std::nullopt;
}

} // namespace toanjam
