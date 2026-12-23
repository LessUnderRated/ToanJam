#include "song/SongDocument.h"

namespace toanjam
{

namespace
{
constexpr std::size_t kMaxUndoSteps = 200;
}

SongDocument::SongDocument()
{
    openScore(makeEmptyScore());
}

void SongDocument::openSong(Song song, juce::File source)
{
    if (song.beats.empty())
        song.rebuildBeatsFromTempoMap();

    auto notated = notateSong(song);
    State state;
    state.song = std::make_shared<const Song>(std::move(song));
    state.score = std::make_shared<const Score>(std::move(notated.score));
    state.timeline = std::make_shared<const std::vector<PlayedMeasure>>(std::move(notated.timeline));
    replace(std::move(state), std::move(source));
}

void SongDocument::openScore(Score score, juce::File source)
{
    auto compiled = compileScore(score);
    State state;
    state.song = std::make_shared<const Song>(std::move(compiled.song));
    state.score = std::make_shared<const Score>(std::move(score));
    state.timeline = std::make_shared<const std::vector<PlayedMeasure>>(std::move(compiled.timeline));
    replace(std::move(state), std::move(source));
}

void SongDocument::replace(State state, juce::File source)
{
    state.revision = nextRevision_++;
    savedRevision_ = state.revision;
    state_ = std::move(state);
    file_ = std::move(source);
    cursor_ = {};
    undo_.clear();
    redo_.clear();
    lastMergeId_.clear();
    listeners_.call([](Listener& l) { l.songReplaced(); });
}

SongDocument::Cursor SongDocument::clamped(Cursor cursor) const
{
    const auto& score = *state_.score;
    if (score.tracks.empty() || score.measures.empty())
        return {};

    cursor.track = juce::jmin(cursor.track, score.tracks.size() - 1);
    const auto& track = score.tracks[cursor.track];
    cursor.measure = juce::jlimit(0, static_cast<int>(score.measures.size()) - 1, cursor.measure);
    cursor.voice = juce::jlimit(0, 1, cursor.voice);
    cursor.stringIndex = juce::jlimit(0, juce::jmax(0, static_cast<int>(track.tuningMidi.size()) - 1),
                                      cursor.stringIndex);

    // One past the last beat is allowed: that is where typing appends.
    auto beatCount = 0;
    if (static_cast<std::size_t>(cursor.measure) < track.measures.size())
        beatCount = static_cast<int>(track.measures[static_cast<std::size_t>(cursor.measure)]
                                         .voices[static_cast<std::size_t>(cursor.voice)].beats.size());
    cursor.beat = juce::jlimit(0, beatCount, cursor.beat);
    return cursor;
}

void SongDocument::setActiveTrackIndex(std::size_t index)
{
    auto cursor = cursor_;
    cursor.track = index;
    setCursor(cursor);
}

void SongDocument::setCursor(Cursor cursor)
{
    cursor = clamped(cursor);
    if (cursor == cursor_)
        return;

    const auto trackChanged = cursor.track != cursor_.track;
    cursor_ = cursor;
    lastMergeId_.clear();
    if (trackChanged)
        listeners_.call([](Listener& l) { l.activeTrackChanged(); });
    listeners_.call([](Listener& l) { l.cursorChanged(); });
}

void SongDocument::edit(const juce::String& name, const std::function<void(Score&)>& change,
                        const juce::String& mergeId)
{
    auto score = *state_.score;
    change(score);
    for (auto& track : score.tracks)
        track.measures.resize(score.measures.size());

    auto compiled = compileScore(score);
    const auto merge = mergeId.isNotEmpty() && mergeId == lastMergeId_ && !undo_.empty();
    if (!merge)
    {
        state_.cursor = cursor_;
        undo_.push_back(state_);
        if (undo_.size() > kMaxUndoSteps)
            undo_.erase(undo_.begin());
    }
    redo_.clear();

    state_.song = std::make_shared<const Song>(std::move(compiled.song));
    state_.score = std::make_shared<const Score>(std::move(score));
    state_.timeline = std::make_shared<const std::vector<PlayedMeasure>>(std::move(compiled.timeline));
    state_.editName = name;
    state_.revision = nextRevision_++;

    const auto before = cursor_;
    cursor_ = clamped(cursor_);
    listeners_.call([](Listener& l) { l.songEdited(); });
    if (cursor_.track != before.track)
        listeners_.call([](Listener& l) { l.activeTrackChanged(); });
    if (!(cursor_ == before))
        listeners_.call([](Listener& l) { l.cursorChanged(); });
    lastMergeId_ = mergeId;
}

void SongDocument::restore(std::vector<State>& from, std::vector<State>& to)
{
    state_.cursor = cursor_;
    // Each state carries the name of the edit that made it, so names travel with the swap.
    to.push_back(state_);
    state_ = std::move(from.back());
    from.pop_back();
    lastMergeId_.clear();

    const auto before = cursor_;
    cursor_ = clamped(state_.cursor);
    listeners_.call([](Listener& l) { l.songEdited(); });
    if (cursor_.track != before.track)
        listeners_.call([](Listener& l) { l.activeTrackChanged(); });
    listeners_.call([](Listener& l) { l.cursorChanged(); });
}

bool SongDocument::undo()
{
    if (undo_.empty())
        return false;
    restore(undo_, redo_);
    return true;
}

bool SongDocument::redo()
{
    if (redo_.empty())
        return false;
    restore(redo_, undo_);
    return true;
}

juce::String SongDocument::undoName() const
{
    return undo_.empty() ? juce::String() : state_.editName;
}

juce::String SongDocument::redoName() const
{
    return redo_.empty() ? juce::String() : redo_.back().editName;
}

void SongDocument::markSaved(const juce::File& file)
{
    file_ = file;
    savedRevision_ = state_.revision;
}

} // namespace toanjam
