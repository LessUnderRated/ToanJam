#include "audio/synth/GmProgram.h"

#include <algorithm>
#include <array>

namespace toanjam
{

namespace
{
using Kind = Instrument::Kind;
using Cabinet = AmpPatch::Cabinet;
using Wave = TonePatch::Wave;

// pluck position, softness ms, scrape, pickup position, sustain s, 4 kHz sustain s, stiffness
constexpr Instrument stringInstrument(StringPatch string, AmpPatch amp, float reverb)
{
    return { Kind::string, string, amp, {}, reverb };
}

constexpr Instrument toneInstrument(TonePatch tone, float reverb)
{
    return { Kind::tone, {}, {}, tone, reverb };
}

constexpr auto kPiano = stringInstrument({ 0.12f, 0.55f, 0.02f, 0.0f, 9.0f, 0.9f, 1.6e-4f }, { Cabinet::none, 0.0f, 7000.0f, 0.47f }, 0.14f);
constexpr auto kHarpsichord = stringInstrument({ 0.10f, 0.10f, 0.05f, 0.0f, 5.0f, 1.6f, 6.0e-5f }, { Cabinet::none, 0.0f, 9000.0f, 0.48f }, 0.12f);
constexpr auto kClavinet = stringInstrument({ 0.08f, 0.15f, 0.04f, 0.10f, 4.0f, 0.8f, 6.0e-5f }, { Cabinet::none, 1.5f, 6000.0f, 0.32f }, 0.06f);
constexpr auto kNylon = stringInstrument({ 0.22f, 0.70f, 0.01f, 0.0f, 9.0f, 0.55f, 3.0e-5f }, { Cabinet::body, 0.0f, 6500.0f, 0.29f }, 0.12f);
constexpr auto kSteel = stringInstrument({ 0.17f, 0.20f, 0.04f, 0.0f, 5.5f, 1.6f, 1.1e-4f }, { Cabinet::body, 0.0f, 9500.0f, 0.35f }, 0.11f);
constexpr auto kJazzGuitar = stringInstrument({ 0.24f, 0.50f, 0.02f, 0.24f, 7.0f, 1.0f, 6.0e-5f }, { Cabinet::guitar, 1.0f, 2600.0f, 0.27f }, 0.10f);
constexpr auto kCleanGuitar = stringInstrument({ 0.16f, 0.16f, 0.03f, 0.13f, 8.0f, 2.0f, 6.0e-5f }, { Cabinet::guitar, 1.2f, 5200.0f, 0.30f }, 0.10f);
constexpr auto kOverdrive = stringInstrument({ 0.16f, 0.16f, 0.04f, 0.10f, 9.0f, 2.0f, 6.0e-5f }, { Cabinet::guitar, 9.0f, 4600.0f, 0.09f }, 0.06f);
constexpr auto kDistortion = stringInstrument({ 0.15f, 0.14f, 0.04f, 0.08f, 9.0f, 2.0f, 6.0e-5f }, { Cabinet::guitar, 38.0f, 4300.0f, 0.07f }, 0.05f);
constexpr auto kFingerBass = stringInstrument({ 0.15f, 0.45f, 0.02f, 0.11f, 9.0f, 1.2f, 6.0e-5f }, { Cabinet::bass, 0.8f, 3600.0f, 0.40f }, 0.02f);
constexpr auto kPickBass = stringInstrument({ 0.15f, 0.18f, 0.05f, 0.14f, 9.0f, 1.8f, 6.0e-5f }, { Cabinet::bass, 1.2f, 4800.0f, 0.25f }, 0.02f);
constexpr auto kFretlessBass = stringInstrument({ 0.22f, 0.90f, 0.01f, 0.12f, 7.0f, 0.6f, 6.0e-5f }, { Cabinet::bass, 0.8f, 2600.0f, 0.40f }, 0.03f);
constexpr auto kSlapBass = stringInstrument({ 0.10f, 0.12f, 0.08f, 0.10f, 8.0f, 2.4f, 6.0e-5f }, { Cabinet::bass, 1.0f, 7000.0f, 0.37f }, 0.02f);
constexpr auto kAcousticBass = stringInstrument({ 0.25f, 1.10f, 0.02f, 0.0f, 3.0f, 0.3f, 5.0e-5f }, { Cabinet::body, 0.0f, 3000.0f, 0.46f }, 0.06f);
constexpr auto kHarp = stringInstrument({ 0.35f, 0.70f, 0.0f, 0.0f, 6.0f, 0.5f, 2.0e-5f }, { Cabinet::none, 0.0f, 6000.0f, 0.33f }, 0.20f);
constexpr auto kPizzicato = stringInstrument({ 0.28f, 0.80f, 0.02f, 0.0f, 0.9f, 0.12f, 2.0e-5f }, { Cabinet::body, 0.0f, 5000.0f, 0.82f }, 0.18f);
constexpr auto kBanjo = stringInstrument({ 0.12f, 0.12f, 0.05f, 0.0f, 1.4f, 0.6f, 5.0e-5f }, { Cabinet::body, 0.0f, 9000.0f, 0.83f }, 0.08f);
constexpr auto kSitar = stringInstrument({ 0.08f, 0.10f, 0.04f, 0.04f, 5.0f, 2.6f, 4.0e-5f }, { Cabinet::body, 2.0f, 8000.0f, 0.31f }, 0.14f);
constexpr auto kKoto = stringInstrument({ 0.12f, 0.18f, 0.04f, 0.0f, 3.5f, 0.9f, 4.0e-5f }, { Cabinet::body, 0.0f, 8000.0f, 0.57f }, 0.14f);

// attack, decay, sustain, release | wave, level, width, unison, detune | cutoff, envelope | noise, vibrato, level | partials
constexpr auto kTinePiano = toneInstrument({ 0.002f, 6.0f, 0.0f, 0.25f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.32f,
    { { 1.0f, 0.60f, 0.0f }, { 2.0f, 0.14f, 3.0f }, { 3.0f, 0.05f, 1.5f }, { 14.0f, 0.10f, 0.35f } } }, 0.10f);
constexpr auto kGlockenspiel = toneInstrument({ 0.001f, 3.0f, 0.0f, 1.2f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.34f,
    { { 1.0f, 0.60f, 0.0f }, { 2.756f, 0.28f, 1.4f }, { 5.404f, 0.12f, 0.5f } } }, 0.20f);
constexpr auto kVibraphone = toneInstrument({ 0.002f, 6.0f, 0.0f, 0.5f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.27f,
    { { 1.0f, 0.70f, 0.0f }, { 3.984f, 0.18f, 1.2f }, { 10.67f, 0.05f, 0.25f } } }, 0.20f);
constexpr auto kMarimba = toneInstrument({ 0.001f, 0.9f, 0.0f, 0.4f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.58f,
    { { 1.0f, 0.70f, 0.0f }, { 3.92f, 0.28f, 0.22f }, { 9.24f, 0.12f, 0.08f } } }, 0.14f);
constexpr auto kTubularBells = toneInstrument({ 0.002f, 7.0f, 0.0f, 2.5f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.32f,
    { { 1.0f, 0.45f, 0.0f }, { 2.0f, 0.35f, 5.0f }, { 3.01f, 0.25f, 3.5f }, { 4.1f, 0.15f, 2.0f }, { 5.43f, 0.12f, 1.2f }, { 0.5f, 0.10f, 6.0f } } }, 0.28f);
constexpr auto kOrgan = toneInstrument({ 0.006f, 0.1f, 1.0f, 0.05f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.19f,
    { { 0.5f, 0.35f, 0.0f }, { 1.0f, 0.50f, 0.0f }, { 1.5f, 0.28f, 0.0f }, { 2.0f, 0.24f, 0.0f }, { 4.0f, 0.12f, 0.0f }, { 6.0f, 0.07f, 0.15f } } }, 0.14f);
constexpr auto kChurchOrgan = toneInstrument({ 0.05f, 0.1f, 1.0f, 0.30f, Wave::saw, 0.10f, 0.5f, 2, 6.0f, 1800.0f, 0.0f, 0.0f, 0.0f, 0.24f,
    { { 0.5f, 0.28f, 0.0f }, { 1.0f, 0.40f, 0.0f }, { 2.0f, 0.30f, 0.0f }, { 3.0f, 0.12f, 0.0f }, { 4.0f, 0.14f, 0.0f }, { 8.0f, 0.05f, 0.0f } } }, 0.35f);
constexpr auto kReedOrgan = toneInstrument({ 0.03f, 0.1f, 1.0f, 0.08f, Wave::pulse, 0.32f, 0.28f, 2, 9.0f, 2600.0f, 0.0f, 0.0f, 6.0f, 0.28f, {} }, 0.12f);
constexpr auto kSynthBass = toneInstrument({ 0.003f, 0.9f, 0.45f, 0.06f, Wave::saw, 0.45f, 0.5f, 2, 5.0f, 500.0f, 2.2f, 0.0f, 0.0f, 0.83f,
    { { 1.0f, 0.35f, 0.0f } } }, 0.02f);
constexpr auto kBowed = toneInstrument({ 0.07f, 0.3f, 0.90f, 0.14f, Wave::saw, 0.40f, 0.5f, 1, 0.0f, 2100.0f, 0.3f, 0.015f, 26.0f, 0.46f, {} }, 0.22f);
constexpr auto kStrings = toneInstrument({ 0.12f, 0.3f, 0.92f, 0.32f, Wave::saw, 0.24f, 0.5f, 3, 13.0f, 1700.0f, 0.2f, 0.008f, 10.0f, 0.53f, {} }, 0.28f);
constexpr auto kChoir = toneInstrument({ 0.10f, 0.3f, 0.92f, 0.28f, Wave::pulse, 0.16f, 0.35f, 3, 11.0f, 850.0f, 0.1f, 0.03f, 16.0f, 0.39f,
    { { 1.0f, 0.25f, 0.0f } } }, 0.32f);
constexpr auto kTimpani = toneInstrument({ 0.001f, 1.6f, 0.0f, 0.8f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.44f,
    { { 1.0f, 0.70f, 0.0f }, { 1.5f, 0.35f, 0.9f }, { 1.99f, 0.22f, 0.6f }, { 2.44f, 0.15f, 0.4f }, { 0.55f, 0.20f, 0.12f } } }, 0.25f);
constexpr auto kOrchestraHit = toneInstrument({ 0.004f, 0.9f, 0.0f, 0.2f, Wave::saw, 0.34f, 0.5f, 3, 16.0f, 2600.0f, 0.8f, 0.10f, 0.0f, 0.73f, {} }, 0.30f);
constexpr auto kBrass = toneInstrument({ 0.035f, 0.35f, 0.80f, 0.09f, Wave::saw, 0.42f, 0.5f, 1, 0.0f, 1300.0f, 1.1f, 0.006f, 8.0f, 0.49f, {} }, 0.18f);
constexpr auto kBrassSection = toneInstrument({ 0.040f, 0.35f, 0.80f, 0.12f, Wave::saw, 0.25f, 0.5f, 3, 10.0f, 1500.0f, 1.0f, 0.006f, 6.0f, 0.53f, {} }, 0.20f);
constexpr auto kReed = toneInstrument({ 0.030f, 0.3f, 0.88f, 0.08f, Wave::pulse, 0.36f, 0.30f, 1, 0.0f, 1900.0f, 0.5f, 0.020f, 16.0f, 0.33f, {} }, 0.16f);
constexpr auto kClarinet = toneInstrument({ 0.030f, 0.3f, 0.92f, 0.07f, Wave::pulse, 0.36f, 0.50f, 1, 0.0f, 1500.0f, 0.3f, 0.010f, 6.0f, 0.29f, {} }, 0.16f);
constexpr auto kFlute = toneInstrument({ 0.045f, 0.3f, 0.92f, 0.09f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 2600.0f, 0.2f, 0.045f, 18.0f, 0.23f,
    { { 1.0f, 0.60f, 0.0f }, { 2.0f, 0.16f, 0.0f }, { 3.0f, 0.05f, 0.0f } } }, 0.22f);
constexpr auto kSquareLead = toneInstrument({ 0.004f, 0.4f, 0.85f, 0.07f, Wave::pulse, 0.36f, 0.5f, 2, 7.0f, 3800.0f, 0.4f, 0.0f, 8.0f, 0.25f, {} }, 0.10f);
constexpr auto kSawLead = toneInstrument({ 0.004f, 0.4f, 0.85f, 0.07f, Wave::saw, 0.34f, 0.5f, 3, 11.0f, 4200.0f, 0.4f, 0.0f, 8.0f, 0.30f, {} }, 0.10f);
constexpr auto kPad = toneInstrument({ 0.35f, 0.8f, 0.90f, 0.80f, Wave::saw, 0.20f, 0.5f, 3, 15.0f, 1000.0f, 0.4f, 0.0f, 6.0f, 0.61f,
    { { 1.0f, 0.20f, 0.0f } } }, 0.35f);
constexpr auto kCrystal = toneInstrument({ 0.003f, 2.5f, 0.15f, 0.9f, Wave::saw, 0.08f, 0.5f, 3, 14.0f, 2400.0f, 0.3f, 0.0f, 0.0f, 0.56f,
    { { 1.0f, 0.40f, 0.0f }, { 2.0f, 0.20f, 2.0f }, { 3.01f, 0.14f, 1.2f }, { 6.97f, 0.08f, 0.6f } } }, 0.35f);
constexpr auto kSteelDrum = toneInstrument({ 0.002f, 1.4f, 0.0f, 0.4f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.54f,
    { { 1.0f, 0.55f, 0.0f }, { 2.0f, 0.40f, 0.8f }, { 3.0f, 0.18f, 0.5f }, { 4.02f, 0.12f, 0.35f }, { 6.1f, 0.06f, 0.2f } } }, 0.18f);
constexpr auto kMelodicDrum = toneInstrument({ 0.001f, 0.5f, 0.0f, 0.3f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 1200.0f, 0.5f, 0.10f, 0.0f, 0.76f,
    { { 1.0f, 0.80f, 0.0f }, { 1.59f, 0.25f, 0.25f }, { 2.14f, 0.12f, 0.15f } } }, 0.12f);
constexpr auto kNoise = toneInstrument({ 0.20f, 1.0f, 0.70f, 0.50f, Wave::saw, 0.0f, 0.5f, 1, 0.0f, 1500.0f, 0.5f, 0.60f, 0.0f, 1.01f, {} }, 0.20f);

constexpr std::array<const Instrument*, 128> kPrograms {
    // Piano
    &kPiano, &kPiano, &kPiano, &kPiano, &kTinePiano, &kTinePiano, &kHarpsichord, &kClavinet,
    // Chromatic percussion
    &kGlockenspiel, &kGlockenspiel, &kGlockenspiel, &kVibraphone, &kMarimba, &kMarimba, &kTubularBells, &kKoto,
    // Organ
    &kOrgan, &kOrgan, &kOrgan, &kChurchOrgan, &kReedOrgan, &kReedOrgan, &kReedOrgan, &kReedOrgan,
    // Guitar
    &kNylon, &kSteel, &kJazzGuitar, &kCleanGuitar, &kCleanGuitar, &kOverdrive, &kDistortion, &kCleanGuitar,
    // Bass
    &kAcousticBass, &kFingerBass, &kPickBass, &kFretlessBass, &kSlapBass, &kSlapBass, &kSynthBass, &kSynthBass,
    // Strings
    &kBowed, &kBowed, &kBowed, &kBowed, &kStrings, &kPizzicato, &kHarp, &kTimpani,
    // Ensemble
    &kStrings, &kStrings, &kStrings, &kStrings, &kChoir, &kChoir, &kChoir, &kOrchestraHit,
    // Brass
    &kBrass, &kBrass, &kBrass, &kBrass, &kBrass, &kBrassSection, &kBrassSection, &kBrassSection,
    // Reed
    &kReed, &kReed, &kReed, &kReed, &kReed, &kReed, &kReed, &kClarinet,
    // Pipe
    &kFlute, &kFlute, &kFlute, &kFlute, &kFlute, &kFlute, &kFlute, &kFlute,
    // Synth lead
    &kSquareLead, &kSawLead, &kFlute, &kSawLead, &kSawLead, &kChoir, &kSawLead, &kSawLead,
    // Synth pad
    &kPad, &kPad, &kSawLead, &kChoir, &kPad, &kPad, &kPad, &kPad,
    // Synth effects
    &kCrystal, &kPad, &kCrystal, &kPad, &kCrystal, &kPad, &kPad, &kCrystal,
    // Ethnic
    &kSitar, &kBanjo, &kBanjo, &kKoto, &kMarimba, &kReed, &kBowed, &kReed,
    // Percussive
    &kGlockenspiel, &kSteelDrum, &kSteelDrum, &kMarimba, &kMelodicDrum, &kMelodicDrum, &kMelodicDrum, &kNoise,
    // Sound effects
    &kNoise, &kNoise, &kNoise, &kGlockenspiel, &kGlockenspiel, &kNoise, &kNoise, &kMelodicDrum,
};
} // namespace

const Instrument& instrumentFor(int midiProgram)
{
    return *kPrograms[static_cast<std::size_t>(std::clamp(midiProgram, 0, 127))];
}

bool isPluckedProgram(int midiProgram)
{
    return (midiProgram >= 24 && midiProgram <= 37) || (midiProgram >= 104 && midiProgram <= 107);
}

} // namespace toanjam
