#include "scoreview/StemEngraver.h"

#include <algorithm>

#include "scoreview/MusicFont.h"
#include "scoreview/ScoreStyle.h"

namespace toanjam
{

namespace
{
constexpr float kMaxBeamRise = 1.0f;

int tremoloStrokes(const Beat& beat)
{
    for (const auto& note : beat.notes)
        if (note.tremoloPickingDenominator > 0)
            return note.tremoloPickingDenominator >= 32 ? 3 : note.tremoloPickingDenominator >= 16 ? 2 : 1;
    return 0;
}

class StemEngraver
{
public:
    StemEngraver(const TrackPlan& plan, const MeasurePlan& measure, std::vector<Stem>& stems, bool sloped,
                 StaffCanvas& out)
        : plan_(plan), measure_(measure), stems_(stems), sloped_(sloped), out_(out)
    {
    }

    void run()
    {
        for (const auto& group : measure_.beams)
            if (stems_[static_cast<std::size_t>(group.first)].beat != nullptr)
                drawBeams(group);
        for (const auto& stem : stems_)
            if (stem.beat != nullptr)
                drawStem(stem);
        for (const auto& tuplet : measure_.tuplets)
            drawTuplet(tuplet);
    }

private:
    Ink ink(const BeatPlan& beat) const { return plan_.inkFor(measure_, beat.voice); }

    void drawStem(const Stem& stem)
    {
        const auto top = juce::jmin(stem.start, stem.end), bottom = juce::jmax(stem.start, stem.end);
        out_.box({ stem.x - style::kStem * 0.5f, top, style::kStem, bottom - top }, ink(*stem.beat), Role::stem);

        const auto flags = beamCount(stem.beat->beat->duration);
        if (flags > 0 && stem.beat->beam < 0)
        {
            // The flag's own anchor says how far its curls reach past the stem.
            constexpr float upAnchor[] { -0.04f, -0.088f, 0.376f, 1.172f };
            constexpr float downAnchor[] { 0.132f, 0.128f, -0.448f, -1.244f };
            const auto level = juce::jmin(4, flags) - 1;
            const auto code = glyphs::flagEighthUp + static_cast<char32_t>(level * 2 + (stem.up ? 0 : 1));
            out_.glyph(code, stem.x - style::kStem * 0.5f, stem.end + (stem.up ? upAnchor : downAnchor)[level],
                       ink(*stem.beat), Role::flag);
        }

        if (const auto strokes = tremoloStrokes(*stem.beat->beat))
        {
            const auto direction = stem.up ? 1.0f : -1.0f;
            const auto beamDepth = stem.beat->beam >= 0 || flags > 0 ? style::kBeamStep * static_cast<float>(flags) : 0.0f;
            out_.glyph(glyphs::tremoloOne + static_cast<char32_t>(strokes - 1), stem.x,
                       stem.end + direction * (beamDepth + 0.45f + 0.37f * static_cast<float>(strokes)),
                       ink(*stem.beat), Role::articulation);
        }
    }

    void drawBeams(const BeatGroup& group)
    {
        auto& first = stems_[static_cast<std::size_t>(group.first)];
        auto& last = stems_[static_cast<std::size_t>(group.last)];
        const auto towardNotes = first.up ? 1.0f : -1.0f;
        const auto count = group.last - group.first + 1;

        // Follow the outer notes, gently; stay level when an inner note reaches past both.
        auto rise = 0.0f;
        if (sloped_)
        {
            rise = juce::jlimit(-kMaxBeamRise, kMaxBeamRise, (last.end - first.end) * 0.5f);
            for (int i = group.first + 1; i < group.last; ++i)
            {
                const auto end = stems_[static_cast<std::size_t>(i)].end;
                if ((first.up && end < juce::jmin(first.end, last.end)) || (!first.up && end > juce::jmax(first.end, last.end)))
                    rise = 0.0f;
            }
            const auto run = juce::jmax(0.1f, last.x - first.x);
            rise = juce::jlimit(-run * 0.18f, run * 0.18f, rise);
        }
        const auto slope = rise / juce::jmax(0.1f, last.x - first.x);

        // Slide the beam out until no stem is shorter than it wants to be.
        auto base = first.end;
        for (int i = group.first; i <= group.last; ++i)
        {
            const auto& stem = stems_[static_cast<std::size_t>(i)];
            const auto levels = beamCount(stem.beat->beat->duration);
            const auto wanted = stem.end - towardNotes * static_cast<float>(juce::jmax(0, levels - 2)) * style::kBeamStep;
            const auto here = wanted - slope * (stem.x - first.x);
            base = first.up ? juce::jmin(base, here) : juce::jmax(base, here);
        }
        const auto edge = [&](float x) { return base + slope * (x - first.x); };
        for (int i = group.first; i <= group.last; ++i)
        {
            auto& stem = stems_[static_cast<std::size_t>(i)];
            stem.end = edge(stem.x);
        }

        const auto levelsAt = [&](int i)
        {
            return beamCount(stems_[static_cast<std::size_t>(group.first + i)].beat->beat->duration);
        };
        const auto spanAt = [&](int i) { return stems_[static_cast<std::size_t>(group.first + i)].beat->span; };
        const auto xAt = [&](int i) { return stems_[static_cast<std::size_t>(group.first + i)].x; };
        // Finer beams break on the eighth so the eye can count them; the main beam runs on.
        const auto joined = [&](int i, int level)
        {
            if (levelsAt(i) <= level || levelsAt(i + 1) <= level)
                return false;
            const auto inTuplet = stems_[static_cast<std::size_t>(group.first + i)].beat->beat->duration.tupletNotes > 1;
            return level < 2 || inTuplet || spanAt(i).start / (kTicksPerQuarter / 2) == spanAt(i + 1).start / (kTicksPerQuarter / 2);
        };
        const auto beam = [&](float left, float right, int level)
        {
            const auto offset = towardNotes * (style::kBeamStep * static_cast<float>(level) + style::kBeam * 0.5f);
            out_.beam({ left, edge(left) + offset }, { right, edge(right) + offset }, style::kBeam, ink(*first.beat));
        };

        constexpr auto half = style::kStem * 0.5f;
        for (int level = 0; level < 4; ++level)
            for (int i = 0; i < count; ++i)
            {
                if (levelsAt(i) <= level)
                    continue;
                auto end = i;
                while (end + 1 < count && joined(end, level))
                    ++end;
                if (end > i)
                {
                    beam(xAt(i) - half, xAt(end) + half, level);
                    i = end;
                    continue;
                }
                // A lone short note gets a stub pointing at the note it completes a beat with.
                const auto unit = kTicksPerQuarter / (1 << level);
                const auto toRight = i == 0 || (i + 1 < count && spanAt(i).start % juce::jmax(1, unit) == 0);
                const auto room = std::abs(xAt(toRight ? i + 1 : i - 1) - xAt(i));
                const auto stub = juce::jmin(1.1f, room * 0.5f);
                beam(toRight ? xAt(i) - half : xAt(i) - stub, toRight ? xAt(i) + stub : xAt(i) + half, level);
            }
    }

    void drawTuplet(const TupletGroup& group)
    {
        const auto& beats = measure_.beats;
        const auto firstBeat = static_cast<std::size_t>(group.first), lastBeat = static_cast<std::size_t>(group.last);
        if (beats[firstBeat].hidden)
            return;
        const auto oneBeam = beats[firstBeat].beam >= 0 && beats[firstBeat].beam == beats[lastBeat].beam
                          && measure_.beams[static_cast<std::size_t>(beats[firstBeat].beam)].first == group.first
                          && measure_.beams[static_cast<std::size_t>(beats[firstBeat].beam)].last == group.last;

        // The number goes with the stems; rests have none, so any stem in the group decides.
        auto up = !(measure_.polyphonic && beats[firstBeat].voice == 1);
        for (auto i = firstBeat; i <= lastBeat; ++i)
            if (stems_[i].beat != nullptr)
            {
                up = stems_[i].up;
                break;
            }

        const auto left = measure_.xOf(beats[firstBeat]) - 0.1f;
        const auto right = measure_.xOf(beats[lastBeat]) + beats[lastBeat].headWidth + 0.1f;
        const auto label = juce::String(group.notes);
        const auto simple = (group.notes == 3 && group.space == 2) || (group.notes == 5 && group.space == 4)
                         || (group.notes == 6 && group.space == 4) || (group.notes == 7 && group.space == 4)
                         || (group.notes == 9 && group.space == 8);
        const auto width = numberWidth(label) + (simple ? 0.0f : 0.5f + numberWidth(juce::String(group.space)));
        const auto centre = oneBeam ? (stems_[firstBeat].x + stems_[lastBeat].x) * 0.5f : (left + right) * 0.5f;
        const auto shade = ink(beats[firstBeat]);
        constexpr auto digitHeight = 1.05f;

        const auto reach = oneBeam ? (up ? out_.above : out_.below).reach(centre - width * 0.5f, centre + width * 0.5f)
                                   : (up ? out_.above : out_.below).reach(left, right);
        const auto clear = up ? juce::jmin(reach, oneBeam ? 1000.0f : -0.4f) : juce::jmax(reach, oneBeam ? -1000.0f : out_.height() + 0.4f);
        const auto baseline = up ? clear - 0.35f : clear + 0.35f + digitHeight;

        auto x = centre - width * 0.5f;
        const auto digits = [&](const juce::String& text)
        {
            for (const auto digit : text)
            {
                const auto code = glyphs::tupletZero + static_cast<char32_t>(digit - '0');
                out_.glyph(code, x, baseline, shade, Role::tuplet, kTupletScale);
                x += musicGlyph(code).bounds.getRight() * kTupletScale;
            }
        };
        digits(label);
        if (!simple)
        {
            out_.glyph(glyphs::tupletColon, x + 0.08f, baseline, shade, Role::tuplet, kTupletScale);
            x += 0.5f;
            digits(juce::String(group.space));
        }

        if (oneBeam)
            return;
        const auto y = baseline - digitHeight * 0.5f;
        const auto hook = up ? 0.7f : -0.7f;
        const auto thickness = style::kBracketLine;
        const auto side = [&](float from, float to, float hookX)
        {
            if (to - from > 0.2f)
                out_.box({ from, y - thickness * 0.5f, to - from, thickness }, shade, Role::tuplet);
            out_.box({ hookX, juce::jmin(y, y + hook), thickness, std::abs(hook) }, shade, Role::tuplet);
        };
        side(left, centre - width * 0.5f - 0.3f, left);
        side(centre + width * 0.5f + 0.3f, right, right - thickness);
    }

    static float numberWidth(const juce::String& digits)
    {
        auto width = 0.0f;
        for (const auto digit : digits)
            width += musicGlyph(glyphs::tupletZero + static_cast<char32_t>(digit - '0')).bounds.getRight() * kTupletScale;
        return width;
    }

    static constexpr float kTupletScale = 0.72f;

    const TrackPlan& plan_;
    const MeasurePlan& measure_;
    std::vector<Stem>& stems_;
    bool sloped_;
    StaffCanvas& out_;
};
} // namespace

void drawStems(const TrackPlan& plan, const MeasurePlan& measure, std::vector<Stem> stems, bool slopedBeams,
               StaffCanvas& out)
{
    StemEngraver(plan, measure, stems, slopedBeams, out).run();
}

} // namespace toanjam
