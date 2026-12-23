#include "plugins/PluginWindows.h"

#include "app/FileAssociation.h"
#include "app/Theme.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace toanjam
{

namespace
{
std::unique_ptr<juce::AudioProcessorEditor> makeEditor(juce::AudioPluginInstance& plugin, bool plain)
{
    if (!plain && plugin.hasEditor())
        if (auto* own = plugin.createEditorAndMakeActive())
            return std::unique_ptr<juce::AudioProcessorEditor>(own);
    auto sliders = std::make_unique<juce::GenericAudioProcessorEditor>(plugin);
    sliders->setResizeLimits(300, 160, 1000, 1200);
    return sliders;
}

// Keeps to the sizes a plugin allows, not counting the frame around it. After JUCE's
// AudioPluginHost.
class EditorSizeLimits final : public juce::BorderedComponentBoundsConstrainer
{
public:
    explicit EditorSizeLimits(juce::DocumentWindow& window) : window_(window) {}

    juce::ComponentBoundsConstrainer* getWrappedConstrainer() const override
    {
        auto* editor = dynamic_cast<juce::AudioProcessorEditor*>(window_.getContentComponent());
        return editor != nullptr ? editor->getConstrainer() : nullptr;
    }

    juce::BorderSize<int> getAdditionalBorder() const override
    {
        juce::BorderSize<int> frame;
        if (auto* peer = window_.getPeer())
            if (const auto native = peer->getFrameSizeIfPresent())
                frame = *native;
        return frame.addedTo(window_.getContentComponentBorder());
    }

private:
    juce::DocumentWindow& window_;
};
} // namespace

class PluginWindows::Window final : public juce::DocumentWindow
{
public:
    Window(PluginWindows& windows, int id, juce::AudioPluginInstance& plugin, bool isPlain)
        : juce::DocumentWindow(plugin.getName(), Theme::of(windows.owner_).surface, closeButton), plain(isPlain), windows_(windows), id_(id)
    {
        setUsingNativeTitleBar(true);
        auto editor = makeEditor(plugin, isPlain);
        const auto mayResize = editor->isResizable();
        setContentOwned(editor.release(), true);
        setResizable(mayResize, false);
        setConstrainer(&limits_);
        if (windows.shortcuts_ != nullptr)
            addKeyListener(windows.shortcuts_);
        applyTitleBarTheme(*this, Theme::of(windows.owner_).background.getBrightness() < 0.5f);
    }

    ~Window() override { clearContentComponent(); }

    // Above the main window, but not above other programs.
    void attachTo(juce::Component& main)
    {
#if JUCE_WINDOWS
        if (const auto* peer = main.getPeer())
            SetWindowLongPtrW(static_cast<HWND>(getWindowHandle()), GWLP_HWNDPARENT,
                              reinterpret_cast<LONG_PTR>(peer->getNativeHandle()));
#else
        juce::ignoreUnused(main);
        setAlwaysOnTop(true);
#endif
    }

    void closeButtonPressed() override
    {
        // Not from within the window's own code.
        juce::MessageManager::callAsync([self = juce::Component::SafePointer<Window>(this)]
        {
            if (self != nullptr)
                self->windows_.close(self->id_);
        });
    }

    // Plugins scale themselves to the screen; a scale of the app's own would count twice.
    float getDesktopScaleFactor() const override { return 1.0f; }

    const bool plain;

private:
    PluginWindows& windows_;
    const int id_;
    EditorSizeLimits limits_ { *this };
};

PluginWindows::PluginWindows(PluginChain& chain, juce::Component& owner, juce::KeyListener* shortcuts)
    : chain_(chain), owner_(owner), shortcuts_(shortcuts)
{
    chain_.addListener(this);
}

PluginWindows::~PluginWindows()
{
    chain_.removeListener(this);
}

void PluginWindows::open(int id, bool plain)
{
    auto* plugin = chain_.plugin(id);
    if (plugin == nullptr)
        return;
    if (const auto found = windows_.find(id); found != windows_.end() && found->second->plain != plain)
        close(id);

    auto& window = windows_[id];
    if (window == nullptr)
    {
        window = std::make_unique<Window>(*this, id, *plugin, plain);
        window->attachTo(owner_);
        if (const auto place = places_.find(id); place != places_.end())
            window->setTopLeftPosition(place->second);
        else
            window->centreAroundComponent(owner_.getTopLevelComponent(), window->getWidth(), window->getHeight());
    }
    if (owner_.isShowing())
    {
        window->setVisible(true);
        window->toFront(true);
    }
}

void PluginWindows::close(int id)
{
    const auto found = windows_.find(id);
    if (found == windows_.end())
        return;
    places_[id] = found->second->getPosition();
    windows_.erase(found);
}

void PluginWindows::pluginAboutToGo(int id)
{
    windows_.erase(id);
    places_.erase(id);
}

} // namespace toanjam
