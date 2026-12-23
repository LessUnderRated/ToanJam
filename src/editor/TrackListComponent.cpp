#include "editor/TrackListComponent.h"

#include "editor/ScoreCanvas.h"
#include "scoreview/Pitch.h"

namespace toanjam
{

namespace
{
void drawCopies(juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto box = area.withSizeKeepingCentre(9.0f, 9.0f);
    g.drawRoundedRectangle(box.translated(-1.5f, -1.5f), 1.5f, 1.3f);
    g.fillRoundedRectangle(box.translated(1.5f, 1.5f), 1.5f);
}

void drawChevron(juce::Graphics& g, juce::Rectangle<float> area, bool up)
{
    const auto box = area.withSizeKeepingCentre(9.0f, 5.0f);
    juce::Path line;
    line.startNewSubPath(box.getX(), up ? box.getBottom() : box.getY());
    line.lineTo(box.getCentreX(), up ? box.getY() : box.getBottom());
    line.lineTo(box.getRight(), up ? box.getBottom() : box.getY());
    g.strokePath(line, juce::PathStrokeType(1.6f));
}

void drawCross(juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto box = area.withSizeKeepingCentre(8.0f, 8.0f);
    g.drawLine({ box.getTopLeft(), box.getBottomRight() }, 1.6f);
    g.drawLine({ box.getTopRight(), box.getBottomLeft() }, 1.6f);
}
} // namespace

TrackListComponent::TrackListComponent(EditorController& controller, EditorCommands& commands)
    : controller_(controller), commands_(commands)
{
    setOpaque(true);
    clone_.setDrawing([](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour) { drawCopies(g, area); });
    up_.setDrawing([](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour) { drawChevron(g, area, true); });
    down_.setDrawing([](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour) { drawChevron(g, area, false); });
    remove_.setDrawing([](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour) { drawCross(g, area); });
    const std::pair<PaletteButton*, juce::CommandID> tools[] { { &add_, trackAdd }, { &clone_, trackClone },
                                                               { &up_, trackMoveUp }, { &down_, trackMoveDown },
                                                               { &remove_, trackDelete } };
    for (const auto& [button, id] : tools)
    {
        button->setTooltip(commands_.find(id)->name.upToFirstOccurrenceOf("...", false, false));
        button->onClick = [this, id = id] { commands_.run(id); };
        button->isUsable = [this, id = id] { return commands_.find(id)->enabled(); };
        addAndMakeVisible(*button);
    }

    nameEditor_.setFont(Theme::uiFont(13.0f));
    nameEditor_.setSelectAllWhenFocused(true);
    nameEditor_.onReturnKey = [this] { endRename(true); };
    nameEditor_.onEscapeKey = [this] { endRename(false); };
    nameEditor_.onFocusLost = [this] { endRename(true); };
    addChildComponent(nameEditor_);
    refresh();
}

void TrackListComponent::refresh()
{
    for (auto* button : { &add_, &clone_, &up_, &down_, &remove_ })
        button->refresh();
    repaint();
}

void TrackListComponent::pollChannels()
{
    std::vector<int> states;
    for (std::size_t t = 0; t < controller_.score().tracks.size(); ++t)
    {
        const auto channel = controller_.transport().getChannel(ChannelId::track(t));
        states.push_back((channel.muted ? 1 : 0) | (channel.solo ? 2 : 0));
    }
    if (states != channelStates_)
    {
        channelStates_ = std::move(states);
        repaint();
    }
}

int TrackListComponent::trackAt(int y) const
{
    if (rowOf && y >= ScoreCanvas::kHeaderHeight)
        for (std::size_t t = 0; t < controller_.score().tracks.size(); ++t)
            if (rowOf(t).contains(y))
                return static_cast<int>(t);
    return -1;
}

juce::Rectangle<int> TrackListComponent::soloArea(std::size_t track) const
{
    return { getWidth() - 32, rowOf(track).getStart() + 6, 22, ScoreCanvas::kStripHeight - 13 };
}

juce::Rectangle<int> TrackListComponent::muteArea(std::size_t track) const
{
    return soloArea(track).translated(-25, 0);
}

juce::Rectangle<int> TrackListComponent::nameArea(std::size_t track) const
{
    return { 16, rowOf(track).getStart() + 5, muteArea(track).getX() - 22, ScoreCanvas::kStripHeight - 11 };
}

void TrackListComponent::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    if (rowOf)
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(getLocalBounds().withTrimmedTop(ScoreCanvas::kHeaderHeight));
        for (std::size_t t = 0; t < controller_.score().tracks.size(); ++t)
            paintRow(g, t);
        if (dropAt_ >= 0 && dropAt_ != pressed_)
        {
            const auto row = rowOf(static_cast<std::size_t>(dropAt_));
            g.setColour(palette.accent);
            g.fillRect(0, dropAt_ > pressed_ ? row.getEnd() - 2 : row.getStart() - 1, getWidth(), 3);
        }
    }

    g.setColour(palette.text);
    g.setFont(Theme::uiFont(13.0f, true));
    g.drawText("Tracks", 14, 0, 80, ScoreCanvas::kHeaderHeight, juce::Justification::centredLeft);
    g.setColour(palette.line);
    g.fillRect(0, ScoreCanvas::kHeaderHeight - 1, getWidth(), 1);
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

void TrackListComponent::paintRow(juce::Graphics& g, std::size_t index)
{
    const auto& palette = Theme::of(*this);
    const auto& track = controller_.score().tracks[index];
    const auto row = rowOf(index);
    const auto active = index == controller_.cursor().track;
    const juce::Rectangle<int> area(0, row.getStart(), getWidth(), row.getLength());
    if (active)
    {
        g.setColour(palette.raised);
        g.fillRect(area);
    }
    g.setColour(juce::Colour(track.colourArgb).withAlpha(1.0f));
    g.fillRect(area.withWidth(4).reduced(0, active ? 0 : 1));

    g.setColour(palette.text);
    g.setFont(Theme::uiFont(13.0f, active));
    g.drawText(juce::String::fromUTF8(track.name.c_str()), nameArea(index), juce::Justification::centredLeft);
    if (active)
    {
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(11.5f));
        auto details = juce::Rectangle<int>(16, row.getStart() + ScoreCanvas::kStripHeight - 2, getWidth() - 26, 17);
        const auto instrument = track.percussion ? juce::String("Drum kit") : juce::String(juce::MidiMessage::getGMInstrumentName(track.midiProgram));
        g.drawText(instrument, details, juce::Justification::centredLeft);
        if (!track.percussion)
            g.drawText(tuningText(track), details.translated(0, 17), juce::Justification::centredLeft);
    }

    const auto channel = controller_.transport().getChannel(ChannelId::track(index));
    const auto toggle = [&](juce::Rectangle<int> box, const char* letter, bool on, juce::Colour lit)
    {
        g.setColour(on ? lit : active ? palette.hover : palette.raised);
        g.fillRoundedRectangle(box.toFloat(), 4.0f);
        g.setColour(on ? palette.onAccent : palette.muted);
        g.setFont(Theme::uiFont(11.5f, true));
        g.drawText(letter, box, juce::Justification::centred);
    };
    toggle(muteArea(index), "M", channel.muted, palette.record);
    toggle(soloArea(index), "S", channel.solo, palette.accent);
    g.setColour(palette.line);
    g.fillRect(0, row.getEnd() - 1, getWidth(), 1);
}

void TrackListComponent::resized()
{
    auto tools = getLocalBounds().removeFromTop(ScoreCanvas::kHeaderHeight).reduced(8, 11);
    for (auto* button : { &remove_, &down_, &up_, &clone_, &add_ })
    {
        button->setBounds(tools.removeFromRight(26));
        tools.removeFromRight(3);
    }
}

void TrackListComponent::mouseDown(const juce::MouseEvent& e)
{
    endRename(true);
    pressed_ = -1;
    dropAt_ = -1;
    const auto index = trackAt(e.y);
    if (index >= 0)
    {
        const auto track = static_cast<std::size_t>(index);
        if (!e.mods.isPopupMenu() && muteArea(track).contains(e.getPosition()))
        {
            controller_.onToggleMute(track);
            pollChannels();
            return;
        }
        if (!e.mods.isPopupMenu() && soloArea(track).contains(e.getPosition()))
        {
            controller_.onToggleSolo(track);
            pollChannels();
            return;
        }
        controller_.document().setActiveTrackIndex(track);
        pressed_ = index;
    }
    if (e.mods.isPopupMenu() && onContextMenu)
    {
        pressed_ = -1;
        onContextMenu(e.getScreenPosition());
    }
}

void TrackListComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (pressed_ < 0 || std::abs(e.getDistanceFromDragStartY()) < 8)
        return;
    const auto over = trackAt(juce::jmax(ScoreCanvas::kHeaderHeight, e.y));
    dropAt_ = over >= 0 ? over : static_cast<int>(controller_.score().tracks.size()) - 1;
    repaint();
}

void TrackListComponent::mouseUp(const juce::MouseEvent&)
{
    const auto from = std::exchange(pressed_, -1), to = std::exchange(dropAt_, -1);
    if (from >= 0 && to >= 0 && from != to)
        controller_.moveTrack(static_cast<std::size_t>(from), static_cast<std::size_t>(to));
    repaint();
}

void TrackListComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto index = trackAt(e.y);
    if (index >= 0 && nameArea(static_cast<std::size_t>(index)).contains(e.getPosition()))
        startRename(static_cast<std::size_t>(index));
}

void TrackListComponent::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (onScroll)
        onScroll(juce::roundToInt(wheel.deltaY * -200.0f));
}

void TrackListComponent::startRename(std::size_t track)
{
    renaming_ = static_cast<int>(track);
    nameEditor_.setText(juce::String::fromUTF8(controller_.score().tracks[track].name.c_str()), false);
    nameEditor_.setBounds(nameArea(track).expanded(4, 0));
    nameEditor_.setVisible(true);
    nameEditor_.grabKeyboardFocus();
}

void TrackListComponent::endRename(bool keep)
{
    const auto track = std::exchange(renaming_, -1);
    if (track < 0)
        return;
    nameEditor_.setVisible(false);
    if (keep && static_cast<std::size_t>(track) < controller_.score().tracks.size())
        controller_.renameTrack(static_cast<std::size_t>(track), nameEditor_.getText());
}

} // namespace toanjam
