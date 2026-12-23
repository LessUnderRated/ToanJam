#include "scoreview/MarkEngraver.h"

#include <algorithm>
#include <functional>

#include "scoreview/BendCurve.h"
#include "scoreview/Dynamics.h"
#include "scoreview/MusicFont.h"
#include "scoreview/ScoreStyle.h"

namespace toanjam
{

namespace
{
struct RowEntry
{
    int measure = 0;
    float left = 0.0f, width = 0.0f;
    std::function<void(float baseline)> draw;
};

juce::String endingText(std::uint32_t passes)
{
    juce::StringArray parts;
    for (int pass = 1; pass <= 32; ++pass)
    {
        const auto on = [&](int p) { return p <= 32 && (passes >> (p - 1) & 1u) != 0; };
        if (!on(pass))
            continue;
        auto last = pass;
        while (on(last + 1))
            ++last;
        if (last - pass >= 2)
            parts.add(juce::String(pass) + "." + juce::String(juce::CharPointer_UTF8("\xe2\x80\x93")) + juce::String(last) + ".");
        else
            for (int p = pass; p <= last; ++p)
                parts.add(juce::String(p) + ".");
        pass = last;
    }
    return parts.joinIntoString(" ");
}

juce::String tempoText(double bpm)
{
    return std::abs(bpm - std::round(bpm)) < 0.1 ? juce::String(juce::roundToInt(bpm)) : juce::String(bpm, 1);
}

class MarkEngraver
{
public:
    MarkEngraver(const SystemSpan& span, StaffCanvas* staff, StaffCanvas* tab)
        : span_(span), plan_(span.plan), host_(tab != nullptr ? *tab : *staff), top_(staff != nullptr ? *staff : *tab),
          onTab_(tab != nullptr)
    {
    }

    void run()
    {
        // From the staff outwards.
        measureNumbers();
        bends();
        letters();
        strokes();
        wavyLines();
        heldTechniques();
        tremoloBars();
        texts();
        chordNames();
        endings();
        headings();
        dynamics();
    }

private:
    template <typename Visit>
    void eachBeat(Visit visit)
    {
        for (int m = span_.first; m <= span_.last; ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            for (const auto& beat : measure.beats)
                if (!beat.hidden)
                    visit(measure, beat);
        }
    }

    static bool any(const BeatPlan& beat, Technique technique)
    {
        return std::any_of(beat.beat->notes.begin(), beat.beat->notes.end(),
                           [technique](const ScoreNote& n) { return hasTechnique(n.techniques, technique); });
    }

    float centre(const MeasurePlan& measure, const BeatPlan& beat) const
    {
        return measure.xOf(beat) + beat.headWidth * 0.5f;
    }

    // Puts the entries on one baseline as close to the staff as the busiest spot allows. On an
    // endless line each measure settles on its own, or one high note would lift the whole song.
    // Marks that belong to a single note stay close to it instead of lining up.
    void placeAbove(StaffCanvas& canvas, std::vector<RowEntry>& entries, float gap, bool lineUp = true)
    {
        const auto endless = plan_.options.width <= 0.0f;
        const auto clear = [&](const RowEntry& e) { return canvas.above.reach(e.left - 0.2f, e.left + e.width + 0.2f) - gap; };
        if (!lineUp)
        {
            for (const auto& entry : entries)
                entry.draw(clear(entry));
            return;
        }
        for (std::size_t i = 0; i < entries.size();)
        {
            auto end = i;
            auto baseline = 1000.0f;
            for (; end < entries.size() && (!endless || entries[end].measure == entries[i].measure); ++end)
                baseline = juce::jmin(baseline, clear(entries[end]));
            for (; i < end; ++i)
                entries[i].draw(juce::jmin(baseline, clear(entries[i])));
        }
    }

    RowEntry textEntry(StaffCanvas& canvas, int measure, const juce::String& text, float left, const TextStyle& style,
                       Ink ink, Role role)
    {
        const auto width = textWidth(text, style);
        left = juce::jmin(left, span_.right - width); // stay on the line
        return { measure, left, width,
                 [&canvas, text, left, style, ink, role](float y) { canvas.text(text, left, y, style, ink, role); } };
    }

    void measureNumbers()
    {
        if (!plan_.options.numbersAndLabels)
            return;
        for (int m = span_.first; m <= span_.last; ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            const auto text = juce::String(plan_.options.firstMeasure + m + 1);
            const auto left = m == span_.first ? 0.1f : measure.x - 0.1f;
            const auto width = textWidth(text, style::kMeasureNumber);
            top_.text(text, left, top_.above.reach(left, left + width) - 0.4f, style::kMeasureNumber,
                      measure.irregular ? Ink::error : Ink::measureNumber, Role::measureNumber);
        }
    }

    void letters()
    {
        std::vector<RowEntry> entries;
        const auto add = [&](int measure, const juce::String& text, float middle)
        {
            entries.push_back(textEntry(host_, measure, text, middle - textWidth(text, style::kLetter) * 0.5f,
                                        style::kLetter, Ink::annotation, Role::technique));
        };
        for (const auto& mark : plan_.letters)
        {
            if (mark.to.measure < span_.first || mark.to.measure > span_.last)
                continue;
            const auto x = [&](const NoteAnchor& a) { return plan_.x(a) + plan_.beat(a).headWidth * 0.5f; };
            const auto from = mark.from.measure < span_.first ? span_.contentLeft - 0.5f : x(mark.from);
            add(mark.to.measure, mark.letter, (from + x(mark.to)) * 0.5f);
        }
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            juce::StringArray marks;
            if (any(beat, Technique::tap))
                marks.add("T");
            if (any(beat, Technique::slap))
                marks.add("S");
            if (any(beat, Technique::pop))
                marks.add("P");
            for (const auto& note : beat.beat->notes)
            {
                const auto type = note.harmonic;
                const auto text = type == HarmonicType::artificial ? "A.H." : type == HarmonicType::pinch ? "P.H."
                                : type == HarmonicType::tapped ? "T.H." : type == HarmonicType::semi ? "S.H." : "";
                if (*text != 0)
                    marks.addIfNotAlreadyThere(text);
            }
            if (!marks.isEmpty())
                add(measure.index, marks.joinIntoString(" "), centre(measure, beat));
        });
        std::stable_sort(entries.begin(), entries.end(), [](const RowEntry& a, const RowEntry& b) { return a.left < b.left; });
        placeAbove(host_, entries, 0.4f, false);
    }

    void bends()
    {
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            auto left = 0.0f;
            std::vector<std::size_t> bent;
            for (std::size_t n = 0; n < beat.beat->notes.size(); ++n)
            {
                // The arrow rises past the higher strings, so it starts clear of every number.
                left = juce::jmax(left, centre(measure, beat) + beat.frets[n].width * 0.5f + 0.15f);
                if (!beat.beat->notes[n].bend.empty())
                    bent.push_back(n);
            }
            if (bent.empty())
                return;
            // Highest string first: its arrow carries the label for equal bends below it.
            std::sort(bent.begin(), bent.end(), [&](std::size_t a, std::size_t b)
                      { return beat.beat->notes[a].stringIndex > beat.beat->notes[b].stringIndex; });

            const auto right = juce::jmax(left + 1.0f, plan_.endX(measure, beat) - 0.5f);
            const auto ink = plan_.inkFor(measure, beat.voice, Ink::annotation);
            auto peak = juce::jmin(-1.3f, host_.above.reach(left, right) - 0.5f);
            const std::vector<CurvePoint>* labelled = nullptr;
            for (const auto n : bent)
            {
                const auto& note = beat.beat->notes[n];
                const auto differs = labelled == nullptr || !sameCurve(*labelled, note.bend);
                if (labelled != nullptr && differs)
                {
                    // A string bent by another amount gets its own arrow, beside and above the first.
                    left += kBendStagger;
                    peak = host_.above.reach(left, juce::jmax(right, left + 1.0f)) - 0.5f;
                }
                drawBend(note.bend, { left, juce::jmax(right, left + 1.0f), noteY(beat, n), peak, differs, note.tied }, ink, host_);
                labelled = &note.bend;
            }
        });
    }

    static bool sameCurve(const std::vector<CurvePoint>& a, const std::vector<CurvePoint>& b)
    {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const CurvePoint& p, const CurvePoint& q)
                          { return p.semitones == q.semitones; });
    }

    float noteY(const BeatPlan& beat, std::size_t note) const
    {
        if (onTab_)
            return plan_.stringY(juce::jlimit(0, plan_.strings - 1, beat.beat->notes[note].stringIndex));
        for (const auto& head : beat.heads)
            if (head.note == static_cast<int>(note))
                return head.y();
        return 0.0f;
    }

    void strokes()
    {
        std::vector<RowEntry> entries;
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            const auto add = [&](char32_t code)
            {
                const auto& shape = musicGlyph(code).bounds;
                const auto left = centre(measure, beat) - shape.getCentreX();
                const auto ink = plan_.inkFor(measure, beat.voice, Ink::annotation);
                entries.push_back({ measure.index, left, shape.getWidth(), [this, code, left, ink, shape](float y)
                                    { host_.glyph(code, left, y - shape.getBottom(), ink, Role::stroke); } });
            };
            if (beat.beat->stroke == Stroke::pickDown)
                add(glyphs::downBow);
            else if (beat.beat->stroke == Stroke::pickUp)
                add(glyphs::upBow);
            if (plan_.staff)
                return; // the notation already carries the articulations
            if (any(beat, Technique::heavyAccent))
                add(glyphs::marcatoAbove);
            else if (any(beat, Technique::accent))
                add(glyphs::accentAbove);
            if (any(beat, Technique::staccato))
                add(glyphs::staccato);
        });
        placeAbove(host_, entries, 0.4f);
    }

    void wavyLines()
    {
        std::vector<RowEntry> entries;
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            const auto left = centre(measure, beat) - 0.4f;
            const auto right = plan_.endX(measure, beat) - 0.4f;
            const auto ink = plan_.inkFor(measure, beat.voice, Ink::annotation);
            const auto wiggle = [this, ink](char32_t code, float from, float to, float step, float y, float scale)
            {
                const auto count = juce::jmax(2, static_cast<int>((to - from) / (step * scale)));
                for (int i = 0; i < count; ++i)
                    host_.glyph(code, from + static_cast<float>(i) * step * scale, y, ink, Role::technique, scale);
            };
            const auto width = juce::jmax(1.6f, right - left);

            if (std::any_of(beat.beat->notes.begin(), beat.beat->notes.end(), [](const ScoreNote& n) { return n.trillFret >= 0; }))
                entries.push_back({ measure.index, left, width + 1.2f, [=, this](float y)
                {
                    host_.glyph(glyphs::trill, left, y, ink, Role::technique, 0.85f);
                    if (right - left > 3.0f)
                        wiggle(glyphs::trillWiggle, left + 1.9f, right, 0.948f, y, 0.85f);
                } });
            else if (any(beat, Technique::vibrato))
                entries.push_back({ measure.index, left, width, [=, this](float y)
                                    { wiggle(glyphs::vibratoWiggle, left, right, 0.608f, y, 1.15f); } });
            else if (any(beat, Technique::fadeIn) || any(beat, Technique::fadeOut))
                entries.push_back({ measure.index, left, 1.45f, [=, this](float y)
                                    { host_.glyph(any(beat, Technique::fadeIn) ? glyphs::fadeIn : glyphs::fadeOut,
                                                  left, y, ink, Role::technique, 0.85f); } });
        });
        placeAbove(host_, entries, 0.45f);
    }

    void heldTechniques()
    {
        std::vector<RowEntry> entries;
        for (int voice = 0; voice < 2; ++voice)
        {
            addSpans(voice, Technique::letRing, "let ring", entries);
            addSpans(voice, Technique::palmMute, "P.M.", entries);
        }
        std::stable_sort(entries.begin(), entries.end(), [](const RowEntry& a, const RowEntry& b) { return a.left < b.left; });
        placeAbove(host_, entries, 0.5f);
    }

    struct TechniqueRun
    {
        int measure = 0, beats = 0;
        float left = 0.0f, right = 0.0f;
        bool ends = true; // false when it goes on in the next system
    };

    // The name of the technique, then dashes to the end of the last note that uses it.
    void addSpans(int voice, Technique technique, const juce::String& name, std::vector<RowEntry>& entries)
    {
        TechniqueRun run;
        const auto finish = [&]
        {
            if (run.beats > 0)
                entries.push_back(spanEntry(run, name));
            run = {};
        };
        for (int m = span_.first; m <= span_.last; ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            if (measure.beatCount(voice) == 0)
                finish();
            for (int b = 0; b < measure.beatCount(voice); ++b)
            {
                const auto& beat = *measure.find(voice, b);
                if (beat.hidden || !any(beat, technique))
                {
                    finish();
                    continue;
                }
                if (run.beats++ == 0)
                {
                    run.measure = m;
                    run.left = centre(measure, beat) - 0.5f;
                }
                run.right = technique == Technique::letRing ? plan_.endX(measure, beat) - 0.3f : centre(measure, beat) + 0.7f;
            }
        }
        if (span_.last + 1 < static_cast<int>(plan_.measures.size()))
            if (const auto* next = plan_.measures[static_cast<std::size_t>(span_.last + 1)].find(voice, 0))
                run.ends = !any(*next, technique);
        finish();
    }

    RowEntry spanEntry(const TechniqueRun& run, const juce::String& name)
    {
        const auto nameWidth = textWidth(name, style::kTechnique);
        const auto left = juce::jmin(run.left, span_.right - nameWidth);
        const auto dashesFrom = left + nameWidth + 0.35f;
        const auto right = run.ends ? run.right : span_.right - 0.3f;
        const auto dashed = run.beats > 1 && right > dashesFrom + 0.8f;
        return { run.measure, left, dashed ? right - left : nameWidth, [=, this](float y)
        {
            host_.text(name, left, y, style::kTechnique, Ink::annotation, Role::technique);
            if (!dashed)
                return;
            const auto line = y - 0.42f;
            for (auto x = dashesFrom; x < right - 0.2f; x += 0.9f)
                host_.box({ x, line - 0.05f, juce::jmin(0.5f, right - x), 0.1f }, Ink::annotation, Role::technique);
            if (run.ends)
                host_.box({ right - 0.1f, line - 0.4f, 0.1f, 0.8f }, Ink::annotation, Role::technique);
        } };
    }

    void tremoloBars()
    {
        std::vector<RowEntry> entries;
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            for (const auto& note : beat.beat->notes)
                if (!note.tremoloBar.empty())
                {
                    // At the end of a line the amount written at its last point needs room too.
                    const auto middle = centre(measure, beat);
                    const auto right = juce::jmin(span_.right - 1.0f, juce::jmax(middle + 2.0f, plan_.endX(measure, beat) - 0.4f));
                    const auto left = juce::jmin(middle, right - 2.0f);
                    const auto ink = plan_.inkFor(measure, beat.voice, Ink::annotation);
                    entries.push_back({ measure.index, left, right - left, [this, &note, left, right, ink](float y)
                                        { drawTremoloBar(note.tremoloBar, left, right, y, ink, &host_); } });
                    break;
                }
        });
        placeAbove(host_, entries, 0.5f);
    }

    void texts()
    {
        std::vector<RowEntry> entries;
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            if (!beat.beat->text.empty())
                entries.push_back(textEntry(top_, measure.index, juce::String::fromUTF8(beat.beat->text.c_str()),
                                            measure.xOf(beat), style::kBeatText, Ink::annotation, Role::text));
        });
        placeAbove(top_, entries, 0.6f);
    }

    void chordNames()
    {
        std::vector<RowEntry> entries;
        eachBeat([&](const MeasurePlan& measure, const BeatPlan& beat)
        {
            if (beat.beat->chord && !beat.beat->chord->name.empty())
                entries.push_back(textEntry(top_, measure.index, juce::String::fromUTF8(beat.beat->chord->name.c_str()),
                                            measure.xOf(beat), style::kChord, Ink::chord, Role::chordName));
        });
        placeAbove(top_, entries, 0.7f);
    }

    void endings()
    {
        std::vector<RowEntry> entries;
        const auto passes = [&](int m) { return plan_.measures[static_cast<std::size_t>(m)].header->alternateEndings; };
        for (int m = span_.first; m <= span_.last; ++m)
        {
            const auto& header = *plan_.measures[static_cast<std::size_t>(m)].header;
            if (header.repeatCloseCount > 2)
            {
                const auto text = juce::String(juce::CharPointer_UTF8("\xc3\x97")) + juce::String(header.repeatCloseCount);
                const auto width = textWidth(text, style::kEnding);
                entries.push_back(textEntry(top_, m, text, plan_.measures[static_cast<std::size_t>(m)].endX - width,
                                            style::kEnding, Ink::annotation, Role::repeat));
            }
        }
        placeAbove(top_, entries, 0.5f);

        entries.clear();
        for (int m = span_.first; m <= span_.last; ++m)
        {
            if (passes(m) == 0)
                continue;
            auto last = m;
            while (last < span_.last && passes(last + 1) == passes(m)
                   && plan_.measures[static_cast<std::size_t>(last)].header->repeatCloseCount == 0)
                ++last;
            const auto left = plan_.measures[static_cast<std::size_t>(m)].x + 0.15f;
            const auto right = plan_.measures[static_cast<std::size_t>(last)].endX - 0.15f;
            const auto opens = m == 0 || passes(m - 1) != passes(m);
            const auto closes = plan_.measures[static_cast<std::size_t>(last)].header->repeatCloseCount > 0;
            const auto text = endingText(passes(m));
            entries.push_back({ m, left, right - left, [this, text, left, right, opens, closes](float y)
            {
                constexpr auto height = 1.9f, line = style::kBracketLine;
                top_.box({ left, y - height, right - left, line }, Ink::annotation, Role::ending);
                if (opens)
                {
                    top_.box({ left, y - height, line, height }, Ink::annotation, Role::ending);
                    top_.text(text, left + 0.5f, y - 0.4f, style::kEnding, Ink::annotation, Role::ending);
                }
                if (closes)
                    top_.box({ right - line, y - height, line, height }, Ink::annotation, Role::ending);
            } });
            m = last;
        }
        placeAbove(top_, entries, 0.4f);
    }

    // Section name, tempo and feel at the start of a measure, side by side.
    void headings()
    {
        std::vector<RowEntry> entries;
        for (int m = span_.first; m <= span_.last; ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            const auto& header = *measure.header;
            const auto label = plan_.options.numbersAndLabels ? juce::String::fromUTF8(header.label.c_str()) : juce::String();

            juce::String tempo;
            const auto opens = m == 0 && plan_.options.firstMeasure == 0;
            if (opens || (m > 0 && header.tempoBpm))
            {
                const auto bpm = plan_.score.tempoAt(m);
                const auto before = m > 0 ? plan_.score.tempoAt(m - 1) : 0.0;
                if (opens || std::abs(bpm - before) > before * 0.01)
                    tempo = tempoText(bpm);
            }
            const auto feelBefore = m > 0 ? plan_.measures[static_cast<std::size_t>(m - 1)].header->tripletFeel : TripletFeel::none;
            const auto newFeel = header.tripletFeel != feelBefore;

            auto width = 0.0f;
            const auto labelWidth = label.isEmpty() ? 0.0f : textWidth(label, style::kLabel) + 1.0f;
            width += label.isEmpty() ? 0.0f : labelWidth + 1.0f;
            width += tempo.isEmpty() ? 0.0f : tempoWidth(tempo) + 1.0f;
            width += newFeel ? kFeelWidth : 0.0f;
            if (width <= 0.0f)
                continue;

            // A narrow last measure cannot hold a long heading, so that one starts further left.
            const auto left = juce::jmax(0.1f, juce::jmin(m == span_.first ? 0.1f : measure.x, span_.right - width));
            const auto feel = header.tripletFeel;
            entries.push_back({ m, left, width, [=, this](float y)
            {
                auto x = left;
                if (label.isNotEmpty())
                {
                    drawLabel(label, x, y, labelWidth);
                    x += labelWidth + 1.0f;
                }
                if (tempo.isNotEmpty())
                {
                    drawTempo(tempo, x, y - 0.35f);
                    x += tempoWidth(tempo) + 1.0f;
                }
                if (newFeel)
                    drawFeel(feel, x, y - 0.35f);
            } });
        }
        placeAbove(top_, entries, 0.6f);
    }

    void drawLabel(const juce::String& text, float x, float bottom, float width)
    {
        constexpr auto height = 2.0f, line = 0.14f;
        juce::Path frame;
        frame.addRoundedRectangle(x, bottom - height, width, height, 0.35f);
        juce::Path outline;
        juce::PathStrokeType(line).createStrokedPath(outline, frame, {}, 20.0f);
        top_.path(std::move(outline), Ink::label, Role::label);
        top_.text(text, x + 0.5f, bottom - 0.42f, style::kLabel, Ink::label, Role::label);
    }

    static float tempoWidth(const juce::String& bpm) { return 1.4f + textWidth("= " + bpm, style::kTempo); } // note included

    void drawTempo(const juce::String& bpm, float x, float baseline)
    {
        top_.glyph(glyphs::metronomeQuarter, x, baseline - 0.32f, Ink::note, Role::tempo, 0.62f);
        top_.text("= " + bpm, x + 1.4f, baseline, style::kTempo, Ink::note, Role::tempo);
    }

    // Two even notes = a long and a short one under a 3.
    void drawFeel(TripletFeel feel, float x, float baseline)
    {
        if (feel == TripletFeel::none)
        {
            top_.text("straight", x, baseline, style::kTechnique, Ink::annotation, Role::tempo);
            return;
        }
        constexpr auto scale = 0.6f, stem = 1.75f, headWidth = 1.18f * scale;
        const auto y = baseline - 0.3f;
        const auto note = [&](float at)
        {
            top_.glyph(glyphs::headBlack, at, y, Ink::note, Role::tempo, scale);
            top_.box({ at + headWidth - 0.1f, y - stem, 0.1f, stem - 0.1f }, Ink::note, Role::tempo);
        };
        const auto beam = [&](float from, float to, int level)
        {
            top_.box({ from + headWidth - 0.1f, y - stem + 0.42f * static_cast<float>(level), to - from + 0.1f, 0.28f },
                     Ink::note, Role::tempo);
        };
        const auto sixteenth = feel == TripletFeel::sixteenth;
        note(x);
        note(x + 1.3f);
        beam(x, x + 1.3f, 0);
        if (sixteenth)
            beam(x, x + 1.3f, 1);
        top_.text("=", x + 2.5f, baseline, style::kTempo, Ink::note, Role::tempo);

        const auto right = x + 4.0f;
        note(right);
        note(right + 1.6f);
        if (sixteenth)
        {
            beam(right, right + 1.6f, 0);
            beam(right + 0.95f, right + 1.6f, 1);
        }
        else
        {
            top_.glyph(glyphs::flagEighthUp, right + 1.6f + headWidth - 0.1f, y - stem, Ink::note, Role::tempo, scale * 0.8f);
        }
        const auto& three = musicGlyph(glyphs::tupletZero + 3).bounds;
        top_.glyph(glyphs::tupletZero + 3, right + 1.0f, y - stem - 0.2f, Ink::note, Role::tempo, 0.6f * 1.4f / three.getHeight());
    }

    void dynamics()
    {
        // The mark in force carries over from the measures before this system.
        auto level = -1;
        std::vector<RowEntry> entries;
        for (int m = 0; m <= span_.last; ++m)
        {
            const auto& measure = plan_.measures[static_cast<std::size_t>(m)];
            const auto silent = std::none_of(measure.beats.begin(), measure.beats.end(),
                                             [](const BeatPlan& b) { return b.voice == 0 && !b.beat->isRest(); });
            for (const auto& beat : measure.beats)
            {
                if (beat.beat->isRest() || beat.voice != (silent ? 1 : 0))
                    continue;
                const auto next = dynamicLevel(beat.beat->velocity);
                if (next == level)
                    continue;
                level = next;
                if (m < span_.first)
                    continue;
                constexpr char32_t codes[] { glyphs::dynamicPPP, glyphs::dynamicPP, glyphs::dynamicPiano, glyphs::dynamicMP,
                                             glyphs::dynamicMF, glyphs::dynamicForte, glyphs::dynamicFF, glyphs::dynamicFFF };
                const auto code = codes[level];
                constexpr auto scale = 0.8f;
                const auto shape = musicGlyph(code).bounds * scale; // starts left of its origin
                const auto left = centre(measure, beat) - shape.getWidth() * 0.5f;
                entries.push_back({ m, left, shape.getWidth(), [this, code, left, shape](float y)
                                    { top_.glyph(code, left - shape.getX(), y, Ink::annotation, Role::dynamics, scale); } });
            }
        }

        const auto endless = plan_.options.width <= 0.0f;
        const auto clear = [&](const RowEntry& e) { return top_.below.reach(e.left - 0.2f, e.left + e.width + 0.2f) + 1.8f; };
        auto common = 0.0f;
        for (const auto& entry : entries)
            common = juce::jmax(common, clear(entry));
        for (const auto& entry : entries)
            entry.draw(endless ? clear(entry) : common);
    }

    static constexpr float kFeelWidth = 7.2f;

    const SystemSpan& span_;
    const TrackPlan& plan_;
    StaffCanvas& host_;
    StaffCanvas& top_;
    bool onTab_;
};
} // namespace

void engraveMarks(const SystemSpan& span, StaffCanvas* staff, StaffCanvas* tab)
{
    MarkEngraver(span, staff, tab).run();
}

} // namespace toanjam
