#include "plugins/PluginManager.h"

#include <algorithm>

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kRowHeight = 28;
constexpr int kFolderRowHeight = 24;

// Keeps a control clear of the edges of its cell.
class ManagerCell final : public juce::Component
{
public:
    ManagerCell(std::unique_ptr<juce::Button> button, int width) : button_(std::move(button)), width_(width)
    {
        setInterceptsMouseClicks(false, true);
        addAndMakeVisible(*button_);
    }
    void resized() override { button_->setBounds(4, 4, width_, getHeight() - 8); }

private:
    const std::unique_ptr<juce::Button> button_;
    const int width_;
};
} // namespace

// The searched folders: the usual ones, and those of the user with a way to take them out.
class PluginManager::FolderList final : public juce::Component,
                                        private juce::ListBoxModel
{
public:
    explicit FolderList(PluginLibrary& library) : library_(library)
    {
        list_.setModel(this);
        list_.setRowHeight(kFolderRowHeight);
        list_.setTitle("Folders that are searched");
        addAndMakeVisible(list_);
    }
    ~FolderList() override { list_.setModel(nullptr); }

    void refresh()
    {
        standard_ = library_.standardFolders();
        list_.updateContent();
        list_.repaint();
    }
    void resized() override { list_.setBounds(getLocalBounds()); }

private:
    int getNumRows() override { return standard_.size() + library_.userFolders().size(); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool) override
    {
        const auto& palette = Theme::of(*this);
        const auto own = row >= standard_.size();
        const auto path = own ? library_.userFolders()[row - standard_.size()] : standard_[row];
        auto area = juce::Rectangle<int>(width, height).reduced(10, 0);
        g.setFont(Theme::uiFont(12.5f));
        g.setColour(palette.muted);
        const auto note = own ? area.removeFromRight(24) : area.removeFromRight(74);
        if (!own)
            g.drawText("Standard", note, juce::Justification::centredRight, false);
        g.setColour(own ? palette.text : palette.muted);
        g.drawText(path, area, juce::Justification::centredLeft, true);
    }

    juce::Component* refreshComponentForRow(int row, bool, juce::Component* existing) override
    {
        const std::unique_ptr<juce::Component> old(existing);
        if (row < standard_.size() || row >= getNumRows())
            return nullptr;
        return new RemoveCell([&library = library_, index = row - standard_.size()]
        {
            auto folders = library.userFolders();
            folders.remove(index);
            library.setUserFolders(folders);
        });
    }

    // A cross at the end of the row; the rest of it lets clicks through.
    class RemoveCell final : public juce::Component
    {
    public:
        explicit RemoveCell(std::function<void()> remove) : remove_(std::move(remove))
        {
            setInterceptsMouseClicks(false, true);
            addAndMakeVisible(button_);
            button_.setTooltip("Stop searching this folder");
            button_.setTitle("Remove folder");
            // Removing the folder deletes this cell, so leave its code first.
            button_.onClick = [this] { juce::MessageManager::callAsync(remove_); };
        }
        void resized() override { button_.setBounds(getLocalBounds().removeFromRight(28).withSizeKeepingCentre(18, 18)); }

    private:
        const std::function<void()> remove_;
        struct Cross final : juce::Button
        {
            Cross() : juce::Button("Remove folder") {}
            void paintButton(juce::Graphics& g, bool highlighted, bool) override
            {
                const auto& palette = Theme::of(*this);
                const auto area = getLocalBounds().toFloat();
                if (highlighted)
                {
                    g.setColour(palette.hover);
                    g.fillRoundedRectangle(area, 4.0f);
                }
                const auto cross = area.withSizeKeepingCentre(8.0f, 8.0f);
                g.setColour(highlighted ? palette.text : palette.muted);
                g.drawLine({ cross.getTopLeft(), cross.getBottomRight() }, 1.5f);
                g.drawLine({ cross.getTopRight(), cross.getBottomLeft() }, 1.5f);
            }
        };
        Cross button_;
    };

    PluginLibrary& library_;
    juce::StringArray standard_;
    juce::ListBox list_;
};

PluginManager::PluginManager(PluginLibrary& library) : library_(library), folders_(std::make_unique<FolderList>(library))
{
    search_.setTextToShowWhenEmpty("Search plugins", juce::Colours::grey);
    search_.setTitle("Search plugins");
    search_.setFont(Theme::uiFont(13.5f));
    search_.setJustification(juce::Justification::centredLeft);
    search_.setIndents(10, 0);
    search_.onTextChange = [this] { refresh(); };
    scan_.setTooltip("Look for new and changed plugins");
    scan_.onClick = [this] { library_.startScan(); };
    rescan_.setTooltip("Examine every plugin again, also those that failed");
    rescan_.onClick = [this] { library_.startScan(true); };
    skip_.setTooltip("Give up on this plugin and go on");
    skip_.onClick = [this] { library_.skipFile(); };
    cancel_.onClick = [this] { library_.cancelScan(); };
    removeMissing_.setTooltip("Take plugins whose files are gone off the list");
    removeMissing_.onClick = [this] { library_.removeMissing(); };
    addFolder_.onClick = [this] { addFolder(); };

    auto& header = table_.getHeader();
    header.addColumn("On", onColumn, 56, 56, 56, juce::TableHeaderComponent::defaultFlags & ~juce::TableHeaderComponent::draggable);
    header.addColumn("Name", nameColumn, 170, 80);
    header.addColumn("Maker", makerColumn, 110, 60);
    header.addColumn("Kind", kindColumn, 82, 60);
    header.addColumn("Status", statusColumn, 104, 60);
    header.setSortColumnId(nameColumn, true);
    header.setStretchToFitActive(true);
    header.setPopupMenuActive(false);
    table_.setModel(this);
    table_.setTitle("Plugins");
    table_.setHeaderHeight(26);
    table_.setRowHeight(kRowHeight);

    nothing_.setFont(Theme::uiFont(13.0f));
    nothing_.setJustificationType(juce::Justification::centred);
    nothing_.setInterceptsMouseClicks(false, false);
    nothing_.setAlpha(0.65f);
    status_.setFont(Theme::uiFont(12.5f));
    status_.setBorderSize({});
    status_.setMinimumHorizontalScale(1.0f);
    for (auto* child : std::initializer_list<juce::Component*> { &search_, &scan_, &rescan_, &table_, &status_, folders_.get(), &addFolder_ })
        addAndMakeVisible(child);
    for (auto* child : std::initializer_list<juce::Component*> { &nothing_, &skip_, &cancel_, &removeMissing_ })
        addChildComponent(child);

    library_.addListener(this);
    libraryChanged();
    setSize(560, 480);
}

PluginManager::~PluginManager()
{
    library_.removeListener(this);
    table_.setModel(nullptr);
}

// ---------------------------------------------------------------- Rows

void PluginManager::search(const juce::String& text)
{
    search_.setText(text, juce::dontSendNotification);
    refresh();
}

void PluginManager::libraryChanged()
{
    const auto scanning = library_.isScanning();
    scanning ? startTimerHz(10) : stopTimer();
    scan_.setEnabled(!scanning);
    rescan_.setEnabled(!scanning);
    skip_.setVisible(scanning);
    cancel_.setVisible(scanning);
    folders_->refresh();
    refresh();
    showProgress();
    resized();
}

void PluginManager::refresh()
{
    const auto words = juce::StringArray::fromTokens(search_.getText().trim(), " ", "");
    rows_.clear();
    const auto addIfWanted = [&](Row row)
    {
        const auto all = row.name + " " + row.plugin.manufacturerName + " " + row.kind + " " + row.status;
        if (std::all_of(words.begin(), words.end(), [&](const auto& word) { return all.containsIgnoreCase(word); }))
            rows_.push_back(std::move(row));
    };
    for (const auto& known : library_.plugins())
    {
        Row row;
        row.plugin = known.description;
        row.file = known.description.fileOrIdentifier;
        row.name = known.description.name;
        row.kind = known.description.isInstrument ? "Instrument" : "Effect";
        row.status = known.missing ? "Missing" : juce::String();
        row.enabled = known.enabled;
        addIfWanted(std::move(row));
    }
    for (const auto& entry : library_.blocked())
    {
        Row row;
        row.file = entry.file;
        row.name = juce::File::createFileWithoutCheckingPath(entry.file).getFileNameWithoutExtension();
        row.status = entry.reason;
        row.blocked = true;
        addIfWanted(std::move(row));
    }
    sortRows();
    const auto& known = library_.plugins();
    nothing_.setVisible(rows_.empty());
    nothing_.setText(!words.isEmpty() ? "No plugin matches"
                     : library_.isScanning() ? "Plugins appear here as they are found"
                                             : "Scan to find the VST3 plugins on this computer",
                     juce::dontSendNotification);
    removeMissing_.setVisible(!library_.isScanning()
                              && std::any_of(known.begin(), known.end(), [](const auto& plugin) { return plugin.missing; }));
}

void PluginManager::sortRows()
{
    const auto key = [this](const Row& row)
    {
        switch (sortColumn_)
        {
            case onColumn:     return juce::String(row.blocked ? "2" : row.enabled ? "0" : "1");
            case makerColumn:  return row.plugin.manufacturerName;
            case kindColumn:   return row.kind;
            case statusColumn: return row.status;
            default:           return juce::String();
        }
    };
    std::stable_sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) { return a.name.compareNatural(b.name) < 0; });
    std::stable_sort(rows_.begin(), rows_.end(), [&](const Row& a, const Row& b) { return key(a).compareNatural(key(b)) < 0; });
    if (!sortForwards_)
        std::reverse(rows_.begin(), rows_.end());
    table_.updateContent();
    table_.repaint();
}

void PluginManager::sortOrderChanged(int column, bool forwards)
{
    sortColumn_ = column;
    sortForwards_ = forwards;
    sortRows();
}

void PluginManager::paintRowBackground(juce::Graphics& g, int row, int width, int height, bool selected)
{
    const auto& palette = Theme::of(*this);
    if (selected)
        g.fillAll(palette.raised);
    if (row + 1 < getNumRows())
    {
        g.setColour(palette.line.withMultipliedAlpha(0.6f));
        g.fillRect(0, height - 1, width, 1);
    }
}

void PluginManager::paintCell(juce::Graphics& g, int row, int column, int width, int height, bool)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()) || column == onColumn)
        return;
    const auto& palette = Theme::of(*this);
    const auto& entry = rows_[static_cast<std::size_t>(row)];
    const auto quiet = entry.blocked || !entry.enabled || entry.status.isNotEmpty();
    const auto text = column == nameColumn ? entry.name : column == makerColumn ? entry.plugin.manufacturerName
                      : column == kindColumn ? entry.kind : entry.status;
    g.setColour(column == statusColumn ? palette.record : column == nameColumn && !quiet ? palette.text : palette.muted);
    g.setFont(Theme::uiFont(13.0f));
    g.drawText(text, 6, 0, width - 10, height, juce::Justification::centredLeft, true);
}

juce::Component* PluginManager::refreshComponentForCell(int row, int column, bool, juce::Component* existing)
{
    const std::unique_ptr<juce::Component> old(existing);
    if (column != onColumn || !juce::isPositiveAndBelow(row, getNumRows()))
        return nullptr;
    const auto& entry = rows_[static_cast<std::size_t>(row)];
    if (entry.blocked)
    {
        auto retry = std::make_unique<juce::TextButton>("Retry");
        retry->setTooltip("Examine " + entry.name + " again");
        // The list changes under this button, so leave its code first.
        retry->onClick = [&library = library_, file = entry.file]
        {
            juce::MessageManager::callAsync([&library, file]
            {
                library.unblock(file);
                library.startScan();
            });
        };
        return new ManagerCell(std::move(retry), 44);
    }
    auto toggle = std::make_unique<juce::ToggleButton>();
    toggle->setToggleState(entry.enabled, juce::dontSendNotification);
    toggle->setTitle("Offer " + entry.name);
    toggle->setTooltip("Offer this plugin when adding one");
    toggle->onClick = [&library = library_, button = toggle.get(), plugin = entry.plugin]
    {
        juce::MessageManager::callAsync([&library, plugin, on = button->getToggleState()] { library.setEnabled(plugin, on); });
    };
    return new ManagerCell(std::move(toggle), 30);
}

juce::String PluginManager::getCellTooltip(int row, int)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto& entry = rows_[static_cast<std::size_t>(row)];
    return entry.status.isEmpty() ? entry.file : entry.status + "\n" + entry.file;
}

// ---------------------------------------------------------------- Scanning and folders

juce::String PluginManager::summary() const
{
    const auto& plugins = library_.plugins();
    if (plugins.empty() && library_.blocked().empty())
        return "No plugins yet";
    auto text = juce::String(plugins.size()) + (plugins.size() == 1 ? " plugin" : " plugins");
    const auto missing = std::count_if(plugins.begin(), plugins.end(), [](const auto& plugin) { return plugin.missing; });
    if (missing > 0)
        text << ", " << static_cast<int>(missing) << " missing";
    if (!library_.blocked().empty())
        text << ", " << static_cast<int>(library_.blocked().size()) << " left out";
    return text;
}

void PluginManager::showProgress()
{
    if (!library_.isScanning())
    {
        progress_ = 0.0;
        status_.setText(summary(), juce::dontSendNotification);
        return repaint(progressBar_);
    }
    const auto progress = library_.progress();
    progress_ = progress.total > 0 ? static_cast<double>(progress.done) / progress.total : 0.0;
    status_.setText(progress.total == 0 ? juce::String("Looking through the folders")
                                        : juce::String(progress.done + 1) + " of " + juce::String(progress.total) + ": "
                                              + juce::File::createFileWithoutCheckingPath(progress.file).getFileName(),
                    juce::dontSendNotification);
    repaint(progressBar_);
}

void PluginManager::addFolder()
{
    chooser_ = std::make_unique<juce::FileChooser>("Add a folder with VST3 plugins");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this](const juce::FileChooser& chooser)
    {
        if (const auto folder = chooser.getResult(); folder.isDirectory())
        {
            auto folders = library_.userFolders();
            folders.add(folder.getFullPathName());
            library_.setUserFolders(folders);
            library_.startScan();
        }
    });
}

// ---------------------------------------------------------------- Looks

void PluginManager::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    if (library_.isScanning())
    {
        const auto track = progressBar_.toFloat();
        g.setColour(palette.line);
        g.fillRoundedRectangle(track, 1.5f);
        g.setColour(palette.accent);
        g.fillRoundedRectangle(track.withWidth(juce::jmax(3.0f, track.getWidth() * static_cast<float>(progress_))), 1.5f);
    }
    g.setColour(palette.text);
    g.setFont(Theme::uiFont(13.0f, true));
    g.drawText("Folders", 0, folders_->getY() - 32, 200, 26, juce::Justification::centredLeft, false);
}

void PluginManager::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(28);
    rescan_.setBounds(top.removeFromRight(112));
    top.removeFromRight(6);
    scan_.setBounds(top.removeFromRight(72));
    top.removeFromRight(10);
    search_.setBounds(top);
    area.removeFromTop(8);

    const auto folderRows = juce::jlimit(2, 5, library_.standardFolders().size() + library_.userFolders().size());
    folders_->setBounds(area.removeFromBottom(folderRows * kFolderRowHeight + 2));
    addFolder_.setBounds(area.removeFromBottom(32).withTrimmedBottom(6).removeFromRight(96));

    auto line = area.removeFromBottom(34).withTrimmedBottom(6);
    if (library_.isScanning())
    {
        cancel_.setBounds(line.removeFromRight(70).withSizeKeepingCentre(70, 24));
        line.removeFromRight(6);
        skip_.setBounds(line.removeFromRight(58).withSizeKeepingCentre(58, 24));
        line.removeFromRight(10);
        progressBar_ = line.removeFromBottom(3);
    }
    else if (removeMissing_.isVisible())
    {
        removeMissing_.setBounds(line.removeFromRight(120).withSizeKeepingCentre(120, 24));
        line.removeFromRight(10);
    }
    status_.setBounds(line);
    table_.setBounds(area);
    nothing_.setBounds(area.withTrimmedTop(table_.getHeaderHeight()));
}

} // namespace toanjam
