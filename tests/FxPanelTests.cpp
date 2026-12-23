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
        testHandling(panel, session);
        testBrowser(session);

        beginTest("pictures");
        session.load("Singing Lead");
        panel.select(FxModule::amp);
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

        session.set(FxParam::cabModel, static_cast<float>(CabModel::ownFile));
        panel.select(FxModule::cabinet);
        shoot(panel, "fx-own-file-none", { { 1240, 180 }, { 860, 120 } });
        session.restoreState(session.saveState().replace("\"Own file\"", "\"Own file\", \"file\": \"Left at home.wav\""));
        expect(session.chain()->isImpulseMissing());
        shoot(panel, "fx-own-file-missing", { { 1240, 180 }, { 860, 120 } });

        FxPresetBrowser browser(session);
        shoot(browser, "fx-browser", { { 360, 420 } });
        browser.setSearch("bass");
        shoot(browser, "fx-browser-search", { { 360, 420 } });
        browser.setSearch("nothing like it");
        shoot(browser, "fx-browser-empty", { { 360, 420 } });
        folder.deleteRecursively();
    }

private:
    static juce::Component* find(juce::Component& parent, const juce::String& title)
    {
        for (auto* child : parent.getChildren())
        {
            if (child->getTitle() == title)
                return child;
            if (auto* found = find(*child, title))
                return found;
        }
        return nullptr;
    }

    static juce::MouseEvent mouseAt(juce::Component& component, juce::Point<float> at, juce::Point<float> down, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 &component, &component, now, down, now, 1, dragged };
    }

    void testHandling(FxPanel& panel, FxSession& session)
    {
        beginTest("modules are chosen, switched and moved with the mouse");
        panel.setSize(1240, 180);
        session.load("Singing Lead");
        auto& strip = *find(panel, "Effects chain");
        auto& reverb = *find(strip, "Reverb");
        const auto click = [&](juce::Component& component)
        {
            component.mouseDown(mouseAt(component, { 20.0f, 10.0f }, { 20.0f, 10.0f }, false));
            component.mouseUp(mouseAt(component, { 20.0f, 10.0f }, { 20.0f, 10.0f }, false));
        };
        click(reverb);
        expect(find(panel, "Decay") != nullptr && find(panel, "Presence") == nullptr);
        expect(!session.isDirty(), "looking changes nothing");

        auto& power = dynamic_cast<juce::Button&>(*find(strip, "Reverb on"));
        power.setToggleState(false, juce::sendNotificationSync);
        power.onClick();
        expect(!session.settings().isOn(FxModule::reverb));
        session.setOn(FxModule::reverb, true);

        const auto& settings = session.settings();
        const auto before = settings.positionOf(FxModule::reverb);
        const auto dragBy = [&](juce::Component& component, float distance, bool release)
        {
            // The component moves with the mouse, so positions within it are taken from where it is now.
            const auto start = static_cast<float>(component.getX());
            component.mouseDown(mouseAt(component, { 20.0f, 10.0f }, { 20.0f, 10.0f }, false));
            for (const auto part : { 0.5f, 1.0f })
            {
                const auto x = 20.0f + start + distance * part - static_cast<float>(component.getX());
                const auto now = juce::Time::getCurrentTime();
                component.mouseDrag({ juce::Desktop::getInstance().getMainMouseSource(), { x, 10.0f }, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &component, &component, now, { 20.0f, 10.0f }, now, 1, true });
            }
            if (release)
                component.mouseUp(mouseAt(component, { 20.0f, 10.0f }, { 20.0f, 10.0f }, true));
        };
        dragBy(reverb, -470.0f, false);
        expectEquals(settings.positionOf(FxModule::reverb), before, "not before it is dropped");
        reverb.mouseUp(mouseAt(reverb, { 20.0f, 10.0f }, { 20.0f, 10.0f }, true));
        expectEquals(settings.positionOf(FxModule::reverb), before - 4);
        expectEquals(settings.positionOf(FxModule::cabinet), 5, "the others made room");
        dragBy(reverb, 5000.0f, true);
        expectEquals(settings.positionOf(FxModule::reverb), kFxModuleCount - 2, "the output stays last");
        dragBy(*find(strip, "Output"), -500.0f, true);
        expectEquals(settings.positionOf(FxModule::output), kFxModuleCount - 1);

        beginTest("and with the keyboard");
        session.revert();
        panel.select(FxModule::amp);
        expect(strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
        expect(find(panel, "Mic") != nullptr);
        expect(strip.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::commandModifier, 0)));
        expectEquals(settings.positionOf(FxModule::cabinet), 5);
        expect(strip.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        expect(!settings.isOn(FxModule::cabinet));
        expect(!strip.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)), "space stays with playback");
        expect(panel.keyPressed(juce::KeyPress(juce::KeyPress::pageDownKey)));
        expectEquals(session.presetName(), juce::String("Tight Palm"));
        expect(panel.keyPressed(juce::KeyPress(juce::KeyPress::pageUpKey)));
        session.revert();

        beginTest("dials and typed values reach the sound");
        panel.select(FxModule::delay);
        auto& feedback = dynamic_cast<juce::Slider&>(*find(panel, "Feedback"));
        feedback.setValue(61.0, juce::sendNotificationSync);
        expectEquals(session.chain()->settings()[FxParam::delayFeedback], 61.0f);
        expect(feedback.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
        expectGreaterThan(session.settings()[FxParam::delayFeedback], 61.0f);
        auto& sync = dynamic_cast<juce::ComboBox&>(*find(panel, "Sync"));
        expect(!find(panel, "Time")->isEnabled(), "the time does nothing while synced");
        sync.setSelectedItemIndex(0, juce::sendNotificationSync);
        expect(find(panel, "Time")->isEnabled());
        session.revert();

        beginTest("everything has a name for screen readers and a tooltip");
        for (int module = 0; module < kFxModuleCount; ++module)
        {
            panel.select(static_cast<FxModule>(module));
            checkNames(panel);
        }
    }

    void checkNames(juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            const auto isControl = dynamic_cast<juce::Button*>(child) != nullptr || dynamic_cast<juce::Slider*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr;
            if (isControl)
            {
                expect(child->getTitle().isNotEmpty() || dynamic_cast<juce::TextButton*>(child) != nullptr, "a control without a name");
                expect(dynamic_cast<juce::TooltipClient&>(*child).getTooltip().isNotEmpty(), child->getTitle() + " has no tooltip");
            }
            else
            {
                checkNames(*child);
            }
        }
    }

    void testBrowser(FxSession& session)
    {
        beginTest("the preset list finds by name, purpose and instrument");
        session.load("Singing Lead");
        FxPresetBrowser browser(session);
        const auto all = browser.numResults();
        expectEquals(all, static_cast<int>(session.library().entries().size()));
        browser.setSearch("BASS chorus");
        expectEquals(browser.numResults(), 1);
        expectEquals(session.presetName(), juce::String("Singing Lead"), "typing loads nothing");
        browser.setSearch("xyz");
        expectEquals(browser.numResults(), 0);
        browser.setSearch("");
        expectEquals(browser.numResults(), all);
    }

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
