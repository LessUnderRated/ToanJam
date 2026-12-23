#include <JuceHeader.h>

#include "FxSignals.h"
#include "fx/FxSession.h"
#include "fx/FxSongParts.h"
#include "fx/PresetMap.h"

namespace toanjam
{

namespace
{
using namespace fxtest;

// A folder of its own for every test, gone afterwards.
struct ScratchFolder
{
    ScratchFolder() { folder.createDirectory(); }
    ~ScratchFolder() { folder.deleteRecursively(); }
    juce::File folder = juce::File::createTempFile({});
};

void writeImpulse(const juce::File& file, int length = 2000, double rate = 48000.0)
{
    juce::AudioBuffer<float> impulse(1, length);
    for (int i = 0; i < length; ++i)
        impulse.setSample(0, i, i < 300 ? 0.0f : 0.8f * std::exp(-static_cast<float>(i - 300) * 0.01f)); // silence in front, as many files have
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    const auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
    writer->writeFromAudioSampleBuffer(impulse, 0, length);
}

class FxPresetTests final : public juce::UnitTest
{
public:
    FxPresetTests() : juce::UnitTest("Effects presets", "fx") {}

    void runTest() override
    {
        testFactory();
        testFiles();
        testLibrary();
        testImpulses();
        testSession();
        testMap();
        testSwitcher();
        testWithEngine();
        testSongPartsMenu();
    }

private:
    void testFactory()
    {
        beginTest("factory presets are equally loud and never clip");
        const auto guitar = guitarPhrase(48000.0), bass = bassPhrase(48000.0);
        juce::StringArray names;
        for (const auto& preset : factoryFxPresets())
        {
            names.addIfNotAlreadyThere(preset.name, true);
            expect(preset.note.isNotEmpty() && (preset.instrument == "Guitar" || preset.instrument == "Bass"), preset.name);
            FxChain chain;
            chain.setSettings(preset.settings, FxChain::Change::recall);
            chain.prepareToPlay(48000.0, 256);
            const auto& phrase = preset.instrument == "Bass" ? bass : guitar;
            juce::AudioBuffer<float> buffer(2, static_cast<int>(phrase.size()));
            for (int side = 0; side < 2; ++side)
                buffer.copyFrom(side, 0, phrase.data(), buffer.getNumSamples());
            juce::MidiBuffer midi;
            chain.processBlock(buffer, midi);
            const Signal left(buffer.getReadPointer(0), buffer.getReadPointer(0) + buffer.getNumSamples());
            const Signal right(buffer.getReadPointer(1), buffer.getReadPointer(1) + buffer.getNumSamples());
            expectWithinAbsoluteError(loudness(left, right, 48000.0), -18.0, 1.0, preset.name);
            expectLessThan(juce::jmax(peak(left), peak(right)), 0.9, preset.name);
        }
        expectEquals(names.size(), static_cast<int>(factoryFxPresets().size()));
        expect(names.size() >= 20);
    }

    void testFiles()
    {
        beginTest("presets survive a round trip through their files");
        for (const auto& preset : factoryFxPresets())
        {
            const auto again = presetFromJson(toJson(preset));
            expect(again && again->settings == preset.settings, preset.name);
            expect(again && again->name == preset.name && again->note == preset.note && again->instrument == preset.instrument);
        }
        auto random = getRandom();
        for (int i = 0; i < 200; ++i)
        {
            FxPreset preset { "Random", "Guitar", "A \"quoted\" note\n", {} };
            for (int p = 0; p < kFxParamCount; ++p)
            {
                const auto& info = infoFor(static_cast<FxParam>(p));
                preset.settings.set(static_cast<FxParam>(p), info.low + (info.high - info.low) * random.nextFloat());
            }
            for (auto& on : preset.settings.enabled)
                on = random.nextBool();
            for (int m = 0; m < 10; ++m)
                preset.settings.move(static_cast<FxModule>(random.nextInt(kFxModuleCount)), random.nextInt(kFxModuleCount));
            preset.settings.cabinetFile = "My cab.wav";
            const auto again = presetFromJson(toJson(preset));
            expect(again && again->settings == preset.settings && again->note == preset.note);
        }

        beginTest("odd files are read as far as they make sense");
        expect(!presetFromJson("") && !presetFromJson("not json") && !presetFromJson("{}") && !presetFromJson("[1, 2]") && !presetFromJson("{\"chain\": 3}"));
        const auto odd = presetFromJson(R"({"name": " Odd ", "chain": [
            {"module": "reverb", "on": true, "decay": 1e99, "type": "Hall", "mix": "lots"},
            {"module": "time machine", "on": true}, 5, null,
            {"module": "amp", "gain": -4, "voicing": "crunch", "unknown": 3},
            {"module": "cabinet", "file": "../../secret.wav", "lowCut": "1.2 kHz"}]})");
        expect(odd.has_value());
        const FxSettings initial;
        expectEquals(odd->name, juce::String("Odd"));
        expectEquals(odd->settings[FxParam::reverbDecay], infoFor(FxParam::reverbDecay).high);
        expect(odd->settings.choice<ReverbType>(FxParam::reverbType) == ReverbType::hall);
        expectEquals(odd->settings[FxParam::reverbMix], initial[FxParam::reverbMix]);
        expectEquals(odd->settings[FxParam::ampGain], 0.0f);
        expect(odd->settings.choice<AmpVoicing>(FxParam::ampVoicing) == AmpVoicing::crunch);
        expectEquals(odd->settings[FxParam::cabLowCut], infoFor(FxParam::cabLowCut).high);
        expect(!odd->settings.cabinetFile.containsAnyOf("/\\"), "a preset cannot point out of its folder");
        expectEquals(odd->settings.positionOf(FxModule::reverb), 1);
        expectEquals(odd->settings.positionOf(FxModule::amp), 2);
        expectEquals(odd->settings.positionOf(FxModule::input), 0);
        expectEquals(odd->settings.positionOf(FxModule::output), kFxModuleCount - 1);
        auto everyModule = odd->settings.order;
        std::sort(everyModule.begin(), everyModule.end());
        expect(std::adjacent_find(everyModule.begin(), everyModule.end()) == everyModule.end(), "every module is there once");
        const auto notANumber = presetFromJson(R"({"chain": [{"module": "amp", "gain": 1e999}]})");
        expect(!notANumber || std::isfinite(notANumber->settings[FxParam::ampGain]));

        beginTest("values are typed the way they are shown");
        for (int p = 0; p < kFxParamCount; ++p)
        {
            const auto param = static_cast<FxParam>(p);
            const auto& info = infoFor(param);
            for (const auto t : { 0.0f, 0.3f, 0.77f, 1.0f })
            {
                const auto value = info.isChoice() ? std::round(info.low + t * (info.high - info.low)) : info.low + t * (info.high - info.low);
                const auto typed = valueFromText(param, textFor(param, value));
                expect(typed && std::abs(*typed - value) <= 0.06f * juce::jmax(1.0f, std::abs(value)), textFor(param, value));
            }
        }
        expectEquals(*valueFromText(FxParam::delayTime, "0.5 s"), 500.0f);
        expectEquals(*valueFromText(FxParam::cabHighCut, "8k"), 8000.0f);
        expect(!valueFromText(FxParam::ampGain, "loud"));
    }

    void testLibrary()
    {
        beginTest("saving, renaming, copying and deleting");
        const ScratchFolder scratch;
        const auto folder = scratch.folder.getChildFile("Presets");
        FxPresetLibrary library(folder);
        const auto factory = library.entries().size();
        expect(!folder.exists(), "nothing is created before it is needed");

        auto preset = factoryFxPresets()[2];
        expect(library.save(preset).failed(), "factory presets cannot be written over");
        preset.name = "Mine: 50/50?"; // not a legal file name
        preset.settings.set(FxParam::ampGain, 7.3f);
        expect(library.save(preset).wasOk());
        expect(library.find("mine: 50/50?") != nullptr && library.find("Mine: 50/50?")->preset.settings == preset.settings);
        preset.settings.set(FxParam::ampGain, 1.0f);
        expect(library.save(preset).wasOk());
        expectEquals(library.entries().size(), factory + 1);

        juce::String copy;
        expect(library.duplicate("Mine: 50/50?", copy).wasOk());
        expect(library.duplicate("Glass Chorus", copy).wasOk());
        expectEquals(copy, juce::String("Glass Chorus 2"));
        expect(library.duplicate(copy, copy).wasOk());
        expectEquals(copy, juce::String("Glass Chorus 3"));

        expect(library.rename("Glass Chorus", "Other").failed());
        expect(library.rename("Glass Chorus 2", "Surf Shack").failed());
        expect(library.rename("Glass Chorus 2", "  ").failed());
        expect(library.rename("Glass Chorus 2", "GLASS CHORUS 2").wasOk());
        expect(library.rename("GLASS CHORUS 2", "Ice").wasOk());
        expect(library.find("Ice") != nullptr && library.find("Glass Chorus 2") == nullptr);

        const FxPresetLibrary again(folder); // what the next start finds
        expectEquals(again.entries().size(), library.entries().size());
        expect(again.find("Ice") != nullptr && again.find("Ice")->preset.settings == factoryFxPresets()[4].settings);

        expect(library.remove("Ice").wasOk() && library.find("Ice") == nullptr);
        expect(library.remove("Surf Shack").failed());
        expect(library.save(FxPreset {}).failed());
        folder.getChildFile("broken.json").replaceWithText("{");
        library.refresh();
        expect(library.find("broken") == nullptr);
    }

    void testImpulses()
    {
        beginTest("an exported preset takes its impulse response along");
        const ScratchFolder scratch;
        const auto wav = scratch.folder.getChildFile("my cab.wav");
        writeImpulse(wav);
        FxSession here(scratch.folder.getChildFile("here"));
        expect(here.loadImpulse(wav).wasOk());
        expect(!here.chain()->isImpulseMissing());
        expectEquals(here.settings().cabinetFile, juce::String("my cab.wav"));
        expect(here.saveAs("With my cab").wasOk());
        const auto exported = scratch.folder.getChildFile("exported.json");
        expect(here.exportTo(exported).wasOk());

        FxSession there(scratch.folder.getChildFile("there"));
        expect(there.importFrom(exported).wasOk());
        expectEquals(there.presetName(), juce::String("With my cab"));
        expect(!there.chain()->isImpulseMissing());
        expect(there.library().impulseFolder().getChildFile("my cab.wav").hasIdenticalContentTo(wav));
        expect(there.importFrom(exported).wasOk());
        expectEquals(there.presetName(), juce::String("With my cab 2"));
        expectEquals(there.library().impulseFolder().getNumberOfChildFiles(juce::File::findFiles), 1);

        beginTest("a missing or unusable impulse response is said to be so");
        there.library().impulseFolder().getChildFile("my cab.wav").deleteFile();
        FxSession later(scratch.folder.getChildFile("there"));
        later.load("With my cab");
        expect(later.chain()->isImpulseMissing());
        later.load("Plain and Dry");
        expect(!later.chain()->isImpulseMissing());
        expect(later.loadImpulse(exported).failed());
        expect(later.loadImpulse(scratch.folder.getChildFile("nothing.wav")).failed());

        beginTest("the same file sounds the same at any rate, without the silence in front");
        const auto samples = fx::readImpulse(wav);
        expect(samples.has_value());
        expectGreaterThan(samples->taps.front(), 0.5f);
        const auto slow = fx::fitImpulse(*samples, 48000.0), fast = fx::fitImpulse(*samples, 96000.0);
        expectWithinAbsoluteError(static_cast<double>(fast.size()) / static_cast<double>(slow.size()), 2.0, 0.01);
        auto slowSum = 0.0, fastSum = 0.0;
        for (const auto tap : slow)
            slowSum += tap;
        for (const auto tap : fast)
            fastSum += tap;
        expectWithinAbsoluteError(fastSum / slowSum, 1.0, 0.05);
    }

    void testSession()
    {
        beginTest("unsaved changes are noticed, kept and can be undone");
        const ScratchFolder scratch;
        FxSession session(scratch.folder);
        const auto first = session.presetName();
        expect(!session.isDirty() && session.isFactory());
        session.set(FxParam::ampGain, 9.0f);
        expect(session.isDirty());
        session.set(FxParam::ampGain, factoryFxPresets()[0].settings[FxParam::ampGain]);
        expect(!session.isDirty(), "turning a knob back is no change");
        session.set(FxParam::ampGain, 9.0f);
        session.step(1);
        expect(!session.isDirty() && session.presetName() == factoryFxPresets()[1].name);
        session.step(-1);
        expect(session.isDirty() && session.presetName() == first);
        expectEquals(session.settings()[FxParam::ampGain], 9.0f);
        session.revert();
        expect(!session.isDirty());
        session.step(-1);
        expectEquals(session.presetName(), session.library().entries().back().preset.name);
        expect(!session.load("No such preset"));

        beginTest("saving over a factory preset asks for a name of its own");
        session.load(first);
        session.setOn(FxModule::delay, true);
        expect(session.save().failed());
        expect(session.saveAs("Own").wasOk());
        expect(!session.isDirty() && !session.isFactory());
        session.move(FxModule::delay, 1);
        expect(session.isDirty() && session.save().wasOk() && !session.isDirty());
        session.load(first);
        expect(!session.isDirty(), "the original is as it was");

        beginTest("two versions to compare");
        session.load("Own");
        session.copyToOtherSlot();
        session.set(FxParam::ampGain, 10.0f);
        session.selectSlot(1);
        expect(!session.isDirty());
        session.load("Tight Palm");
        session.selectSlot(0);
        expectEquals(session.settings()[FxParam::ampGain], 10.0f);
        expectEquals(session.presetName(), juce::String("Own"));
        session.selectSlot(1);
        expectEquals(session.presetName(), juce::String("Tight Palm"));

        beginTest("renaming and deleting the loaded preset");
        session.selectSlot(0);
        juce::String renamed;
        session.onRenamed = [&](const juce::String& from, const juce::String& to) { renamed = from + ">" + to; };
        expect(session.rename("Better").wasOk());
        expectEquals(session.presetName(), juce::String("Better"));
        expectEquals(renamed, juce::String("Own>Better"));
        expect(session.isDirty(), "unsaved changes stay");
        expect(session.remove().wasOk());
        expect(session.library().find(session.presetName()) != nullptr && !session.isDirty());

        beginTest("the last sound is there again at the next start");
        session.load("Slow Tide");
        session.set(FxParam::delayMix, 77.0f);
        const auto state = session.saveState();
        FxSession next(scratch.folder);
        next.restoreState(state);
        expect(next.presetName() == "Slow Tide" && next.settings() == session.settings() && next.isDirty());
        next.restoreState("rubbish");
        expectEquals(next.presetName(), juce::String("Slow Tide"));

        beginTest("bypass plays the plain guitar and keeps the settings");
        const auto before = session.settings();
        session.setBypassed(true);
        expect(session.settings() == before);
        expectEquals(session.chain()->getLatencySamples(), 0);
        session.setBypassed(false);
        expect(session.chain()->settings() == before);
    }

    // Intro 0-1, verse 2-3 (repeated), chorus 4-5, verse 6-7, chorus 8-9; two seconds a bar.
    static CompiledScore song(Score& score)
    {
        score = makeEmptyScore(10);
        const auto label = [&](int measure, const char* text) { score.measures[static_cast<std::size_t>(measure)].label = text; };
        label(0, "Intro");
        label(2, "Verse");
        label(4, "Chorus");
        label(6, "Verse");
        label(8, "Chorus");
        score.measures[2].repeatOpen = true;
        score.measures[3].repeatCloseCount = 2;
        return compileScore(score);
    }

    void testMap()
    {
        beginTest("places of a song, through repeats");
        Score score;
        const auto compiled = song(score);
        PresetMap map;
        map.set({ -1, "Verse", 0, "Morning Window" });
        map.set({ -1, "Chorus", 0, "Big Stage Rhythm" });
        map.set({ -1, "Chorus", 2, "Singing Lead" });
        map.set({ 3, {}, 0, "Edge of Blue" });
        const auto cues = cuesFor(map, compiled.song, compiled.timeline);
        const std::vector<PresetCue> expected { { 4.0, "Morning Window" }, { 6.0, "Edge of Blue" }, { 8.0, "Morning Window" }, { 10.0, "Edge of Blue" },
                                                { 12.0, "Big Stage Rhythm" }, { 16.0, "Morning Window" }, { 20.0, "Singing Lead" } };
        expectEquals(cues.size(), expected.size());
        for (std::size_t i = 0; i < juce::jmin(cues.size(), expected.size()); ++i)
        {
            expectWithinAbsoluteError(cues[i].timeSec, expected[i].timeSec, 1.0e-6);
            expectEquals(cues[i].preset, expected[i].preset);
        }
        map.set({ 4, {}, 0, "Night Flight" }); // the same moment as a chorus
        expectEquals(cuesFor(map, compiled.song, compiled.timeline)[4].preset, juce::String("Night Flight"));

        beginTest("a map survives the project file");
        const auto text = juce::JSON::toString(map.toVar());
        expect(PresetMap::fromVar(juce::JSON::parse(text)) == map);
        expect(PresetMap::fromVar({}).entries.empty() && PresetMap::fromVar("x").entries.empty());
        expect(PresetMap::fromVar(juce::JSON::parse(R"([{"preset": "Nowhere"}, 3, {"measure": -5, "preset": "x"}])")).entries.empty());
        map.set({ 4, {}, 0, {} });
        expectEquals(map.entries.size(), static_cast<std::size_t>(4));
    }

    void testSwitcher()
    {
        beginTest("presets follow the playhead, also after seeking and round a loop");
        const ScratchFolder scratch;
        FxSession session(scratch.folder);
        PresetSwitcher switcher(session);
        Score score;
        auto compiled = song(score);
        switcher.setSong(std::make_shared<const Song>(compiled.song), compiled.timeline);
        session.load("Plain and Dry");
        PresetMap map;
        map.set({ -1, "Verse", 0, "Morning Window" });
        map.set({ -1, "Chorus", 0, "Big Stage Rhythm" });
        switcher.setMap(map);

        const LoopRegion none;
        const auto presetAt = [&](double sec, bool playing = false, const LoopRegion& loop = {}, double rate = 1.0)
        {
            switcher.update(sec, rate, playing, loop);
            return session.presetName();
        };
        expectEquals(presetAt(0.0), juce::String("Plain and Dry"));
        expectEquals(presetAt(3.8, true), juce::String("Plain and Dry"));
        expectEquals(presetAt(3.95, true), juce::String("Morning Window"), "just ahead of the first beat");
        expectEquals(presetAt(12.0), juce::String("Big Stage Rhythm"));
        expectEquals(presetAt(3.95), juce::String("Plain and Dry"), "stopped, it does not look ahead; back at the start is the first sound");
        expectEquals(presetAt(3.95, true, none, 0.5), juce::String("Plain and Dry"), "slower playback looks less far ahead");

        const LoopRegion loop { 5.0, 13.0, true }; // from the verse into the chorus
        expectEquals(presetAt(5.0, true, loop), juce::String("Morning Window"));
        expectEquals(presetAt(12.1, true, loop), juce::String("Big Stage Rhythm"));
        expectEquals(presetAt(12.8, true, loop), juce::String("Big Stage Rhythm"));
        expectEquals(presetAt(12.95, true, loop), juce::String("Morning Window"), "ready when the loop comes round");
        expectEquals(presetAt(5.01, true, loop), juce::String("Morning Window"));

        beginTest("what is changed by hand stays until the next part");
        session.set(FxParam::ampGain, 8.0f);
        presetAt(7.0, true, loop);
        expectEquals(session.settings()[FxParam::ampGain], 8.0f);
        session.load("Fuzz Garden");
        expectEquals(presetAt(7.5, true, loop), juce::String("Fuzz Garden"));
        presetAt(12.5, true, loop);
        expectEquals(presetAt(5.5, true, loop), juce::String("Morning Window"));
        expectEquals(session.settings()[FxParam::ampGain], 8.0f, "and the change is there again");

        beginTest("edits to song and map");
        auto edited = 0;
        switcher.onMapEdited = [&] { ++edited; };
        session.load("Fuzz Garden");
        switcher.setSong(std::make_shared<const Song>(compiled.song), compiled.timeline);
        expectEquals(presetAt(5.6, true), juce::String("Fuzz Garden"), "an edit elsewhere leaves the sound alone");
        switcher.edit({ -1, "Verse", 0, "Velvet Room" });
        expectEquals(presetAt(5.7, true), juce::String("Velvet Room"), "a new choice for this part is heard at once");
        expectEquals(edited, 1);
        switcher.edit({ -1, "Verse", 0, "Velvet Room" });
        expectEquals(edited, 1);
        expectEquals(presetAt(1.0), juce::String("Plain and Dry"));

        session.load("Velvet Room");
        session.duplicate();
        switcher.edit({ -1, "Verse", 0, session.presetName() });
        expect(session.rename("Dark").wasOk());
        expectEquals(switcher.map().entries.front().preset, juce::String("Dark"));
        expectEquals(edited, 3);
        session.load("Plain and Dry");
        switcher.setMap({});
        expectEquals(presetAt(13.0, true), juce::String("Plain and Dry"));

        map.entries.front().preset = "Gone";
        switcher.setMap(map);
        expectEquals(presetAt(5.0), juce::String("Plain and Dry"), "a preset that is missing changes nothing");
    }

    void testWithEngine()
    {
        beginTest("with the real engine the new sound is there on the beat");
        const ScratchFolder scratch;
        FxSession session(scratch.folder);
        PresetSwitcher switcher(session);
        Score score;
        auto compiled = song(score);
        const auto played = std::make_shared<const Song>(compiled.song);
        TransportEngine engine(TransportEngine::Output::manual);
        engine.setSong(played);
        switcher.setSong(played, compiled.timeline);

        // The chorus plays a preset of its own that is 20 dB quieter than the plain one.
        session.load("Plain and Dry");
        session.set(FxParam::outputLevel, -20.0f);
        expect(session.saveAs("Quiet").wasOk());
        session.load("Plain and Dry");
        session.revert();
        switcher.edit({ -1, "Chorus", 0, "Quiet" });
        engine.setMonitoringEnabled(true);
        engine.setInsert(ChannelId::playAlong, session.chain());
        engine.setChannel(ChannelId::track(0), { 0.0f, 0.0f, true, false });

        const auto rate = engine.getSampleRate();
        juce::AudioBuffer<float> input(2, 512), output(2, 512);
        engine.seek(11.0);
        engine.play();
        auto phase = 0.0;
        std::vector<std::pair<double, double>> levels; // time, level
        for (int block = 0; block < static_cast<int>(2.0 * rate / 512); ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                phase += 220.0 / rate;
                const auto x = 0.1f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * phase));
                input.setSample(0, i, x);
                input.setSample(1, i, x);
            }
            switcher.update(engine); // as often as the screen is drawn
            engine.render(output, &input);
            levels.push_back({ engine.getPositionSec(), toDb(output.getRMSLevel(0, 0, 512)) });
        }
        engine.setInsert(ChannelId::playAlong, nullptr);
        const auto levelAt = [&](double sec)
        {
            for (const auto& [time, level] : levels)
                if (time >= sec)
                    return level;
            return 0.0;
        };
        expectEquals(session.presetName(), juce::String("Quiet"));
        expectWithinAbsoluteError(session.chain()->tempo(), 120.0, 0.01);
        engine.setPlaybackRate(0.5);
        switcher.update(engine);
        expectWithinAbsoluteError(session.chain()->tempo(), 60.0, 0.01, "echoes follow the slowed down song");
        const auto loud = levelAt(11.5);
        expectWithinAbsoluteError(levelAt(11.88), loud, 1.0, "nothing changes too early");
        expectWithinAbsoluteError(levelAt(12.02), loud - 20.0, 1.5, "all of it has changed on the beat");
    }

    void testSongPartsMenu()
    {
        beginTest("the menu ties presets to the part at the playhead");
        const ScratchFolder scratch;
        FxSession session(scratch.folder);
        PresetSwitcher switcher(session);
        Score score;
        auto compiled = song(score);
        switcher.setSong(std::make_shared<const Song>(compiled.song), compiled.timeline);
        session.load("Singing Lead");
        const auto choose = [&](double sec, const juce::String& text)
        {
            const auto menu = songPartsMenu(switcher, session, score, compiled.timeline, sec);
            for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
                if (it.getItem().text.startsWith(text) && it.getItem().action != nullptr)
                {
                    it.getItem().action();
                    return true;
                }
            return false;
        };
        expect(choose(20.5, "Only in this Chorus, 2 of 2"));
        expect(choose(0.5, "In Intro"));
        expect(choose(10.5, "From measure 4"));
        expectEquals(switcher.cues().size(), static_cast<std::size_t>(4)); // measure 4 is played twice
        expect(choose(0.5, "In Intro"), "choosing it again takes it away");
        expectEquals(switcher.map().entries.size(), static_cast<std::size_t>(2));
        expect(choose(0.0, "Remove from the song"));
        expectEquals(switcher.map().entries.size(), static_cast<std::size_t>(1));
    }
};

FxPresetTests fxPresetTests;
} // namespace
} // namespace toanjam
