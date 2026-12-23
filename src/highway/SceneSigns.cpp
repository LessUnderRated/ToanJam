#include "highway/SceneParts.h"

namespace toanjam::highway
{

namespace
{
struct Sign
{
    double timeSec = 0.0;
    juce::String text;
    Vec3 origin; // on the baseline
    float height = 0.0f;
    Align align = Align::centre;
    float alpha = 1.0f;
    ScreenBox screen {};
};

// Visible up to full seconds ahead, gone at none.
float within(double secondsAhead, float full, float none)
{
    return 1.0f - smoothstep(full, none, static_cast<float>(secondsAhead));
}

juce::String bendText(float semitones)
{
    static const std::array<const char*, 4> fractions { "", "\xc2\xbc", "\xc2\xbd", "\xc2\xbe" };
    const auto quarters = juce::roundToInt(std::abs(semitones) * 2.0f); // of a whole tone
    if (quarters == 4)
        return "full";
    const auto whole = quarters / 4;
    return (semitones < 0.0f ? "-" : "") + (whole > 0 ? juce::String(whole) : juce::String())
         + juce::String(juce::CharPointer_UTF8(fractions[static_cast<std::size_t>(quarters % 4)]));
}

class SignWriter
{
public:
    SignWriter(const SceneContext& context, TextAtlas& atlas) : c_(context), atlas_(atlas) {}

    void addBends(const PreparedNote& note)
    {
        for (int i = 0; i < note.bendMarkCount; ++i)
        {
            const auto& bend = c_.track.bendMarks[static_cast<std::size_t>(note.firstBendMark + i)];
            const auto until = bend.timeSec - c_.now();
            if (until <= 0.0)
                continue;
            auto at = c_.soundingPoint(note, bend.timeSec);
            at.z = c_.zAt(bend.timeSec);
            const auto alpha = within(until, 3.0f, 3.6f);
            // A string bent before it is struck has its tile here already, which leaves room for the amount only.
            const auto beforehand = bend.timeSec - note.startSec < 0.05;
            const auto up = (bend.step * c_.pushPerSemitone(note.stringIndex) > 0.0f) != bend.release;
            if (!beforehand)
                add(bend.timeSec, markText(up ? Mark::arrowUp : Mark::arrowDown), at, 0.26f, alpha);
            if (!bend.release && note.maxBend != 0.0f)
                add(bend.timeSec, bendText(bend.step), at + c_.camera.up() * (beforehand ? 0.52f : 0.40f), 0.33f, alpha);
        }
    }

    void addSlideTarget(const PreparedNote& note)
    {
        const auto until = note.endSec - c_.now();
        if (note.slideTo <= 0 || !note.slidePitched || note.has(Technique::linkNext) || until <= 0.0)
            return;
        auto at = c_.soundingPoint(note, note.endSec);
        at.z = c_.zAt(note.endSec);
        add(note.endSec, juce::String(note.slideTo), at + c_.camera.up() * 0.24f, 0.30f, within(until, 3.0f, 3.6f));
    }

    void addPalmMute(const Onset& onset)
    {
        if (!onset.palmMuteTag || onset.chord)
            return;
        auto at = c_.soundingPoint(c_.noteOf(onset, 0), onset.timeSec);
        at.z = c_.zAt(onset.timeSec);
        add(onset.timeSec, "PM", at + c_.camera.up() * 0.38f, 0.22f, within(onset.timeSec - c_.now(), 2.4f, 3.0f));
    }

    // The bar of an open string is too thin to write on.
    void addOpenString(const PreparedNote& note)
    {
        const auto until = note.startSec - c_.now();
        if (note.fret != 0 || note.has(Technique::mute) || until <= 0.0 || c_.onsetOf(note).chord)
            return;
        auto at = c_.soundingPoint(note, note.startSec);
        at.z = c_.zAt(note.startSec);
        const auto attack = attackText(note);
        const auto shape = shapeText(note);
        add(note.startSec, attack + (attack.isNotEmpty() && shape.isNotEmpty() ? " " : "") + shape,
            at + c_.camera.up() * 0.26f, 0.24f, within(until, 2.4f, 3.0f));
    }

    // How a chord is struck: over the middle of a bar, or at the right of a frame.
    void addStrike(const Onset& onset)
    {
        const auto& note = c_.noteOf(onset, 0);
        juce::String text;
        if (onset.muted)
            text << markText(Mark::dead);
        if (note.has(Technique::heavyAccent))
            text << markText(Mark::heavyAccent);
        else if (note.has(Technique::accent))
            text << markText(Mark::accent);
        if (onset.palmMuted)
            text << "PM";
        const auto [left, right] = c_.chordEdges(onset);
        const auto z = c_.zAt(onset.timeSec);
        const auto alpha = within(onset.timeSec - c_.now(), 2.4f, 3.0f);
        if (isBar(onset))
            add(onset.timeSec, text, { (left + right) * 0.5f, 0.36f, z }, 0.26f, alpha);
        else
            add(onset.timeSec, text, { right + 0.12f, c_.layout.topY() - 0.14f, z }, 0.26f, alpha, Align::left);
    }

    // To the left of the frame, or above it where the picture ends.
    void addName(double timeSec, const std::string& name, float left)
    {
        constexpr float kHeight = 0.38f;
        const auto text = juce::String(juce::CharPointer_UTF8(name.c_str()));
        const auto z = c_.zAt(timeSec);
        const auto beside = left - 0.14f - atlas_.width(text) * kHeight > c_.camera.leftEdge(z) + 0.4f;
        const auto top = c_.layout.topY();
        add(timeSec, text, beside ? Vec3 { left - 0.14f, top - 0.16f, z } : Vec3 { left, top + 0.26f, z }, kHeight,
            within(timeSec - c_.now(), 3.2f, 3.8f), beside ? Align::right : Align::left);
    }

    void draw(const std::vector<Tile>& tiles, FlatPainter& board)
    {
        std::stable_sort(signs_.begin(), signs_.end(), [](const Sign& a, const Sign& b) { return a.timeSec < b.timeSec; });
        const ScreenBox row { -100.0f, -100.0f, 100.0f, fretRowTop(c_) };
        for (std::size_t i = 0; i < signs_.size(); ++i)
        {
            auto& sign = signs_[i];
            auto gap = sign.screen.gapTo(row);
            for (const auto& tile : tiles)
                gap = std::min(gap, sign.screen.gapTo(tile.screen));
            for (std::size_t j = 0; j < i; ++j)
                gap = std::min(gap, sign.screen.gapTo(signs_[j].screen));
            sign.alpha *= smoothstep(0.0f, 0.25f * (sign.screen.top - sign.screen.bottom), gap);
        }
        for (auto sign = signs_.rbegin(); sign != signs_.rend(); ++sign)
            if (sign->alpha > 0.01f)
                board.text(sign->text, sign->origin, c_.camera.up(), sign->height, sign->align, ink::white.withAlpha(sign->alpha), 1.0f);
    }

private:
    // middle is halfway up the text.
    void add(double timeSec, const juce::String& text, Vec3 middle, float height, float alpha, Align align = Align::centre)
    {
        if (text.isEmpty() || alpha <= 0.0f)
            return;
        const auto origin = middle - c_.camera.up() * (height * 0.5f);
        signs_.push_back({ timeSec, text, origin, height, align, alpha,
                           screenBoxOf(c_, origin, c_.camera.up(), atlas_.width(text) * height, height, align) });
    }

    const SceneContext& c_;
    TextAtlas& atlas_;
    std::vector<Sign> signs_;
};
} // namespace

void drawSigns(const SceneContext& c, const std::vector<Tile>& tiles, TextAtlas& atlas, FlatPainter& board)
{
    SignWriter writer(c, atlas);
    const auto& track = c.track;
    if (!track.percussion)
        for (auto i = track.firstNoteEndingAfter(c.now()); i < track.notes.size() && track.notes[i].startSec < c.horizonSec(); ++i)
        {
            writer.addBends(track.notes[i]);
            writer.addSlideTarget(track.notes[i]);
            writer.addOpenString(track.notes[i]);
        }
    for (auto onset = c.nextOnset(); onset != track.onsets.end() && onset->timeSec < c.horizonSec(); ++onset)
    {
        writer.addPalmMute(*onset);
        if (!onset->chord)
            continue;
        writer.addStrike(*onset);
        if (!isBar(*onset))
            writer.addName(onset->timeSec, onset->name, c.chordEdges(*onset).first);
    }
    for (const auto& span : track.arpeggios)
        if (span.startSec > c.now() && span.startSec < c.horizonSec())
        {
            const auto hand = track.handAt(span.startSec + 0.01);
            writer.addName(span.startSec, span.name, c.laneEdges(hand.fret, hand.width).first);
        }
    writer.draw(tiles, board);
}

} // namespace toanjam::highway
