#include "modules/ModulePanel.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kPlayingHz = 60;
constexpr double kShortestFlash = 0.08; // staccato notes stay visible this long
} // namespace

class ModulePanel::VisibilityWatcher final : public juce::ComponentMovementWatcher
{
public:
    explicit VisibilityWatcher(ModulePanel& panel) : juce::ComponentMovementWatcher(&panel), panel_(panel) {}

    void componentMovedOrResized(bool, bool) override {}
    void componentPeerChanged() override { panel_.showingChanged(); }
    void componentVisibilityChanged() override { panel_.showingChanged(); }
    using juce::ComponentMovementWatcher::componentMovedOrResized;
    using juce::ComponentMovementWatcher::componentVisibilityChanged;

private:
    ModulePanel& panel_;
};

ModulePanel::ModulePanel(SongDocument& document, TransportEngine& transport)
    : document_(document), transport_(transport), watcher_(std::make_unique<VisibilityWatcher>(*this))
{
    document_.addListener(this);
    settings_->addChangeListener(this);
}

ModulePanel::~ModulePanel()
{
    stopTimer();
    settings_->removeChangeListener(this);
    document_.removeListener(this);
}

void ModulePanel::update(double positionSec, bool playing)
{
    const auto moved = positionSec != positionSec_ || playing != playing_;
    positionSec_ = positionSec;
    playing_ = playing;
    if (stale_)
    {
        stale_ = false;
        longestNoteSec_ = 0.0;
        if (const auto song = document_.song(); const auto* track = song->trackAt(document_.activeTrackIndex()))
            for (const auto& note : track->notes)
                longestNoteSec_ = juce::jmax(longestNoteSec_, note.durationSec);
        contentChanged();
        playbackMoved(positionSec_, playing_);
    }
    else if (moved)
    {
        playbackMoved(positionSec_, playing_);
    }
    frame();
}

void ModulePanel::invalidate()
{
    stale_ = true;
    if (isTimerRunning())
        update(transport_.getPositionSec(), transport_.isPlaying());
}

void ModulePanel::showingChanged()
{
    if (!isShowing())
        stopTimer();
    else if (!isTimerRunning())
    {
        startTimerHz(idleHz_);
        timerCallback();
    }
}

void ModulePanel::timerCallback()
{
    const auto playing = transport_.isPlaying();
    if (const auto interval = 1000 / (playing ? kPlayingHz : idleHz_); interval != getTimerInterval())
        startTimer(interval);
    update(transport_.getPositionSec(), playing);
}

void ModulePanel::paint(juce::Graphics& g)
{
    g.fillAll(Theme::of(*this).background);
}

void ModulePanel::colourChanged()
{
    stale_ = true;
    repaint();
}

void ModulePanel::lookAndFeelChanged()
{
    colourChanged();
}

const ScoreTrack* ModulePanel::activeTrack() const
{
    const auto& tracks = document_.score()->tracks;
    const auto index = document_.activeTrackIndex();
    return index < tracks.size() ? &tracks[index] : nullptr;
}

int ModulePanel::keySignature() const
{
    const auto score = document_.score();
    const auto measure = playing_ ? scorePositionAt(*score, document_.timeline(), positionSec_).measureIndex
                                  : document_.cursor().measure;
    return measure >= 0 && measure < static_cast<int>(score->measures.size())
               ? score->measures[static_cast<std::size_t>(measure)].keySignature
               : 0;
}

std::vector<StringFret> ModulePanel::currentNotes() const
{
    std::vector<StringFret> result;
    if (playing_)
    {
        const auto song = document_.song();
        const auto* track = song->trackAt(document_.activeTrackIndex());
        if (track == nullptr)
            return result;
        auto it = std::upper_bound(track->notes.begin(), track->notes.end(), positionSec_,
                                   [](double t, const Note& note) { return t < note.timeSec; });
        const auto reach = juce::jmax(longestNoteSec_, kShortestFlash);
        while (it != track->notes.begin() && std::prev(it)->timeSec >= positionSec_ - reach)
        {
            --it;
            const auto taken = !track->percussion && std::any_of(result.begin(), result.end(), [&](const StringFret& p)
            { return p.stringIndex == it->stringIndex; });
            if (!taken && positionSec_ < it->timeSec + juce::jmax(it->durationSec, kShortestFlash))
                result.push_back({ it->stringIndex, it->fret });
        }
        return result;
    }

    const auto* track = activeTrack();
    const auto& at = document_.cursor();
    if (track == nullptr || at.measure >= static_cast<int>(track->measures.size()))
        return result;
    const auto& beats = track->measures[static_cast<std::size_t>(at.measure)]
                            .voices[static_cast<std::size_t>(at.voice)].beats;
    if (at.beat < static_cast<int>(beats.size()))
        for (const auto& note : beats[static_cast<std::size_t>(at.beat)].notes)
            result.push_back({ note.stringIndex, note.fret });
    return result;
}

juce::String ModulePanel::labelFor(int pitch, const std::vector<int>& sounding) const
{
    const auto scale = settings_->values().scale();
    const auto pitchClass = theory::pitchClassOf(pitch);
    if (settings_->values().labels == NoteLabels::intervals)
    {
        if (scale)
            if (const auto interval = scale->intervalOf(pitchClass))
                return interval->name();
        static constexpr std::array names { "1", "b2", "2", "b3", "3", "4", "b5", "5", "b6", "6", "b7", "7" };
        const auto lowest = sounding.empty() ? pitch : *std::min_element(sounding.begin(), sounding.end());
        const auto root = scale ? scale->rootPitchClass() : lowest;
        return names[static_cast<std::size_t>(theory::pitchClassOf(pitch - root))];
    }
    if (scale)
        if (const auto name = scale->spell(pitchClass))
            return name->text();
    return theory::spellInKey(pitchClass, keySignature()).text();
}

juce::Colour ModulePanel::trackColour() const
{
    const auto* track = activeTrack();
    return juce::Colour(track != nullptr ? track->colourArgb : 0xfffdd31b).withAlpha(1.0f);
}

} // namespace toanjam
