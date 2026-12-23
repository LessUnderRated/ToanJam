#include <JuceHeader.h>

#include "app/Theme.h"
#include "fx/FxPanel.h"
#include "fx/FxPresetBrowser.h"

namespace toanjam
{

namespace
{
// Draws the panel off screen. Set TOANJAM_SNAPSHOT_DIR to keep the pictures.
class FxPanelTests final : public juce::UnitTest
{
public:
    FxPanelTests() : juce::UnitTest("Effects panel", "fx") {}

    void runTest() override
    {
        const auto folder = juce::File::createTempFile({});
        folder.createDirectory();
        SongDocument document;
        TransportEngine transport(TransportEngine::Output::manual);
        FxSession session(folder);
        PresetSwitcher switcher(session);

        FxPanel panel(session, switcher, document, transport);
        testLayout(panel);

        beginTest("pictures");
        session.load("Singing Lead");
        shoot(panel, "fx-amp", { { 860, 120 }, { 1240, 120 }, { 1240, 180 }, { 860, 180 }, { 1240, 280 }, { 1240, 390 }, { 1900, 390 } });
        for (int i = 0; i < kFxModuleCount; ++i)
        {
            const auto module = static_cast<FxModule>(i);
            panel.select(module);
            shoot(panel, juce::String("fx-") + infoFor(module).key, { { 1240, 180 }, { 860, 120 }, { 1240, 390 } });
        }
        session.set(FxParam::compRatio, 9.0f);
        session.setOn(FxModule::compressor, true);
        session.setBypassed(true);
        shoot(panel, "fx-bypassed", { { 1240, 180 } });
        session.setBypassed(false);
        session.move(FxModule::delay, 1);
        playLoudly(*session.chain());
        shoot(panel, "fx-clipping", { { 1240, 180 }, { 860, 120 } });

        FxPresetBrowser browser(session);
        shoot(browser, "fx-browser", { { 360, 420 } });
        browser.setSearch("bass");
        shoot(browser, "fx-browser-search", { { 360, 420 } });
        browser.setSearch("nothing like it");
        shoot(browser, "fx-browser-empty", { { 360, 420 } });
        folder.deleteRecursively();
    }

private:
    static void playLoudly(FxChain& chain)
    {
        juce::AudioBuffer<float> buffer(2, 4800);
        juce::MidiBuffer midi;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            for (int side = 0; side < 2; ++side)
                buffer.setSample(side, i, juce::jlimit(-1.0f, 1.0f, 1.5f * std::sin(0.03f * static_cast<float>(i))));
        chain.processBlock(buffer, midi);
    }

    // Nothing may be cut off, covered or squeezed at any size of the dock.
    void testLayout(FxPanel& panel)
    {
        beginTest("every control fits at every size");
        Theme theme;
        panel.setLookAndFeel(&theme);
        for (const auto width : { 860, 1000, 1240, 1900 })
            for (const auto height : { 120, 150, 180, 210, 260, 330, 390 })
            {
                panel.setSize(width, height);
                for (int module = 0; module < kFxModuleCount; ++module)
                {
                    panel.select(static_cast<FxModule>(module));
                    checkChildren(panel, juce::String(width) + "x" + juce::String(height) + " " + infoFor(static_cast<FxModule>(module)).name);
                }
            }
        panel.setLookAndFeel(nullptr);
    }

    void checkChildren(const juce::Component& parent, const juce::String& where)
    {
        std::vector<const juce::Component*> shown;
        for (const auto* child : parent.getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                shown.push_back(child);
        for (const auto* child : shown)
        {
            expect(parent.getLocalBounds().contains(child->getBounds()), where + ": out of its parent");
            for (const auto* other : shown)
                expect(other == child || !other->getBounds().intersects(child->getBounds()), where + ": two parts overlap");
            if (const auto* label = dynamic_cast<const juce::Label*>(child))
                expect(juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText()) <= static_cast<float>(label->getWidth()),
                       where + ": " + label->getText() + " does not fit");
            if (dynamic_cast<const juce::Slider*>(child) != nullptr)
                expect(child->getWidth() >= 30 && child->getHeight() >= 30, where + ": a dial too small to grab");
            if (dynamic_cast<const FxControl*>(child) != nullptr || dynamic_cast<const FxModuleEditor*>(child) != nullptr)
                checkChildren(*child, where);
        }
    }

    void shoot(juce::Component& component, const juce::String& picture, std::initializer_list<juce::Point<int>> sizes)
    {
        const auto folder = juce::SystemStats::getEnvironmentVariable("TOANJAM_SNAPSHOT_DIR", {});
        for (const auto dark : { true, false })
        {
            Theme theme(dark);
            component.setLookAndFeel(&theme);
            for (const auto size : sizes)
            {
                component.setSize(size.x, size.y);
                if (auto* panel = dynamic_cast<ModulePanel*>(&component))
                    panel->update(0.0, false);
                const auto image = component.createComponentSnapshot(component.getLocalBounds(), false, 1.0f);
                expect(image.isValid());
                if (folder.isEmpty())
                    continue;
                const auto file = juce::File(folder).getChildFile(picture + "-" + juce::String(size.x) + "x" + juce::String(size.y) + (dark ? "" : "-light") + ".png");
                file.deleteFile();
                juce::FileOutputStream stream(file);
                juce::PNGImageFormat().writeImageToStream(image, stream);
            }
            component.setLookAndFeel(nullptr);
        }
    }
};

FxPanelTests fxPanelTests;
} // namespace
} // namespace toanjam
