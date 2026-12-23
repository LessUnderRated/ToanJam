#include "plugins/ChainCanvas.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr float kSmallestFit = 0.62f; // two rows in the lowest dock
constexpr float kSmallestZoom = 0.5f;
constexpr float kLargestZoom = 1.5f;

juce::Path wirePath(juce::Point<float> from, juce::Point<float> to)
{
    const auto reach = juce::jlimit(12.0f, 120.0f, std::abs(to.x - from.x) * 0.5f + std::abs(to.y - from.y) * 0.1f);
    juce::Path path;
    path.startNewSubPath(from);
    path.cubicTo(from.translated(reach, 0.0f), to.translated(-reach, 0.0f), to);
    return path;
}
} // namespace

ChainCanvas::ChainCanvas(PluginChain& chain) : chain_(chain)
{
    setTitle("Plugin wiring");
    setWantsKeyboardFocus(true);
    for (auto* end : { &input_, &output_ })
    {
        addAndMakeVisible(end);
        end->addMouseListener(this, false);
    }
    chain_.addListener(this);
    chainChanged();
}

ChainCanvas::~ChainCanvas()
{
    chain_.removeListener(this);
}

// ---------------------------------------------------------------- Following the chain

void ChainCanvas::chainChanged()
{
    const auto nodes = chain_.nodes();
    const auto known = [&](const auto& view)
    { return std::any_of(nodes.begin(), nodes.end(), [&](const auto& info) { return info.id == view->nodeId(); }); };

    auto differs = std::erase_if(views_, [&](const auto& view) { return !known(view); }) > 0;
    for (const auto& info : nodes)
    {
        const auto view = std::find_if(views_.begin(), views_.end(), [&](const auto& other) { return other->nodeId() == info.id; });
        if (view != views_.end())
        {
            (*view)->show(info);
            continue;
        }
        differs = true;
        auto& added = views_.emplace_back(std::make_unique<ChainNodeView>(info));
        added->onOpen = [this, id = info.id] { onOpenEditor(id, false); };
        added->onBypass = [this, id = info.id](bool bypassed) { chain_.setBypassed(id, bypassed); };
        added->onMenu = [this, id = info.id] { showNodeMenu(id); };
        added->addMouseListener(this, false);
        addAndMakeVisible(*added);
    }
    if (differs)
    {
        loose_.reset(); // it may have lost its plugin
        drag_ = Drag::none;
        input_.toFront(false);
        output_.toFront(false);
    }

    const auto& wires = chain_.wires();
    for (auto* wire : { &selectedWire_, &hoveredWire_ })
        if (wire->has_value() && std::find(wires.begin(), wires.end(), **wire) == wires.end())
            wire->reset();
    if (boardOf(selectedNode_) == nullptr)
        selectedNode_ = 0;

    differs ? fit() : placeNodes();
    repaint();
}

void ChainCanvas::fit()
{
    juce::Rectangle<float> content;
    for (const auto& view : views_)
    {
        const auto& position = view->info().position;
        const juce::Rectangle<float> box(position.x, position.y - ChainNodeView::kHeight * 0.5f, ChainNodeView::kWidth, ChainNodeView::kHeight);
        content = content.isEmpty() ? box : content.getUnion(box);
    }
    auto area = getLocalBounds().toFloat().reduced(ChainEndPins::kWidth + 22.0f, 4.0f);
    if (area.isEmpty() || content.isEmpty())
    {
        scale_ = 1.0f;
        origin_ = getLocalBounds().toFloat().getCentre();
        return placeNodes();
    }
    scale_ = juce::jlimit(kSmallestFit, 1.0f, juce::jmin(area.getWidth() / content.getWidth(), area.getHeight() / content.getHeight()));
    origin_ = area.getCentre() - content.getCentre() * scale_;
    if (content.getWidth() * scale_ > area.getWidth()) // starts at the start
        origin_.x = area.getX() - content.getX() * scale_;
    placeNodes();
}

void ChainCanvas::placeNodes()
{
    for (const auto& view : views_)
    {
        const auto& position = view->info().position;
        view->setTransform(juce::AffineTransform::translation(position.x, position.y - ChainNodeView::kHeight * 0.5f)
                               .scaled(scale_)
                               .translated(origin_));
    }
    repaint();
}

void ChainCanvas::zoom(float factor, juce::Point<float> around)
{
    const auto before = scale_;
    scale_ = juce::jlimit(kSmallestZoom, kLargestZoom, scale_ * factor);
    origin_ = around + (origin_ - around) * (scale_ / before);
    placeNodes();
}

void ChainCanvas::resized()
{
    auto area = getLocalBounds();
    input_.setBounds(area.removeFromLeft(ChainEndPins::kWidth));
    output_.setBounds(area.removeFromRight(ChainEndPins::kWidth));
    fit();
}

// ---------------------------------------------------------------- Pins and wires

PinBoard* ChainCanvas::boardOf(int id)
{
    if (id == PluginChain::kInput)
        return &input_;
    if (id == PluginChain::kOutput)
        return &output_;
    const auto view = std::find_if(views_.begin(), views_.end(), [id](const auto& other) { return other->nodeId() == id; });
    return view != views_.end() ? view->get() : nullptr;
}

PinBoard* ChainCanvas::boardAt(juce::Point<int> position)
{
    for (auto* component = getComponentAt(position); component != nullptr && component != this; component = component->getParentComponent())
        if (auto* board = dynamic_cast<PinBoard*>(component))
            return board;
    return nullptr;
}

juce::Point<float> ChainCanvas::pinPosition(PinBoard& board, const PinBoard::Spot& spot) const
{
    return getLocalPoint(&board, spot.centre);
}

juce::Path ChainCanvas::pathOf(const ChainWire& wire)
{
    auto* from = boardOf(wire.from.node);
    auto* to = boardOf(wire.to.node);
    if (from == nullptr || to == nullptr)
        return {};
    const auto start = from->spotFor(wire.from.channel, true);
    const auto end = to->spotFor(wire.to.channel, false);
    return start.has_value() && end.has_value() ? wirePath(pinPosition(*from, *start), pinPosition(*to, *end)) : juce::Path();
}

std::optional<ChainWire> ChainCanvas::wireAt(juce::Point<float> position)
{
    std::optional<ChainWire> nearest;
    auto distance = 8.0f;
    for (const auto& wire : chain_.wires())
    {
        juce::Point<float> onWire;
        pathOf(wire).getNearestPoint(position, onWire);
        if (const auto away = onWire.getDistanceFrom(position); away < distance)
        {
            distance = away;
            nearest = wire;
        }
    }
    return nearest;
}

// The wire that dropping the loose one on a pin of target would make.
ChainWire ChainCanvas::looseWireTo(const PinBoard& target, int channel) const
{
    const ChainPin here { loose_->board->nodeId(), loose_->spot.channel };
    const ChainPin there { target.nodeId(), channel };
    return loose_->spot.output ? ChainWire { here, there } : ChainWire { there, here };
}

void ChainCanvas::aimLooseWire(juce::Point<float> position)
{
    if (loose_->target != nullptr)
        loose_->target->highlight(std::nullopt);
    loose_->end = position;
    loose_->target = nullptr;
    loose_->targetSpot.reset();

    auto* board = boardAt(position.toInt());
    if (board != nullptr && board != loose_->board)
    {
        if (const auto spot = board->spotAt(board->getLocalPoint(this, position));
            spot.has_value() && spot->output != loose_->spot.output && chain_.canConnect(looseWireTo(*board, spot->channel)))
        {
            loose_->target = board;
            loose_->targetSpot = spot;
            loose_->end = pinPosition(*board, *spot);
            board->highlight(spot);
        }
        else if (!spot.has_value())
        {
            const auto fits = [&](int channel)
            {
                auto wire = looseWireTo(*board, channel);
                wire.from.channel = wire.to.channel = channel;
                return chain_.canConnect(wire);
            };
            if (loose_->spot.channel == kMidiChannel ? fits(kMidiChannel) : fits(0) || fits(1))
                loose_->target = board;
        }
    }
    setMouseCursor(loose_->target != nullptr ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::CrosshairCursor);
    repaint();
}

void ChainCanvas::dropLooseWire()
{
    const auto loose = *loose_;
    loose.board->highlight(std::nullopt);
    if (loose.target != nullptr)
    {
        loose.target->highlight(std::nullopt);
        const auto wire = looseWireTo(*loose.target, loose.targetSpot.has_value() ? loose.targetSpot->channel : loose.spot.channel);
        loose_.reset();
        if (loose.targetSpot.has_value())
            chain_.connect(wire);
        else
            chain_.connect(wire.from.node, wire.to.node, wire.isMidi());
    }
    loose_.reset();
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
}

// ---------------------------------------------------------------- Selection

void ChainCanvas::clearSelection()
{
    if (auto* view = dynamic_cast<ChainNodeView*>(boardOf(selectedNode_)))
        view->setSelected(false);
    selectedNode_ = 0;
    selectedWire_.reset();
    repaint();
}

void ChainCanvas::selectNode(int id)
{
    clearSelection();
    if (auto* view = dynamic_cast<ChainNodeView*>(boardOf(id)))
    {
        selectedNode_ = id;
        view->setSelected(true);
        view->toFront(false);
        input_.toFront(false);
        output_.toFront(false);
    }
}

void ChainCanvas::selectWire(const ChainWire& wire)
{
    clearSelection();
    selectedWire_ = wire;
}

void ChainCanvas::removeSelection()
{
    if (selectedWire_.has_value())
        chain_.disconnect(ChainWire(*selectedWire_));
    else if (selectedNode_ != 0)
        chain_.remove(selectedNode_);
}

// ---------------------------------------------------------------- Mouse and keys

void ChainCanvas::mouseMove(const juce::MouseEvent& event)
{
    auto* board = dynamic_cast<PinBoard*>(event.eventComponent);
    for (auto* other : { static_cast<PinBoard*>(&input_), static_cast<PinBoard*>(&output_) })
        if (other != board)
            other->highlight(std::nullopt);
    if (board != nullptr)
        board->highlight(board->spotAt(event.position));

    const auto wire = board == nullptr ? wireAt(event.position) : std::nullopt;
    if (wire != hoveredWire_)
    {
        hoveredWire_ = wire;
        repaint();
    }
    setTooltip(wire.has_value() ? "Click and press Delete to remove this wire" : juce::String());
}

void ChainCanvas::mouseExit(const juce::MouseEvent& event)
{
    if (auto* board = dynamic_cast<PinBoard*>(event.eventComponent); board != nullptr && !loose_.has_value())
        board->highlight(std::nullopt);
    if (std::exchange(hoveredWire_, std::nullopt).has_value())
        repaint();
}

void ChainCanvas::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    const auto position = event.getEventRelativeTo(this).position;
    auto* board = dynamic_cast<PinBoard*>(event.eventComponent);
    drag_ = Drag::none;

    if (board != nullptr)
    {
        const auto spot = board->spotAt(event.position);
        if (event.mods.isPopupMenu())
        {
            if (spot.has_value())
                showPinMenu(*board, *spot);
            else if (dynamic_cast<ChainNodeView*>(board) != nullptr)
                showNodeMenu(board->nodeId());
            return;
        }
        if (spot.has_value())
        {
            drag_ = Drag::wire;
            loose_ = LooseWire { board, *spot, position, nullptr, std::nullopt };
            board->highlight(spot);
            return;
        }
        if (auto* view = dynamic_cast<ChainNodeView*>(board))
        {
            selectNode(view->nodeId());
            drag_ = Drag::node;
            dragStart_ = view->info().position;
        }
        return;
    }

    const auto wire = wireAt(position);
    if (event.mods.isPopupMenu())
    {
        if (wire.has_value())
            showWireMenu(*wire, position.toInt());
        else
            showCanvasMenu(position.toInt());
        return;
    }
    if (wire.has_value())
        return selectWire(*wire);
    clearSelection();
    drag_ = Drag::view;
    dragStart_ = origin_;
}

void ChainCanvas::mouseDrag(const juce::MouseEvent& event)
{
    const auto here = event.getEventRelativeTo(this);
    if (drag_ == Drag::view)
    {
        origin_ = dragStart_ + here.getOffsetFromDragStart().toFloat();
        placeNodes();
    }
    else if (drag_ == Drag::node && event.mouseWasDraggedSinceMouseDown())
    {
        chain_.move(selectedNode_, dragStart_ + here.getOffsetFromDragStart().toFloat() / scale_);
    }
    else if (drag_ == Drag::wire && loose_.has_value())
    {
        aimLooseWire(here.position);
    }
}

void ChainCanvas::mouseUp(const juce::MouseEvent& event)
{
    if (drag_ == Drag::wire && loose_.has_value())
    {
        aimLooseWire(event.getEventRelativeTo(this).position);
        dropLooseWire();
    }
    drag_ = Drag::none;
}

void ChainCanvas::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (auto* view = dynamic_cast<ChainNodeView*>(event.eventComponent))
    {
        if (!view->info().missing)
            onOpenEditor(view->nodeId(), false);
    }
    else if (event.eventComponent == this && !wireAt(event.position).has_value())
    {
        fit();
    }
}

void ChainCanvas::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto here = event.getEventRelativeTo(this).position;
    if (event.mods.isCommandDown())
        return zoom(std::exp(wheel.deltaY * 0.8f), here);
    origin_ += juce::Point<float>(event.mods.isShiftDown() ? wheel.deltaY : wheel.deltaX, event.mods.isShiftDown() ? 0.0f : wheel.deltaY) * 160.0f;
    placeNodes();
}

void ChainCanvas::mouseMagnify(const juce::MouseEvent& event, float factor)
{
    zoom(factor, event.getEventRelativeTo(this).position);
}

bool ChainCanvas::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && (selectedNode_ != 0 || selectedWire_.has_value()))
    {
        clearSelection();
        return true;
    }
    if (selectedNode_ == 0 && !selectedWire_.has_value())
        return false;
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        removeSelection();
        return true;
    }
    if (key == juce::KeyPress::returnKey && chain_.plugin(selectedNode_) != nullptr)
    {
        onOpenEditor(selectedNode_, false);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- Menus

void ChainCanvas::showMenu(juce::PopupMenu& menu, juce::Component& target)
{
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target).withMousePosition().withDeletionCheck(*this));
}

void ChainCanvas::showNodeMenu(int id)
{
    auto* view = dynamic_cast<ChainNodeView*>(boardOf(id));
    if (view == nullptr)
        return;
    selectNode(id);
    const auto info = view->info();
    juce::PopupMenu menu;
    menu.addSectionHeader(info.missing ? info.name + ": " + info.problem : info.name);
    if (!info.missing)
    {
        menu.addItem("Open controls", [this, id] { onOpenEditor(id, false); });
        menu.addItem("Open as plain sliders", [this, id] { onOpenEditor(id, true); });
        menu.addSeparator();
        menu.addItem("Bypass", true, info.bypassed, [this, id, on = !info.bypassed] { chain_.setBypassed(id, on); });
    }
    const auto wires = chain_.wires();
    const auto touches = [id](const auto& wire) { return wire.from.node == id || wire.to.node == id; };
    menu.addItem("Disconnect", std::any_of(wires.begin(), wires.end(), touches), false, [this, wires, touches]
    {
        for (const auto& wire : wires)
            if (touches(wire))
                chain_.disconnect(wire);
    });
    menu.addItem("Remove", [this, id] { chain_.remove(id); });
    showMenu(menu, *view);
}

void ChainCanvas::showWireMenu(const ChainWire& wire, juce::Point<int> position)
{
    selectWire(wire);
    juce::PopupMenu menu;
    menu.addItem("Insert a plugin here...", [this, wire, position] { onAddPlugin(juce::Rectangle<int>(position, position).expanded(4), wire); });
    menu.addItem("Remove wire", [this, wire] { chain_.disconnect(wire); });
    showMenu(menu, *this);
}

void ChainCanvas::showPinMenu(PinBoard& board, const PinBoard::Spot& spot)
{
    std::vector<ChainWire> attached;
    const ChainPin pin { board.nodeId(), spot.channel };
    for (const auto& wire : chain_.wires())
        if ((spot.output ? wire.from : wire.to) == pin)
            attached.push_back(wire);
    juce::PopupMenu menu;
    menu.addItem(attached.size() > 1 ? "Remove these wires" : "Remove wire", !attached.empty(), false, [this, attached]
    {
        for (const auto& wire : attached)
            chain_.disconnect(wire);
    });
    showMenu(menu, board);
}

void ChainCanvas::showCanvasMenu(juce::Point<int> position)
{
    juce::PopupMenu menu;
    menu.addItem("Add a plugin...", [this, position] { onAddPlugin(juce::Rectangle<int>(position, position).expanded(4), std::nullopt); });
    menu.addSeparator();
    menu.addItem("Tidy up", !views_.empty(), false, [this]
    {
        chain_.arrange();
        fit();
    });
    menu.addItem("Show everything", !views_.empty(), false, [this] { fit(); });
    menu.addSeparator();
    menu.addItem("Remove all plugins", !views_.empty(), false, [this] { chain_.clear(); });
    showMenu(menu, *this);
}

// ---------------------------------------------------------------- Painting

void ChainCanvas::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.background);

    const auto spacing = 24.0f * scale_;
    g.setColour(palette.line.withMultipliedAlpha(0.8f));
    for (auto x = std::fmod(origin_.x, spacing); x < static_cast<float>(getWidth()); x += spacing)
        for (auto y = std::fmod(origin_.y, spacing); y < static_cast<float>(getHeight()); y += spacing)
            g.fillRect(x, y, 1.0f, 1.0f);

    const auto draw = [&](const ChainWire& wire)
    {
        const auto selected = selectedWire_ == wire;
        const auto path = pathOf(wire);
        const auto colour = signalColour(*this, wire.isMidi());
        g.setColour(palette.background);
        g.strokePath(path, juce::PathStrokeType(selected ? 7.0f : 5.0f));
        g.setColour(selected ? palette.text : hoveredWire_ == wire ? colour.interpolatedWith(palette.text, 0.35f) : colour.withMultipliedAlpha(0.9f));
        g.strokePath(path, juce::PathStrokeType(selected ? 3.0f : 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    for (const auto& wire : chain_.wires())
        if (selectedWire_ != wire)
            draw(wire);
    if (selectedWire_.has_value())
        draw(*selectedWire_);

    if (views_.empty())
    {
        const auto text = juce::Rectangle<float>(280.0f, 34.0f).withCentre(getLocalBounds().toFloat().getCentre());
        g.setColour(palette.background);
        g.fillRoundedRectangle(text, 6.0f);
        g.setColour(palette.muted);
        g.setFont(Theme::uiFont(13.0f));
        g.drawText("No plugins yet, the sound passes straight through", text, juce::Justification::centred, false);
    }
}

void ChainCanvas::paintOverChildren(juce::Graphics& g)
{
    if (!loose_.has_value())
        return;
    const auto start = pinPosition(*loose_->board, loose_->spot);
    const auto path = loose_->spot.output ? wirePath(start, loose_->end) : wirePath(loose_->end, start);
    g.setColour(signalColour(*this, loose_->spot.channel == kMidiChannel));
    g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (loose_->target != nullptr && !loose_->targetSpot.has_value())
    {
        g.setColour(Theme::of(*this).accent);
        g.drawRoundedRectangle(getLocalArea(loose_->target, loose_->target->getLocalBounds()).toFloat().reduced(2.0f), 8.0f, 2.0f);
    }
}

} // namespace toanjam
