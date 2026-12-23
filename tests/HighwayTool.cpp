#include "HighwayTool.h"

#include <iostream>

#include "HighwayAudit.h"
#include "HighwayDemoSong.h"
#include "formats/ScoreFormats.h"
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
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(source);
    if (!file.hasFileExtension("psarc"))
    {
        const auto imported = importScore(file);
        if (imported.score)
            return compileScore(*imported.score).song;
        std::cerr << source << ": " << imported.error << std::endl;
        return std::nullopt;
    }
    auto result = ingest::loadImportedSong(file);
    if (!result.ok())
    {
        std::cerr << source << ": " << result.error << std::endl;
        return std::nullopt;
    }
    return std::move(result.song);
}

HighwaySettings settingsFrom(const juce::StringArray& arguments)
{
    HighwaySettings settings;
    settings.look = arguments.contains("lane") ? HighwayLook::lane : HighwayLook::stage;
    settings.cameraHeight = arguments.contains("high") ? HighwayCameraHeight::high : HighwayCameraHeight::low;
    settings.camera = arguments.contains("follow") ? HighwayCamera::followHand : HighwayCamera::still;
    settings.glow = arguments.contains("glow") ? HighwayGlow::soft : HighwayGlow::none;
    settings.backdrop = arguments.contains("snow") ? HighwayBackdrop::snow : HighwayBackdrop::stars;
    settings.leftHanded = arguments.contains("left");
    settings.lowStringAtBottom = arguments.contains("invert");
    settings.colourBlindPalette = arguments.contains("colourblind");
    settings.ghostNotes = arguments.contains("ghost");
    settings.visibleSeconds = option(arguments, "seconds", juce::String(settings.visibleSeconds)).getFloatValue();
    settings.revealSeconds = option(arguments, "reveal", juce::String(settings.revealSeconds)).getFloatValue();
    settings.noteTransparency = option(arguments, "transparency", juce::String(settings.noteTransparency)).getFloatValue();
    settings.stringTransparency = option(arguments, "stringtransparency", "0").getFloatValue();
    settings.gridBrightness = option(arguments, "grid", "1").getFloatValue();
    settings.stringBrightness = option(arguments, "strings", "1").getFloatValue();
    return settings;
}

std::vector<double> timesFrom(const juce::StringArray& arguments)
{
    std::vector<double> times;
    if (const auto list = option(arguments, "times", {}); list.isNotEmpty())
        for (const auto& time : juce::StringArray::fromTokens(list, ",", {}))
            times.push_back(time.getDoubleValue());
    else
        for (auto t = option(arguments, "from", "4").getDoubleValue(); t <= option(arguments, "to", "4").getDoubleValue() + 1.0e-6;
             t += juce::jmax(0.001, option(arguments, "step", "0.5").getDoubleValue()))
            times.push_back(t);
    return times;
}

bool save(const juce::Image& image, const juce::File& file)
{
    file.getParentDirectory().createDirectory();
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

// Checks the busiest ten seconds of every track in both looks, at both camera heights and
// at three window shapes.
int audit(const juce::String& source, HighwaySettings settings)
{
    constexpr double kBusySec = 10.0;
    juce::StringArray sources { source };
    if (const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(source); folder.isDirectory())
    {
        sources.clear();
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.psarc"))
            sources.add(file.getFullPathName());
    }

    int touched = 0, hidden = 0, numbers = 0, failed = 0;
    std::array<HighwayAudit, 2> byHeight;
    for (const auto& name : sources)
    {
        const auto song = loadSource(name);
        failed += song ? 0 : 1;
        for (std::size_t i = 0; song && i < song->tracks.size(); ++i)
        {
            const auto prepared = highway::prepareSong(*song, i);
            const auto busy = densestMoment(prepared->track, kBusySec);
            const auto bends = std::count_if(prepared->track.notes.begin(), prepared->track.notes.end(),
                                             [](const auto& note) { return note.bendCount > 0; });
            HighwayAudit sum;
            for (const auto look : { HighwayLook::stage, HighwayLook::lane })
                for (const auto height : { HighwayCameraHeight::low, HighwayCameraHeight::high })
                    for (const auto size : { juce::Point<int>(860, 400), juce::Point<int>(1280, 500), juce::Point<int>(1900, 800) })
                    {
                        settings.look = look;
                        settings.cameraHeight = height;
                        const auto result = auditHighway(*prepared, settings, size.x, size.y, busy - 1.0, busy + kBusySec, 0.05);
                        sum.add(result);
                        byHeight[height == HighwayCameraHeight::low ? 0 : 1].add(result);
                    }
            touched += sum.touched;
            hidden += sum.nextHidden;
            numbers += sum.numbers;
            std::cout << song->title << " / " << song->tracks[i].name << ": busiest at " << juce::roundToInt(busy) << " s, " << bends
                      << " bends, touched " << sum.touched << " of " << sum.numbers << ", next hidden " << sum.nextHidden << ", shown "
                      << sum.percentShown() << "%" << std::endl;
        }
    }
    std::cout << "ALL: " << sources.size() << " songs, " << failed << " not loaded; numbers touched " << touched << " of " << numbers
              << ", next event hidden " << hidden << " times; shown within 2 s " << byHeight[0].percentShown() << "% low camera, "
              << byHeight[1].percentShown() << "% high camera" << std::endl;
    return touched + hidden + failed == 0 ? 0 : 1;
}
} // namespace

int runHighwayTool(const juce::StringArray& arguments)
{
    if (arguments.size() < 2)
    {
        std::cerr << "usage: --highway <song file | demo | dense> <output folder> [options]" << std::endl;
        return 1;
    }
    const auto settings = settingsFrom(arguments);
    if (arguments.contains("audit"))
        return audit(arguments[0], settings);

    const auto song = loadSource(arguments[0]);
    if (!song)
        return 1;
    HighwayCapture capture;
    if (!capture.isReady())
    {
        std::cerr << "no OpenGL 3.2 context" << std::endl;
        return 1;
    }

    const auto trackIndex = option(arguments, "track", "0").getIntValue();
    const auto size = option(arguments, "size", "1280x500");
    const auto width = size.upToFirstOccurrenceOf("x", false, false).getIntValue();
    const auto height = size.fromFirstOccurrenceOf("x", false, false).getIntValue();
    const auto times = timesFrom(arguments);
    HighwayCapture::Moment moment;
    moment.countInBeats = option(arguments, "count", "0").getIntValue();
    if (const auto loop = option(arguments, "loop", {}); loop.isNotEmpty())
        moment.loop = { loop.upToFirstOccurrenceOf("-", false, false).getDoubleValue(),
                        loop.fromFirstOccurrenceOf("-", false, false).getDoubleValue(), true };

    capture.setSong(*song, static_cast<std::size_t>(trackIndex));
    if (arguments.contains("bench"))
    {
        moment.timeSec = times.front();
        return benchmark(capture, moment, width, height, settings);
    }

    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(arguments[1]);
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
