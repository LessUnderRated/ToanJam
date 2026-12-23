#include "fx/FxPreset.h"

namespace toanjam
{

namespace
{
using M = FxModule;
using P = FxParam;

struct Setting
{
    FxParam param;
    float value;

    Setting(FxParam p, double v) : param(p), value(static_cast<float>(v)) {}
    template <typename Choice>
        requires std::is_enum_v<Choice>
    Setting(FxParam p, Choice choice) : param(p), value(static_cast<float>(static_cast<int>(choice))) {}
};

struct Recipe
{
    const char* name;
    const char* note;
    std::vector<FxModule> on; // besides input, amp, cabinet and output
    double levelDb;                     // found by measuring, so that all presets are equally loud
    std::vector<Setting> settings;
};

// Positions of delaySync.
enum class Sync { free, half, quarterDotted, quarter, quarterTriplet, eighthDotted, eighth, eighthTriplet, sixteenth };

FxPreset cook(const Recipe& recipe, const char* instrument)
{
    FxPreset preset { recipe.name, instrument, recipe.note, {} };
    for (const auto module : recipe.on)
        preset.settings.setOn(module, true);
    for (const auto& setting : recipe.settings)
        preset.settings.set(setting.param, setting.value);
    preset.settings.set(P::outputLevel, static_cast<float>(recipe.levelDb));
    return preset;
}

std::vector<Recipe> guitarRecipes()
{
    return {
        { "Morning Window", "Bright, open clean for chords and picking", { M::compressor, M::reverb }, 3.4,
          { { P::compThreshold, -26 }, { P::compRatio, 3 }, { P::compAttack, 18 }, { P::compLevel, 4 },
            { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 3.5 }, { P::ampBass, 4.5 }, { P::ampMid, 5 }, { P::ampTreble, 6 }, { P::ampPresence, 6 },
            { P::cabModel, CabModel::twin12 }, { P::cabMic, 25 },
            { P::reverbType, ReverbType::plate }, { P::reverbDecay, 1.6 }, { P::reverbMix, 18 } } },
        { "Plain and Dry", "Nothing but amp and speaker, for hearing every mistake", {}, 0.1,
          { { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 4.5 }, { P::ampMid, 6 }, { P::cabModel, CabModel::open12 }, { P::cabMic, 40 } } },
        { "Velvet Room", "Dark, round clean for the neck pickup and jazz chords", { M::compressor, M::reverb }, 3.2,
          { { P::compThreshold, -22 }, { P::compRatio, 2.5 }, { P::compAttack, 30 }, { P::compLevel, 2 },
            { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 3 }, { P::ampBass, 5.5 }, { P::ampMid, 7 }, { P::ampTreble, 3 }, { P::ampPresence, 2.5 },
            { P::cabModel, CabModel::twin12 }, { P::cabMic, 70 }, { P::cabHighCut, 7000 },
            { P::reverbType, ReverbType::room }, { P::reverbDecay, 0.9 }, { P::reverbMix, 16 } } },
        { "Snap and Twang", "Squeezed bridge pickup with one quick echo", { M::compressor, M::equaliser, M::delay, M::reverb }, 1.9,
          { { P::compThreshold, -32 }, { P::compRatio, 6 }, { P::compAttack, 14 }, { P::compRelease, 120 }, { P::compLevel, 8 },
            { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 5 }, { P::ampBass, 4 }, { P::ampTreble, 6.5 }, { P::ampPresence, 6.5 },
            { P::cabModel, CabModel::open12 }, { P::cabMic, 20 }, { P::eqHighMid, 2.5 }, { P::eqLowMid, -2 },
            { P::delayTime, 115 }, { P::delayFeedback, 8 }, { P::delayTone, 5 }, { P::delayMix, 22 },
            { P::reverbType, ReverbType::room }, { P::reverbDecay, 0.7 }, { P::reverbMix, 12 } } },
        { "Glass Chorus", "Wide shimmering clean for arpeggios", { M::compressor, M::modulation, M::reverb }, 4.7,
          { { P::compThreshold, -28 }, { P::compRatio, 4 }, { P::compLevel, 5 },
            { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 3 }, { P::ampBass, 4 }, { P::ampMid, 4 }, { P::ampTreble, 6.5 }, { P::ampPresence, 6.5 },
            { P::cabModel, CabModel::twin12 }, { P::cabMic, 20 },
            { P::modType, ModType::chorus }, { P::modRate, 0.6 }, { P::modDepth, 55 }, { P::modMix, 50 },
            { P::reverbType, ReverbType::plate }, { P::reverbDecay, 2.2 }, { P::reverbMix, 24 } } },
        { "Slow Tide", "Ambient clean with echoes in time and a long hall", { M::compressor, M::modulation, M::delay, M::reverb }, 2.7,
          { { P::compThreshold, -30 }, { P::compRatio, 4 }, { P::compLevel, 6 },
            { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 3.5 }, { P::ampBass, 4.5 }, { P::ampTreble, 5.5 }, { P::cabModel, CabModel::twin12 }, { P::cabMic, 40 },
            { P::modType, ModType::chorus }, { P::modRate, 0.35 }, { P::modDepth, 40 }, { P::modMix, 35 },
            { P::delaySync, Sync::eighthDotted }, { P::delayFeedback, 48 }, { P::delayTone, 4.5 }, { P::delayPingPong, 1 }, { P::delayMix, 38 },
            { P::reverbType, ReverbType::hall }, { P::reverbDecay, 5 }, { P::reverbPreDelay, 30 }, { P::reverbTone, 4.5 }, { P::reverbMix, 38 } } },
        { "Surf Shack", "Tremolo and a splashy plate", { M::modulation, M::reverb }, -0.6,
          { { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 6 }, { P::ampTreble, 6 }, { P::ampPresence, 6 }, { P::cabModel, CabModel::twin12 }, { P::cabMic, 30 },
            { P::modType, ModType::tremolo }, { P::modRate, 5.2 }, { P::modDepth, 55 },
            { P::reverbType, ReverbType::plate }, { P::reverbDecay, 2.6 }, { P::reverbTone, 7 }, { P::reverbPreDelay, 0 }, { P::reverbMix, 34 } } },
        { "Edge of Blue", "Cleans up when you play softly, bites when you dig in", { M::drive, M::reverb }, -0.5,
          { { P::driveType, DriveType::overdrive }, { P::driveAmount, 3 }, { P::driveTone, 5 }, { P::driveLevel, 3 },
            { P::ampVoicing, AmpVoicing::crunch }, { P::ampGain, 2.6 }, { P::ampBass, 7 }, { P::ampMid, 5.5 }, { P::ampTreble, 5.5 },
            { P::cabModel, CabModel::open12 }, { P::cabMic, 35 },
            { P::reverbType, ReverbType::plate }, { P::reverbDecay, 1.5 }, { P::reverbMix, 16 } } },
        { "Barroom Crunch", "Open chords and double stops through a pushed combo", { M::reverb }, -0.8,
          { { P::ampVoicing, AmpVoicing::crunch }, { P::ampGain, 4.8 }, { P::ampBass, 4.5 }, { P::ampMid, 5.5 }, { P::ampTreble, 5.5 }, { P::ampPresence, 5 },
            { P::cabModel, CabModel::open12 }, { P::cabMic, 40 }, { P::reverbType, ReverbType::room }, { P::reverbDecay, 0.8 }, { P::reverbMix, 14 } } },
        { "Big Stage Rhythm", "Thick rock rhythm for power chords", { M::reverb }, -0.1,
          { { P::gateThreshold, -64 }, { P::ampVoicing, AmpVoicing::crunch }, { P::ampGain, 7.2 }, { P::ampBass, 5.5 }, { P::ampMid, 5.5 }, { P::ampTreble, 5.5 }, { P::ampPresence, 5.5 },
            { P::cabModel, CabModel::vintage412 }, { P::cabMic, 35 }, { P::cabLowCut, 75 },
            { P::reverbType, ReverbType::room }, { P::reverbDecay, 1.1 }, { P::reverbMix, 12 } } },
        { "Basement Punk", "Distortion box into an amp that is already too loud", { M::drive }, -1.7,
          { { P::gateThreshold, -60 }, { P::driveType, DriveType::distortion }, { P::driveAmount, 5 }, { P::driveTone, 6 }, { P::driveLevel, 2 },
            { P::ampVoicing, AmpVoicing::crunch }, { P::ampGain, 3.5 }, { P::ampMid, 5 }, { P::ampTreble, 6 }, { P::cabModel, CabModel::vintage412 }, { P::cabMic, 25 } } },
        { "Singing Lead", "Long sustain with echoes behind it", { M::drive, M::delay, M::reverb }, -1.2,
          { { P::gateThreshold, -62 }, { P::driveType, DriveType::overdrive }, { P::driveAmount, 3.5 }, { P::driveTone, 5 }, { P::driveLevel, 4 },
            { P::ampVoicing, AmpVoicing::highGain }, { P::ampGain, 4.5 }, { P::ampBass, 4.5 }, { P::ampMid, 7 }, { P::ampTreble, 5 }, { P::ampPresence, 5 },
            { P::cabModel, CabModel::vintage412 }, { P::cabMic, 45 },
            { P::delaySync, Sync::quarter }, { P::delayFeedback, 30 }, { P::delayTone, 4 }, { P::delayMix, 24 },
            { P::reverbType, ReverbType::hall }, { P::reverbDecay, 2.4 }, { P::reverbMix, 18 } } },
        { "Tight Palm", "Fast palm mutes with a gate that shuts between them", { M::drive }, 2.3,
          { { P::gateThreshold, -52 }, { P::gateRelease, 60 }, { P::driveType, DriveType::overdrive }, { P::driveAmount, 1 }, { P::driveTone, 6 }, { P::driveLevel, 6 },
            { P::ampVoicing, AmpVoicing::highGain }, { P::ampGain, 5 }, { P::ampBass, 5 }, { P::ampMid, 4.5 }, { P::ampTreble, 6 }, { P::ampPresence, 6 },
            { P::cabModel, CabModel::modern412 }, { P::cabMic, 42 }, { P::cabLowCut, 80 }, { P::cabHighCut, 9000 } } },
        { "Drop Tuned", "Low tunings and seven or eight strings, clear at the bottom", { M::drive, M::equaliser }, 2.3,
          { { P::gateThreshold, -52 }, { P::gateRelease, 80 }, { P::driveType, DriveType::overdrive }, { P::driveAmount, 2 }, { P::driveTone, 6.5 }, { P::driveLevel, 8 },
            { P::ampVoicing, AmpVoicing::highGain }, { P::ampGain, 4.2 }, { P::ampBass, 5.5 }, { P::ampMid, 5 }, { P::ampTreble, 5.5 }, { P::ampPresence, 6 },
            { P::cabModel, CabModel::modern412 }, { P::cabMic, 45 }, { P::cabLowCut, 65 }, { P::cabHighCut, 9000 },
            { P::eqLowMid, -3.5 }, { P::eqMid, 1.5 }, { P::eqHighMid, 2 } } },
        { "Fuzz Garden", "Woolly fuzz with the amp left clean", { M::drive, M::reverb }, -0.8,
          { { P::gateThreshold, -62 }, { P::driveType, DriveType::fuzz }, { P::driveAmount, 6.5 }, { P::driveTone, 5.5 }, { P::driveLevel, -7 },
            { P::ampVoicing, AmpVoicing::clean }, { P::ampGain, 4 }, { P::ampMid, 6.5 }, { P::ampTreble, 5 }, { P::cabModel, CabModel::vintage412 }, { P::cabMic, 45 },
            { P::reverbType, ReverbType::room }, { P::reverbDecay, 1 }, { P::reverbMix, 14 } } },
        { "Desert Phase", "Slow phaser over a warm breakup", { M::drive, M::modulation, M::reverb }, 0.2,
          { { P::driveType, DriveType::overdrive }, { P::driveAmount, 4 }, { P::driveTone, 4.5 }, { P::driveLevel, 2 },
            { P::ampVoicing, AmpVoicing::crunch }, { P::ampGain, 3.6 }, { P::ampBass, 7 }, { P::ampMid, 5 }, { P::cabModel, CabModel::twin12 }, { P::cabMic, 40 },
            { P::modType, ModType::phaser }, { P::modRate, 0.35 }, { P::modDepth, 70 }, { P::modFeedback, 35 }, { P::modMix, 50 },
            { P::reverbType, ReverbType::plate }, { P::reverbDecay, 2 }, { P::reverbMix, 18 } } },
        { "Night Flight", "Flanger sweeping across heavy chords", { M::modulation, M::reverb }, -0.4,
          { { P::gateThreshold, -60 }, { P::ampVoicing, AmpVoicing::highGain }, { P::ampGain, 3 }, { P::ampMid, 5.5 }, { P::cabModel, CabModel::vintage412 }, { P::cabMic, 40 },
            { P::modType, ModType::flanger }, { P::modRate, 0.12 }, { P::modDepth, 75 }, { P::modFeedback, 45 }, { P::modMix, 45 },
            { P::reverbType, ReverbType::plate }, { P::reverbDecay, 1.8 }, { P::reverbMix, 15 } } }
    };
}

std::vector<Recipe> bassRecipes()
{
    return {
        { "Round Bottom", "Warm fingerstyle that sits under anything", { M::compressor }, 4.1,
          { { P::compThreshold, -26 }, { P::compRatio, 4 }, { P::compAttack, 22 }, { P::compRelease, 220 }, { P::compLevel, 5 },
            { P::ampVoicing, AmpVoicing::bass }, { P::ampGain, 3 }, { P::ampBass, 5.5 }, { P::ampMid, 5 }, { P::ampTreble, 4 }, { P::ampPresence, 4 },
            { P::cabModel, CabModel::bass115 }, { P::cabMic, 45 }, { P::cabLowCut, 32 }, { P::cabHighCut, 6000 } } },
        { "Pick Attack", "Picked rock bass with some hair on it", { M::compressor }, 1.6,
          { { P::compThreshold, -28 }, { P::compRatio, 5 }, { P::compAttack, 12 }, { P::compLevel, 6 },
            { P::ampVoicing, AmpVoicing::bass }, { P::ampGain, 5.5 }, { P::ampBass, 5 }, { P::ampMid, 6.5 }, { P::ampTreble, 6 }, { P::ampPresence, 5 },
            { P::cabModel, CabModel::bass410 }, { P::cabMic, 30 }, { P::cabLowCut, 35 } } },
        { "Thumb and Pop", "Scooped and quick for slapping", { M::compressor, M::equaliser }, 3.8,
          { { P::compThreshold, -30 }, { P::compRatio, 6 }, { P::compAttack, 6 }, { P::compRelease, 110 }, { P::compLevel, 11 },
            { P::ampVoicing, AmpVoicing::bass }, { P::ampGain, 2 }, { P::ampBass, 6 }, { P::ampMid, 3.5 }, { P::ampTreble, 7 }, { P::ampPresence, 7 },
            { P::cabModel, CabModel::bass410 }, { P::cabMic, 10 }, { P::cabLowCut, 32 }, { P::eqMid, -2 }, { P::eqHighMid, 5 } } },
        { "Dirty Low End", "Overdriven bass that keeps its bottom", { M::compressor, M::drive }, 3.2,
          { { P::gateThreshold, -62 }, { P::compThreshold, -28 }, { P::compRatio, 4 }, { P::compLevel, 6 },
            { P::driveType, DriveType::overdrive }, { P::driveAmount, 6.5 }, { P::driveTone, 5.5 }, { P::driveLevel, 2 },
            { P::ampVoicing, AmpVoicing::bass }, { P::ampGain, 6.5 }, { P::ampBass, 5.5 }, { P::ampMid, 5.5 }, { P::ampTreble, 5 },
            { P::cabModel, CabModel::bass410 }, { P::cabMic, 40 }, { P::cabLowCut, 35 } } },
        { "Floating Bass", "Chorus and space for melodies up the neck", { M::compressor, M::modulation, M::reverb }, 5.3,
          { { P::compThreshold, -28 }, { P::compRatio, 4 }, { P::compLevel, 5 },
            { P::ampVoicing, AmpVoicing::bass }, { P::ampGain, 2.5 }, { P::ampMid, 6 }, { P::ampTreble, 5 }, { P::cabModel, CabModel::bass115 }, { P::cabMic, 25 }, { P::cabLowCut, 32 },
            { P::modType, ModType::chorus }, { P::modRate, 0.5 }, { P::modDepth, 35 }, { P::modMix, 32 },
            { P::reverbType, ReverbType::hall }, { P::reverbDecay, 1.8 }, { P::reverbMix, 14 } } }
    };
}
} // namespace

const std::vector<FxPreset>& factoryFxPresets()
{
    static const auto presets = []
    {
        std::vector<FxPreset> result;
        for (const auto& recipe : guitarRecipes())
            result.push_back(cook(recipe, "Guitar"));
        for (const auto& recipe : bassRecipes())
            result.push_back(cook(recipe, "Bass"));
        return result;
    }();
    return presets;
}

} // namespace toanjam
