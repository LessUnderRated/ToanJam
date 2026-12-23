#include "HighwayTool.h"

#include <iostream>

#include "HighwayAudit.h"
#include "HighwayDemoSong.h"
#include "highway/HighwayCapture.h"
#include "ingest/CdlcLoader.h"

namespace toanjam
{

namespace
{
juce::String option(const juce::StringArray& arguments, const juce::String& name, const juce::String& fallback)
{
    for (const auto& argument : arguments)
        if (argument.startsWith(name + "="))
            return argument.fromFirstOccurrenceOf("=", false, false);
    return fallback;
}

std::optional<Song> loadSource(const juce::String& source)
{
    if (source == "demo")
        return makeHighwayDemoSong();
    if (source == "dense")
        return makeDenseHighwaySong();
    auto result = ingest::loadCdlcFromFile(juce::File::getCurrentWorkingDirectory().getChildFile(source));
    if (!result.ok())
    {
        std::cerr << result.error << std::endl;
        return std::nullopt;
    }
    return std::move(result.song);
}

void describe(const Song& song)
{
    std::cout << song.artist << " - " << song.title << ", " << song.durationSec() << " s, " << song.beats.size()
              << " beats, " << song.sections.size() << " sections" << std::endl;
    for (std::size_t i = 0; i < song.tracks.size(); ++i)
        std::cout << "  track " << i << ": " << song.tracks[i].name << ", " << song.tracks[i].notes.size() << " notes, "
                  << song.tracks[i].handPositions.size() << " hand positions, " << song.tracks[i].chordTemplates.size()
                  << " chords" << std::endl;
}

bool save(const juce::Image& image, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream stream(file);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
}

int benchmark(HighwayCapture& capture, HighwayCapture::Moment moment, int width, int height, const HighwaySettings& settings)
{
    std::vector<double> cpu, gpu;
    for (int i = 0; i < 300; ++i)
    {
        capture.render(moment, width, height, settings);
        const auto& times = capture.lastTimes();
        if (i >= 10) // the first few fill caches
        {
            cpu.push_back(times.buildMs + times.submitMs);
            gpu.push_back(times.gpuMs);
        }
        moment.timeSec += 1.0 / 60.0;
    }
    const auto report = [](const char* name, std::vector<double>& ms)
    {
        std::sort(ms.begin(), ms.end());
        std::cout << name << " ms: median " << ms[ms.size() / 2] << ", 95% " << ms[ms.size() * 95 / 100] << ", worst "
                  << ms.back() << std::endl;
    };
    report("CPU", cpu);
    report("GPU wait", gpu);
    return 0;
}

// Checks every track of a song from start to end, and its busiest ten seconds in detail.
int audit(const Song& song, const HighwaySettings& settings, int width, int height)
{
    constexpr double kBusySec = 10.0;
    for (std::size_t i = 0; i < song.tracks.size(); ++i)
    {
        const auto prepared = highway::prepareSong(song, i);
        const auto busy = densestMoment(prepared->track, kBusySec);
        const auto all = auditHighway(*prepared, settings, width, height, 0.0, song.durationSec(), 0.25);
        const auto dense = auditHighway(*prepared, settings, width, height, busy, busy + kBusySec, 0.02);
        for (const auto& [name, result] : { std::pair { "whole", &all }, std::pair { "busiest", &dense } })
            std::cout << "track " << i << " " << name << ": touched " << result->touched << " of " << result->numbers
                      << ", next hidden " << result->nextHidden << ", shown within 2 s " << result->percentShown()
                      << "%, smallest next " << juce::String(result->smallestNextPx, 1) << " px" << std::endl;
        std::cout << "  busiest ten seconds start at " << busy << std::endl;
    }
    return 0;
}
} // namespace

int runHighwayTool(const juce::StringArray& arguments)
{
    if (arguments.size() < 2)
    {
        std::cerr << "usage: --highway <song.psarc | demo | dense> <output folder> [options]" << std::endl;
        return 1;
    }
    const auto song = loadSource(arguments[0]);
    if (!song)
        return 1;
    describe(*song);

    HighwaySettings settings;
    settings.visibleSeconds = option(arguments, "seconds", juce::String(settings.visibleSeconds)).getFloatValue();
    settings.cameraHeight = arguments.contains("high") ? HighwayCameraHeight::high : HighwayCameraHeight::low;
    settings.revealSeconds = option(arguments, "reveal", juce::String(settings.revealSeconds)).getFloatValue();
    settings.gridBrightness = option(arguments, "grid", "1").getFloatValue();
    settings.stringBrightness = option(arguments, "strings", "1").getFloatValue();
    settings.glow = arguments.contains("glow") ? HighwayGlow::soft : HighwayGlow::none;
    settings.look = arguments.contains("lane") ? HighwayLook::lane : HighwayLook::stage;
    settings.camera = arguments.contains("follow") ? HighwayCamera::followHand : HighwayCamera::still;
    settings.leftHanded = arguments.contains("left");
    settings.lowStringAtBottom = arguments.contains("invert");
    settings.colourBlindPalette = arguments.contains("colourblind");
    settings.ghostNotes = arguments.contains("ghost");

    HighwayCapture::Moment moment;
    moment.countInBeats = option(arguments, "count", "0").getIntValue();
    if (const auto loop = option(arguments, "loop", {}); loop.isNotEmpty())
        moment.loop = { loop.upToFirstOccurrenceOf("-", false, false).getDoubleValue(),
                        loop.fromFirstOccurrenceOf("-", false, false).getDoubleValue(), true };

    std::vector<double> times;
    if (const auto list = option(arguments, "times", {}); list.isNotEmpty())
        for (const auto& time : juce::StringArray::fromTokens(list, ",", {}))
            times.push_back(time.getDoubleValue());
    else
        for (auto t = option(arguments, "from", "4").getDoubleValue(); t <= option(arguments, "to", "4").getDoubleValue() + 1.0e-6;
             t += juce::jmax(0.001, option(arguments, "step", "0.5").getDoubleValue()))
            times.push_back(t);

    const auto size = option(arguments, "size", "1280x720");
    const auto width = size.upToFirstOccurrenceOf("x", false, false).getIntValue();
    const auto height = size.fromFirstOccurrenceOf("x", false, false).getIntValue();
    const auto trackIndex = option(arguments, "track", "0").getIntValue();

    if (arguments.contains("audit"))
        return audit(*song, settings, width, height);

    HighwayCapture capture;
    if (!capture.isReady())
    {
        std::cerr << "no OpenGL 3.2 context" << std::endl;
        return 1;
    }
    capture.setSong(*song, static_cast<std::size_t>(trackIndex));
    if (arguments.contains("bench"))
    {
        moment.timeSec = times.front();
        return benchmark(capture, moment, width, height, settings);
    }

    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(arguments[1]);
    folder.createDirectory();
    const auto name = juce::File::createLegalFileName(arguments[0].fromLastOccurrenceOf("/", false, false)
                                                          .upToLastOccurrenceOf(".psarc", false, false))
                    + "-" + juce::String(trackIndex);
    const auto columns = option(arguments, "sheet", "0").getIntValue();
    const auto rows = columns > 0 ? (static_cast<int>(times.size()) + columns - 1) / columns : 0;
    juce::Image sheet(juce::Image::RGB, juce::jmax(1, width * columns), juce::jmax(1, height * rows), true);
    for (std::size_t i = 0; i < times.size(); ++i)
    {
        moment.timeSec = times[i];
        const auto image = capture.render(moment, width, height, settings);
        if (columns <= 0)
        {
            save(image, folder.getChildFile(name + "-" + juce::String(times[i], 2) + ".png"));
            continue;
        }
        juce::Graphics g(sheet);
        const auto x = static_cast<int>(i) % columns * width;
        const auto y = static_cast<int>(i) / columns * height;
        g.drawImageAt(image, x, y);
        g.setColour(juce::Colours::white);
        g.setFont(16.0f);
        g.drawText(juce::String(times[i], 2) + " s", x + 8, y + 6, 100, 20, juce::Justification::left);
    }
    if (columns > 0)
        save(sheet, folder.getChildFile(name + "-sheet.png"));
    std::cout << times.size() << " pictures in " << folder.getFullPathName() << std::endl;
    return 0;
}

} // namespace toanjam
