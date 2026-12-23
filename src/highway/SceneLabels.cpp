#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
constexpr int kNumberedEvents = 4;
constexpr float kClearance = 0.022f; // text fades in over this distance from what is in front of it
constexpr Vec3 kRight { 1.0f, 0.0f, 0.0f };

ScreenBox screenBox(const SceneContext& c, std::initializer_list<Vec3> corners)
{
    const auto aspect = static_cast<float>(c.frame.width) / static_cast<float>(c.frame.height);
    ScreenBox box { 1.0e9f, 1.0e9f, -1.0e9f, -1.0e9f };
    for (const auto corner : corners)
    {
        const auto p = c.camera.project(corner);
        box = { std::min(box.left, p.x * aspect), std::min(box.bottom, p.y), std::max(box.right, p.x * aspect), std::max(box.top, p.y) };
    }
    return box;
}

float barelyAhead(double secondsAhead, float full, float gone)
{
    return 1.0f - smoothstep(full, gone, static_cast<float>(secondsAhead));
}

juce::String bendText(float semitones)
{
    static const std::array<const char*, 4> fractions { "", "\xc2\xbc", "\xc2\xbd", "\xc2\xbe" };
    const auto quarters = juce::roundToInt(std::abs(semitones) * 2.0f); // of a whole tone
    if (quarters == 4)
        return "full";
    const auto whole = quarters / 4;
    return (whole > 0 ? juce::String(whole) : juce::String())
         + juce::String(juce::CharPointer_UTF8(fractions[static_cast<std::size_t>(quarters % 4)]));
}

// How the string is sounded: the symbol that fits on a block.
juce::String attackText(const PreparedNote& note)
{
    if (note.continues)
        return {};
    if (note.has(Technique::pinchHarmonic))
        return markText(Mark::pinchHarmonic);
    if (note.has(Technique::harmonic))
        return markText(Mark::harmonic);
    if (note.has(Technique::tap))
        return "T";
    if (note.has(Technique::slap))
        return "S";
    if (note.has(Technique::pop))
        return "P";
    if (note.has(Technique::hammerOn))
        return markText(Mark::hammerOn);
    if (note.has(Technique::pullOff))
        return markText(Mark::pullOff);
    return {};
}

// How it is played besides that. For a chord this is said once.
juce::String mannerText(const PreparedNote& note, bool palmMuteTag)
{
    juce::String text;
    if (note.has(Technique::heavyAccent))
        text << markText(Mark::heavyAccent);
    else if (note.has(Technique::accent))
        text << markText(Mark::accent);
    if (note.has(Technique::staccato))
        text << markText(Mark::staccato);
    if (note.has(Technique::tremoloPicking))
        text << markText(Mark::tremolo);
    if (note.has(Technique::vibrato))
        text << markText(Mark::vibrato);
    if (note.has(Technique::trill))
        text << "tr";
    if (palmMuteTag)
        text << "PM";
    return text;
}

class Placer
{
public:
    Placer(const SceneContext& context, TextAtlas& atlas) : c_(context), atlas_(atlas) {}

    std::vector<Label> place()
    {
        const auto& track = c_.track;
        const auto end = firstAtOrAfter(track.onsets, c_.horizonSec());
        const auto first = firstAtOrAfter(track.onsets, c_.now());
        for (auto i = track.firstNoteEndingAfter(c_.now()); i < track.notes.size() && track.notes[i].startSec < c_.horizonSec(); ++i)
            addNote(track.notes[i]);
        for (auto onset = first; onset != end; ++onset)
            if (onset->chord)
                addChord(*onset);
        for (const auto& span : track.arpeggios)
            if (span.startSec > c_.now() && span.startSec < c_.horizonSec())
                addName(span.startSec, span.name, c_.laneEdges(c_.track.handAt(span.startSec + 0.01).fret, 1).first);
        addNumbers(first, end);
        hideCovered();
        return std::move(labels_);
    }

private:
    struct Obstacle
    {
        double timeSec;
        ScreenBox box;
    };

    void add(Label label)
    {
        if (label.text.isEmpty() || label.alpha <= 0.0f)
            return;
        const auto width = atlas_.width(label.text) * label.height;
        const auto shift = label.align == Align::left ? 0.0f : label.align == Align::centre ? 0.5f : 1.0f;
        const auto a = label.origin - kRight * (width * shift);
        const auto b = a + kRight * width;
        const auto up = label.up * label.height;
        label.box = screenBox(c_, { a, b, a + up, b + up });
        labels_.push_back(std::move(label));
    }

    // Text facing the camera with its middle here.
    Label mark(double timeSec, const juce::String& text, Vec3 centre, float height, float alpha) const
    {
        Label label;
        label.timeSec = timeSec;
        label.text = text;
        label.up = c_.camera.up();
        label.origin = centre - label.up * (height * 0.5f);
        label.height = height;
        label.ink = ink::white;
        label.alpha = alpha;
        return label;
    }

    void addNote(const PreparedNote& note)
    {
        const auto& onset = c_.onsetOf(note);
        const auto until = note.startSec - c_.now();
        if (until > 0.0 && !isBar(onset))
        {
            const auto box = c_.boxOf(note);
            obstacles_.push_back({ note.startSec, screenBoxOf(c_, box) });
            if (!c_.track.percussion)
                addMarks(note, onset, box, until);
        }
        addBends(note);
        if (note.slideTo > 0 && note.slidePitched && !note.has(Technique::linkNext) && note.endSec > c_.now())
        {
            auto at = c_.soundingPoint(note, note.endSec);
            at.z = c_.zAt(note.endSec);
            add(mark(note.endSec, juce::String(note.slideTo), at + c_.camera.up() * 0.2f, 0.30f,
                     barelyAhead(note.endSec - c_.now(), 1.6f, 2.4f)));
        }
    }

    void addMarks(const PreparedNote& note, const Onset& onset, const NoteBox& box, double until)
    {
        const auto alpha = barelyAhead(until, 1.5f, 2.2f);
        const auto front = box.centre + normalised(c_.camera.eye() - box.centre) * box.halfDepth;
        const auto numbered = c_.style.openFrames && note.fret > 0; // the block is taken by its number
        if (note.has(Technique::mute))
            add(mark(note.startSec, markText(Mark::dead), front, 0.25f, alpha));

        auto above = mannerText(note, onset.palmMuteTag);
        if (onset.chord)
            above.clear();
        if (const auto attack = attackText(note); !numbered)
            add(mark(note.startSec, attack, front, onset.chord || note.fret == 0 ? 0.20f : 0.27f, alpha));
        else
            above = attack + (attack.isNotEmpty() && above.isNotEmpty() ? " " : "") + above;
        add(mark(note.startSec, above, front + c_.camera.up() * (box.halfHeight + 0.24f), 0.25f, alpha));
    }

    void addBends(const PreparedNote& note)
    {
        for (int i = 0; i < note.bendMarkCount; ++i)
        {
            const auto& bend = c_.track.bendMarks[static_cast<std::size_t>(note.firstBendMark + i)];
            const auto until = bend.timeSec - c_.now();
            if (until <= 0.0)
                continue;
            auto at = c_.soundingPoint(note, bend.timeSec);
            at.z = c_.zAt(bend.timeSec) - 0.02f;
            const auto alpha = barelyAhead(until, 2.0f, 2.8f);
            const auto up = (bend.step * c_.pushPerSemitone(note.stringIndex) > 0.0f) != bend.release;
            add(mark(bend.timeSec, markText(up ? Mark::arrowUp : Mark::arrowDown), at, 0.24f, alpha));
            if (!bend.release && note.maxBend != 0.0f)
                add(mark(bend.timeSec, (bend.step < 0.0f ? "-" : "") + bendText(bend.step), at + c_.camera.up() * 0.36f, 0.30f, alpha));
        }
    }

    void addChord(const Onset& onset)
    {
        const auto until = onset.timeSec - c_.now();
        const auto z = c_.zAt(onset.timeSec);
        const auto [left, right] = chordEdges(c_, onset);
        auto manner = mannerText(c_.noteOf(onset, 0), onset.palmMuted);
        if (isBar(onset))
        {
            obstacles_.push_back({ onset.timeSec, screenBox(c_, { { left, 0.0f, z }, { right, 0.0f, z }, { left, 0.12f, z }, { right, 0.12f, z } }) });
            if (onset.muted)
                manner = markText(Mark::dead) + manner;
            add(mark(onset.timeSec, manner, { (left + right) * 0.5f, 0.32f, z }, 0.27f, barelyAhead(until, 1.6f, 2.4f)));
            return;
        }
        addName(onset.timeSec, onset.name, left);
        auto label = mark(onset.timeSec, manner, { right + 0.12f, c_.layout.topY() - 0.1f, z }, 0.27f, barelyAhead(until, 1.6f, 2.4f));
        label.align = Align::left;
        add(label);
    }

    // Chord names stand to the left of their frame, or above it where the picture ends.
    void addName(double timeSec, const std::string& name, float left)
    {
        const auto text = juce::String(juce::CharPointer_UTF8(name.c_str()));
        constexpr float kHeight = 0.40f;
        const auto z = c_.zAt(timeSec);
        auto label = mark(timeSec, text, { left - 0.14f, c_.layout.topY() - 0.12f, z }, kHeight,
                          barelyAhead(timeSec - c_.now(), 2.6f, 3.4f));
        label.kind = Label::Kind::name;
        label.align = Align::right;
        if (label.origin.x - atlas_.width(text) * kHeight < c_.camera.leftEdge(z) + 0.2f)
        {
            label.align = Align::left;
            label.origin = { left, c_.layout.topY() + 0.12f, z };
        }
        add(label);
    }

    using OnsetIterator = std::vector<Onset>::const_iterator;

    void addNumbers(OnsetIterator first, OnsetIterator end)
    {
        if (first == end || c_.track.percussion)
            return;
        // As the next event lands, the one after the last numbered fades in to take over.
        const auto gap = first == c_.track.onsets.begin() ? 1.0 : first->timeSec - (first - 1)->timeSec;
        const auto handover = 1.0f - saturate(static_cast<float>((first->timeSec - c_.now()) / std::min(0.15, gap)));
        const auto isNumbered = [&](const Onset& onset)
        {
            for (int i = 0; i < onset.noteCount; ++i)
                if (const auto& note = c_.noteOf(onset, i); note.fret > 0 && !note.has(Technique::mute))
                    return !isBar(onset);
            return false;
        };

        int rank = 0;
        for (auto onset = first; onset != end && rank <= kNumberedEvents; ++onset)
        {
            if (!isNumbered(*onset))
                continue;
            auto alpha = onset == first ? 1.0f : 0.85f;
            if (onset->echo && onset != first)
            {
                if (onset != first + 1)
                    continue;
                alpha *= handover;
            }
            else if (rank == kNumberedEvents)
            {
                alpha *= isNumbered(*first) ? handover : 0.0f;
            }
            ++rank;
            addNumbersOf(*onset, alpha * c_.settings.numberOpacity);
        }
    }

    void addNumbersOf(const Onset& onset, float alpha)
    {
        std::array<bool, 64> done {};
        for (int i = 0; i < onset.noteCount; ++i)
        {
            const auto& note = c_.noteOf(onset, i);
            if (note.fret == 0 || note.has(Technique::mute))
                continue;
            const juce::String text(note.fret);
            Label label;
            if (c_.style.openFrames)
            {
                constexpr float kHeight = 0.24f;
                const auto box = c_.boxOf(note);
                label = mark(onset.timeSec, text, box.centre + normalised(c_.camera.eye() - box.centre) * 0.08f, kHeight, alpha);
            }
            else
            {
                auto& seen = done[static_cast<std::size_t>(note.fret) % done.size()];
                if (seen)
                    continue;
                seen = true;
                label.timeSec = onset.timeSec;
                label.text = text;
                label.up = normalised({ 0.0f, 1.0f, 0.55f });
                label.height = std::min(0.46f, 0.9f * c_.layout.cellWidth(note.fret) / atlas_.width(text));
                label.origin = { c_.layout.fretX(static_cast<float>(note.fret)), 0.06f, c_.zAt(onset.timeSec) };
                label.ink = ink::white;
                label.alpha = alpha;
            }
            label.kind = Label::Kind::fret;
            add(label);
        }
    }

    void hideCovered()
    {
        std::stable_sort(labels_.begin(), labels_.end(), [](const Label& a, const Label& b)
                         { return a.timeSec != b.timeSec ? a.timeSec < b.timeSec : a.kind < b.kind; });
        const ScreenBox row { -100.0f, -100.0f, 100.0f, fretRowTop(c_) };
        for (std::size_t i = 0; i < labels_.size(); ++i)
        {
            auto& label = labels_[i];
            auto gap = label.box.gapTo(row);
            for (const auto& obstacle : obstacles_)
                if (obstacle.timeSec < label.timeSec - 0.001)
                    gap = std::min(gap, label.box.gapTo(obstacle.box));
            for (std::size_t j = 0; j < i; ++j)
                gap = std::min(gap, label.box.gapTo(labels_[j].box));
            label.alpha *= smoothstep(0.0f, kClearance, gap);
        }
        std::erase_if(labels_, [](const Label& label) { return label.alpha < 0.01f; });
    }

    const SceneContext& c_;
    TextAtlas& atlas_;
    std::vector<Label> labels_;
    std::vector<Obstacle> obstacles_;
};

constexpr Vec3 kRowUp { 0.0f, 0.93f, 0.37f };
constexpr float kRowHeight = 0.34f;
constexpr float kRowZ = -0.12f;
} // namespace

float ScreenBox::gapTo(const ScreenBox& other) const
{
    const auto x = std::max({ 0.0f, other.left - right, left - other.right });
    const auto y = std::max({ 0.0f, other.bottom - top, bottom - other.top });
    return std::max(x, y);
}

ScreenBox screenBoxOf(const SceneContext& c, const NoteBox& note)
{
    const Vec3 w { note.halfWidth, 0.0f, 0.0f };
    const Vec3 h { 0.0f, note.halfHeight, 0.0f };
    const Vec3 d { 0.0f, 0.0f, note.halfDepth };
    return screenBox(c, { note.centre - w - h - d, note.centre + w - h - d, note.centre - w + h + d, note.centre + w + h + d });
}

std::vector<Label> placeLabels(const SceneContext& c, TextAtlas& atlas)
{
    return Placer(c, atlas).place();
}

void drawLabels(const std::vector<Label>& labels, FlatPainter& painter)
{
    for (auto label = labels.rbegin(); label != labels.rend(); ++label)
        painter.text(label->text, label->origin, kRight, label->up, label->height, label->align, label->ink.withAlpha(label->alpha), 1.0f);
}

float fretRowTop(const SceneContext& c)
{
    return c.camera.project(Vec3 { c.camera.eye().x, 0.08f, kRowZ } + kRowUp * (kRowHeight * 1.3f)).y;
}

void drawFretRow(const SceneContext& c, FlatPainter& painter)
{
    const auto& layout = c.layout;
    const auto& onsets = c.track.onsets;
    const auto next = std::upper_bound(onsets.begin(), onsets.end(), c.now(),
                                       [](double t, const Onset& onset) { return t < onset.timeSec; });
    const auto since = next == onsets.begin() ? 1.0f : static_cast<float>(c.now() - (next - 1)->timeSec);
    const auto [left, right] = c.laneAt(c.now());

    struct Cue
    {
        float strength = 0.0f;
        Ink ink = ink::white;
    };
    std::vector<Cue> cues(static_cast<std::size_t>(layout.fretCount()) + 1);
    const auto cue = [&](const Onset& onset, float strength)
    {
        for (int i = 0; i < onset.noteCount; ++i)
            if (const auto& note = c.noteOf(onset, i); note.fret <= layout.fretCount())
                if (auto& entry = cues[static_cast<std::size_t>(note.fret)]; strength > entry.strength)
                    entry = { strength, ink::white.mixed(c.noteInk(note).lit(1.25f), onset.chord ? 0.3f : 0.85f) };
    };
    if (next != onsets.begin())
        cue(*(next - 1), 1.0f - saturate(since / 0.12f));
    if (next != onsets.end())
        cue(*next, saturate(since / 0.08f));

    for (int fret = 1; fret <= layout.fretCount(); ++fret)
    {
        const auto x = layout.fretX(static_cast<float>(fret));
        const auto cell = layout.cellWidth(fret);
        const auto held = c.track.percussion ? 1.0f : saturate((x - left) / cell + 0.5f) * saturate((right - x) / cell + 0.5f);
        const auto& entry = cues[static_cast<std::size_t>(fret)];
        const auto text = c.track.percussion ? juce::String(drumLaneName(fret)) : juce::String(fret);
        const auto height = std::min(kRowHeight * lerp(0.78f, 1.0f, held) * lerp(1.0f, 1.3f, entry.strength),
                                     lerp(0.8f, 0.98f, entry.strength) * cell / painter.textWidth(text));
        painter.text(text, { x, 0.08f, kRowZ }, kRight, kRowUp, height, Align::centre,
                     ink::white.mixed(entry.ink, entry.strength)
                         .withAlpha(std::max(lerp(0.26f, 1.0f, held), entry.strength) * c.settings.numberOpacity), 0.8f);
    }
}

} // namespace toanjam::highway
