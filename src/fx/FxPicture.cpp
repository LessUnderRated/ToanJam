#include "fx/FxPicture.h"

#include <cmath>
#include <complex>

#include "app/Theme.h"
#include "fx/dsp/Amp.h"
#include "fx/dsp/CabinetImpulse.h"
#include "fx/dsp/Clipping.h"
#include "fx/dsp/Tone.h"

namespace toanjam
{

namespace
{
constexpr auto kPi = juce::MathConstants<float>::pi;
constexpr double kLowHz = 40.0;
constexpr double kHighHz = 12000.0;
constexpr int kImpulsePoints = 120;

double hzAt(double position) { return kLowHz * std::pow(kHighHz / kLowHz, position); }
double positionOf(double hz) { return std::log(hz / kLowHz) / std::log(kHighHz / kLowHz); }

void addWave(juce::Path& path, juce::Rectangle<float> area, float turns, float shift)
{
    for (int i = 0; i <= 24; ++i)
    {
        const auto t = static_cast<float>(i) / 24.0f;
        const juce::Point<float> at(area.getX() + t * area.getWidth(),
                                    area.getCentreY() - 0.5f * area.getHeight() * std::sin(2.0f * kPi * (t * turns + shift)));
        if (i == 0)
            path.startNewSubPath(at);
        else
            path.lineTo(at);
    }
}

void drawCurve(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, const std::function<float(float)>& yAt, float thickness = 2.0f)
{
    juce::Path path;
    const auto steps = juce::jmax(2, static_cast<int>(area.getWidth() * 0.5f));
    for (int i = 0; i <= steps; ++i)
    {
        const auto t = static_cast<float>(i) / static_cast<float>(steps);
        const juce::Point<float> at(area.getX() + t * area.getWidth(), juce::jlimit(area.getY(), area.getBottom(), yAt(t)));
        if (i == 0)
            path.startNewSubPath(at);
        else
            path.lineTo(at);
    }
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawCaption(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification where, juce::Colour colour)
{
    g.setColour(colour);
    g.setFont(Theme::uiFont(11.0f));
    g.drawText(text, area, where, false);
}
} // namespace

void drawFxGlyph(juce::Graphics& g, FxModule module, juce::Rectangle<float> area, juce::Colour colour)
{
    juce::Path line, solid;
    const auto stroke = [&line](std::initializer_list<juce::Point<float>> points)
    {
        auto first = true;
        for (const auto point : points)
        {
            if (first)
                line.startNewSubPath(point);
            else
                line.lineTo(point);
            first = false;
        }
    };
    switch (module)
    {
        case FxModule::input: // into the box
            stroke({ { 13.0f, 4.0f }, { 19.0f, 4.0f }, { 19.0f, 20.0f }, { 13.0f, 20.0f } });
            stroke({ { 4.0f, 12.0f }, { 14.0f, 12.0f } });
            stroke({ { 10.0f, 8.0f }, { 14.0f, 12.0f }, { 10.0f, 16.0f } });
            break;
        case FxModule::output:
            stroke({ { 11.0f, 4.0f }, { 5.0f, 4.0f }, { 5.0f, 20.0f }, { 11.0f, 20.0f } });
            stroke({ { 10.0f, 12.0f }, { 20.0f, 12.0f } });
            stroke({ { 16.0f, 8.0f }, { 20.0f, 12.0f }, { 16.0f, 16.0f } });
            break;
        case FxModule::compressor: // squeezed from above and below
            stroke({ { 8.0f, 4.0f }, { 12.0f, 8.0f }, { 16.0f, 4.0f } });
            stroke({ { 8.0f, 20.0f }, { 12.0f, 16.0f }, { 16.0f, 20.0f } });
            stroke({ { 4.0f, 12.0f }, { 20.0f, 12.0f } });
            break;
        case FxModule::drive: // a wave with its tops cut off
            stroke({ { 3.0f, 12.0f }, { 5.5f, 6.0f }, { 9.5f, 6.0f }, { 14.5f, 18.0f }, { 18.5f, 18.0f }, { 21.0f, 12.0f } });
            break;
        case FxModule::amp:
            line.addRoundedRectangle(3.0f, 5.0f, 18.0f, 14.0f, 2.0f);
            stroke({ { 3.0f, 11.0f }, { 21.0f, 11.0f } });
            for (const auto x : { 7.0f, 12.0f, 17.0f })
                solid.addEllipse(x - 1.2f, 6.9f, 2.4f, 2.4f);
            break;
        case FxModule::cabinet:
            line.addRoundedRectangle(4.0f, 4.0f, 16.0f, 16.0f, 2.0f);
            line.addEllipse(7.0f, 7.0f, 10.0f, 10.0f);
            solid.addEllipse(10.4f, 10.4f, 3.2f, 3.2f);
            break;
        case FxModule::equaliser:
        {
            constexpr std::array heights { 15.0f, 8.0f, 12.0f };
            for (std::size_t i = 0; i < heights.size(); ++i)
            {
                const auto x = 6.0f + 6.0f * static_cast<float>(i);
                stroke({ { x, 4.0f }, { x, 20.0f } });
                solid.addRoundedRectangle(x - 2.4f, heights[i] - 1.6f, 4.8f, 3.2f, 1.2f);
            }
            break;
        }
        case FxModule::modulation:
            addWave(line, { 3.0f, 7.0f, 18.0f, 10.0f }, 1.0f, 0.0f);
            addWave(line, { 3.0f, 7.0f, 18.0f, 10.0f }, 1.0f, 0.3f);
            break;
        case FxModule::delay:
            for (int i = 0; i < 4; ++i)
            {
                const auto height = 16.0f - 4.0f * static_cast<float>(i);
                const auto x = 4.5f + 5.0f * static_cast<float>(i);
                stroke({ { x, 20.0f - height }, { x, 20.0f } });
            }
            break;
        case FxModule::reverb:
            solid.addEllipse(3.8f, 10.4f, 3.2f, 3.2f);
            for (const auto radius : { 6.0f, 10.5f, 15.0f })
                line.addCentredArc(5.4f, 12.0f, radius, radius, 0.0f, kPi * 0.25f, kPi * 0.75f, true);
            break;
    }
    const auto scale = juce::jmin(area.getWidth(), area.getHeight()) / 24.0f;
    const auto place = juce::AffineTransform::translation(-12.0f, -12.0f).scaled(scale).translated(area.getCentre());
    g.setColour(colour);
    g.fillPath(solid, place);
    g.strokePath(line, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
}

// ---------------------------------------------------------------- FxPicture

void FxPicture::show(FxModule module, const FxSettings& settings, double bpm, const juce::File& impulseFile)
{
    if (module == FxModule::cabinet)
    {
        const auto model = settings.choice<CabModel>(FxParam::cabModel);
        const auto key = model == CabModel::ownFile ? impulseFile.getFullPathName() : juce::String(static_cast<int>(model));
        if (key != impulseKey_)
        {
            impulseKey_ = key;
            constexpr auto rate = 48000.0;
            const auto own = model == CabModel::ownFile ? fx::readImpulse(impulseFile) : std::nullopt;
            const auto taps = fx::fitImpulse(own ? *own : fx::makeCabinetImpulse(model == CabModel::ownFile ? CabModel::open12 : model, rate), rate);
            impulseDb_.clear();
            for (int point = 0; point < kImpulsePoints; ++point)
            {
                const auto turn = std::polar(1.0, -2.0 * juce::MathConstants<double>::pi * hzAt(point / (kImpulsePoints - 1.0)) / rate);
                std::complex<double> phase = 1.0, sum;
                for (const auto tap : taps)
                {
                    sum += phase * static_cast<double>(tap);
                    phase *= turn;
                }
                impulseDb_.push_back(static_cast<float>(20.0 * std::log10(std::abs(sum) + 1.0e-9)));
            }
        }
    }
    if (module == module_ && settings == settings_ && bpm == bpm_)
        return;
    module_ = module;
    settings_ = settings;
    bpm_ = bpm;
    repaint();
}

void FxPicture::setLevels(const FxLevels& levels)
{
    const auto changed = std::exchange(levels_, levels) != levels;
    if (changed && (module_ == FxModule::input || module_ == FxModule::compressor || module_ == FxModule::output))
        repaint();
}

void FxPicture::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(palette.background);
    g.fillRoundedRectangle(bounds, 5.0f);
    g.reduceClipRegion(getLocalBounds());

    const auto area = bounds.reduced(10.0f, 8.0f);
    switch (module_)
    {
        case FxModule::input: return paintInput(g, area, palette);
        case FxModule::compressor: return paintCompressor(g, area, palette);
        case FxModule::drive: return paintDrive(g, area, palette);
        case FxModule::amp:
        case FxModule::cabinet:
        case FxModule::equaliser: return paintResponse(g, area, palette);
        case FxModule::modulation: return paintModulation(g, area, palette);
        case FxModule::delay: return paintDelay(g, area, palette);
        case FxModule::reverb: return paintReverb(g, area, palette);
        case FxModule::output: return paintOutput(g, area, palette);
    }
}

// The guitar's level on a line, with the point where the gate opens.
void FxPicture::paintInput(juce::Graphics& g, Area area, const Palette& palette)
{
    constexpr auto floor = -90.0f;
    const auto labels = area.removeFromBottom(16.0f);
    const auto xAt = [&](float db) { return area.getX() + area.getWidth() * juce::jlimit(0.0f, 1.0f, 1.0f - db / floor); };
    const auto bar = area.withSizeKeepingCentre(area.getWidth(), juce::jmin(18.0f, area.getHeight()));
    g.setColour(palette.raised);
    g.fillRoundedRectangle(bar, 3.0f);
    g.setColour(levels_.clipping ? palette.record : levels_.gateOpen ? palette.accent : palette.muted);
    g.fillRoundedRectangle(bar.withRight(juce::jmax(bar.getX() + 3.0f, xAt(levels_.inputDb))), 3.0f);

    const auto threshold = settings_[FxParam::gateThreshold];
    if (threshold > infoFor(FxParam::gateThreshold).low)
    {
        const auto x = xAt(threshold);
        g.setColour(palette.text);
        g.fillRect(x - 1.0f, bar.getY() - 5.0f, 2.0f, bar.getHeight() + 10.0f);
        drawCaption(g, levels_.gateOpen ? "Gate open" : "Gate shut", labels.withTrimmedLeft(juce::jlimit(0.0f, labels.getWidth() - 60.0f, x - labels.getX() - 28.0f)),
                    juce::Justification::centredLeft, palette.text);
    }
    else
    {
        drawCaption(g, "Gate off", labels, juce::Justification::centredLeft, palette.muted);
    }
    if (labels.getWidth() > 160.0f)
        drawCaption(g, "0 dB", labels, juce::Justification::centredRight, palette.muted);
}

// Level out over level in.
void FxPicture::paintCompressor(juce::Graphics& g, Area area, const Palette& palette)
{
    const auto text = area.removeFromRight(64.0f);
    const auto yAt = [&](float db) { return area.getY() + area.getHeight() * juce::jlimit(-0.1f, 1.0f, db / -60.0f); };
    drawCurve(g, area, palette.line.interpolatedWith(palette.muted, 0.4f), [&](float t) { return yAt(-60.0f * (1.0f - t)); }, 1.0f);
    const auto threshold = settings_[FxParam::compThreshold], ratio = settings_[FxParam::compRatio];
    drawCurve(g, area, palette.accent, [&](float t)
    {
        const auto in = -60.0f * (1.0f - t);
        return yAt(in > threshold ? threshold + (in - threshold) / ratio : in);
    });
    const auto reduction = levels_.reductionDb < 0.05f ? juce::String("0.0") : juce::String(-levels_.reductionDb, 1);
    drawCaption(g, reduction + " dB", text.withTrimmedBottom(text.getHeight() * 0.5f),
                juce::Justification::centredRight, palette.text);
    drawCaption(g, "reduction", text.withTrimmedTop(text.getHeight() * 0.5f), juce::Justification::centredRight, palette.muted);
}

// A plain wave, and what the pedal makes of it.
void FxPicture::paintDrive(juce::Graphics& g, Area area, const Palette& palette)
{
    const auto turns = juce::jmax(2.0f, area.getWidth() / 90.0f);
    const auto wave = [turns](float t) { return std::sin(2.0f * kPi * turns * t) * 0.9f; };
    const auto yAt = [&](double value) { return area.getCentreY() - static_cast<float>(value) * area.getHeight() * 0.48f; };
    drawCurve(g, area, palette.line.interpolatedWith(palette.muted, 0.4f), [&](float t) { return yAt(0.55 * wave(t)); }, 1.0f);

    const auto type = settings_.choice<DriveType>(FxParam::driveType);
    const auto gain = std::pow(10.0, settings_[FxParam::driveAmount] * (type == DriveType::overdrive ? 0.09 : 0.13));
    drawCurve(g, area, palette.accent, [&](float t)
    {
        const auto x = gain * wave(t);
        switch (type)
        {
            case DriveType::overdrive: return yAt(0.3 * wave(t) + 0.6 * fx::softClip(x).left());
            case DriveType::distortion: return yAt(0.92 * fx::softClip(2.0 * x).left());
            case DriveType::fuzz: break;
        }
        return yAt(0.75 * (fx::BiasedClip(0.9)(3.0 * x).left()) + 0.18);
    });
}

double FxPicture::responseDb(double hz) const
{
    if (module_ == FxModule::amp)
        return fx::Amp::toneDbAt(settings_, hz);
    if (module_ == FxModule::equaliser)
        return fx::Equaliser::gainDbAt(settings_, hz);
    const auto at = juce::jlimit(0.0, kImpulsePoints - 1.001, positionOf(hz) * (kImpulsePoints - 1));
    const auto index = static_cast<std::size_t>(at);
    const auto part = static_cast<float>(at - std::floor(at));
    return impulseDb_[index] + part * (impulseDb_[index + 1] - impulseDb_[index]) + fx::Cabinet::shapeDbAt(settings_, hz);
}

void FxPicture::paintResponse(juce::Graphics& g, Area area, const Palette& palette)
{
    const auto cabinet = module_ == FxModule::cabinet;
    const auto labels = area.getHeight() > 50.0f ? area.removeFromBottom(14.0f) : Area();
    const auto top = cabinet ? 10.0f : 18.0f, bottom = cabinet ? -30.0f : -18.0f;
    const auto yAt = [&](double db) { return juce::jmap(static_cast<float>(db), top, bottom, area.getY(), area.getBottom()); };
    g.setColour(palette.line);
    g.fillRect(area.getX(), yAt(0.0) - 0.5f, area.getWidth(), 1.0f);
    for (const auto& [hz, name] : { std::pair { 100.0, "100" }, std::pair { 1000.0, "1k" }, std::pair { 10000.0, "10k Hz" } })
    {
        const auto x = area.getX() + area.getWidth() * static_cast<float>(positionOf(hz));
        g.setColour(palette.line);
        g.fillRect(x - 0.5f, area.getY(), 1.0f, area.getHeight());
        if (!labels.isEmpty())
            drawCaption(g, name, Area(50.0f, 14.0f).withCentre({ juce::jmin(x, labels.getRight() - 16.0f), labels.getCentreY() }),
                        juce::Justification::centred, palette.muted);
    }
    drawCurve(g, area, palette.accent, [&](float t) { return yAt(responseDb(hzAt(t))); });
}

// Four seconds of the movement, for the left and the right ear.
void FxPicture::paintModulation(juce::Graphics& g, Area area, const Palette& palette)
{
    const auto labels = area.getHeight() > 50.0f ? area.removeFromBottom(14.0f) : Area();
    const auto type = settings_.choice<ModType>(FxParam::modType);
    const auto rate = settings_[FxParam::modRate], depth = settings_[FxParam::modDepth] * 0.01f;
    const auto wave = [&](float t, float shift)
    {
        const auto swing = std::sin(2.0f * kPi * (4.0f * t * rate + shift));
        return type == ModType::tremolo ? area.getBottom() - area.getHeight() * (1.0f - depth * (0.5f + 0.5f * swing))
                                        : area.getCentreY() - 0.5f * area.getHeight() * depth * swing;
    };
    if (type != ModType::tremolo)
        drawCurve(g, area.reduced(0.0f, 1.0f), palette.muted, [&](float t) { return wave(t, 0.2f); }, 1.2f);
    drawCurve(g, area.reduced(0.0f, 1.0f), palette.accent, [&](float t) { return wave(t, 0.0f); });
    if (!labels.isEmpty())
        drawCaption(g, "4 s", labels, juce::Justification::centredRight, palette.muted);
}

// The picked note and its echoes against the beats of the song.
void FxPicture::paintDelay(juce::Graphics& g, Area area, const Palette& palette)
{
    const auto labels = area.getHeight() > 50.0f ? area.removeFromBottom(14.0f) : Area();
    const auto beat = static_cast<float>(60.0 / juce::jmax(20.0, bpm_));
    const auto span = juce::jmax(4.0f * beat, 1.5f);
    const auto xAt = [&](float seconds) { return area.getX() + 2.0f + (area.getWidth() - 4.0f) * seconds / span; };
    const auto pingPong = settings_[FxParam::delayPingPong] > 0.5f;
    const auto base = pingPong ? area.getCentreY() : area.getBottom();
    const auto reach = pingPong ? area.getHeight() * 0.5f : area.getHeight();

    g.setColour(palette.line);
    for (int i = 0; static_cast<float>(i) * beat <= span + 0.001f; ++i)
        g.fillRect(xAt(static_cast<float>(i) * beat) - 0.5f, area.getY(), 1.0f, area.getHeight());
    g.fillRect(area.getX(), base - 0.5f, area.getWidth(), 1.0f);

    const auto seconds = static_cast<float>(syncedDelaySec(settings_[FxParam::delaySync], bpm_).value_or(settings_[FxParam::delayTime] * 0.001));
    auto level = juce::jmin(1.0f, settings_[FxParam::delayMix] * 0.02f);
    g.setColour(palette.text);
    g.fillRoundedRectangle(xAt(0.0f) - 1.5f, base - reach, 3.0f, pingPong ? 2.0f * reach : reach, 1.5f);
    g.setColour(palette.accent);
    for (int i = 1; static_cast<float>(i) * seconds <= span && level > 0.02f; ++i)
    {
        const auto height = reach * level;
        g.fillRoundedRectangle(xAt(static_cast<float>(i) * seconds) - 1.5f, pingPong && i % 2 == 0 ? base : base - height, 3.0f, height, 1.5f);
        level *= settings_[FxParam::delayFeedback] * 0.01f;
    }
    if (!labels.isEmpty())
        drawCaption(g, juce::String(juce::roundToInt(seconds * 1000.0f)) + " ms at " + juce::String(juce::roundToInt(bpm_)) + " bpm", labels,
                    juce::Justification::centredRight, palette.muted);
}

void FxPicture::paintReverb(juce::Graphics& g, Area area, const Palette& palette)
{
    const auto labels = area.getHeight() > 50.0f ? area.removeFromBottom(14.0f) : Area();
    const auto decay = settings_[FxParam::reverbDecay], gap = settings_[FxParam::reverbPreDelay] * 0.001f;
    const auto span = decay <= 2.5f ? 2.5f : decay <= 5.0f ? 5.0f : 10.0f;
    const auto level = juce::jmin(1.0f, settings_[FxParam::reverbMix] * 0.02f);
    // Level in decibels falls in a straight line, down to nothing at the decay time.
    const auto xAt = [&](float seconds) { return area.getX() + 1.5f + (area.getWidth() - 1.5f) * seconds / span; };
    const auto end = juce::jmin(span, gap + decay);
    juce::Path tail;
    tail.startNewSubPath(xAt(gap), area.getBottom());
    tail.lineTo(xAt(gap), area.getBottom() - area.getHeight() * level);
    tail.lineTo(xAt(end), area.getBottom() - area.getHeight() * level * (1.0f - (end - gap) / decay));
    tail.lineTo(xAt(end), area.getBottom());
    tail.closeSubPath();
    g.setColour(palette.accent.withAlpha(0.35f));
    g.fillPath(tail);
    g.setColour(palette.accent);
    g.strokePath(tail, juce::PathStrokeType(1.5f));
    g.setColour(palette.text);
    g.fillRoundedRectangle(area.getX(), area.getY(), 3.0f, area.getHeight(), 1.5f);
    if (!labels.isEmpty())
        drawCaption(g, juce::String(span, 1) + " s", labels, juce::Justification::centredRight, palette.muted);
}

// Left and right on a line up to full scale.
void FxPicture::paintOutput(juce::Graphics& g, Area area, const Palette& palette)
{
    constexpr auto floor = -60.0f;
    const auto labels = area.removeFromBottom(16.0f);
    const auto xAt = [&](float db) { return area.getX() + area.getWidth() * juce::jlimit(0.0f, 1.0f, 1.0f - db / floor); };
    auto bars = area.withSizeKeepingCentre(area.getWidth(), juce::jmin(26.0f, area.getHeight()));
    for (const auto db : levels_.outputDb)
    {
        const auto bar = bars.removeFromTop(bars.getHeight() * (bars.getHeight() > 14.0f ? 0.5f : 1.0f)).reduced(0.0f, 1.0f);
        g.setColour(palette.raised);
        g.fillRoundedRectangle(bar, 2.0f);
        g.setColour(db > -0.1f ? palette.record : palette.accent);
        g.fillRoundedRectangle(bar.withRight(juce::jmax(bar.getX() + 3.0f, xAt(db))), 2.0f);
    }
    for (const auto db : { -48, -36, -24, -12, 0 })
        drawCaption(g, juce::String(db) + (db == 0 ? " dB" : ""),
                    Area(40.0f, 16.0f).withCentre({ juce::jmin(xAt(static_cast<float>(db)), labels.getRight() - 13.0f), labels.getCentreY() }),
                    juce::Justification::centred, palette.muted);
}

} // namespace toanjam
