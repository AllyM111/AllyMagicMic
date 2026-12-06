#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "App/MainComponent.h"
#include "UI/AmmLookAndFeel.h"

using namespace amm;

struct UiSmokeTests : public juce::UnitTest
{
    UiSmokeTests() : juce::UnitTest ("UI smoke", "AllyMagicMic") {}

    // A page that rendered nothing (or one flat colour) is a bug.
    int distinctColours (const juce::Image& img, juce::Rectangle<int> region)
    {
        std::set<juce::uint32> seen;
        region = region.getIntersection (img.getBounds());
        for (int y = region.getY(); y < region.getBottom(); y += 3)
            for (int x = region.getX(); x < region.getRight(); x += 3)
                seen.insert (img.getPixelAt (x, y).getARGB());
        return (int) seen.size();
    }

    // Shows a page, lets the fade-in finish, and returns a snapshot of the whole window.
    juce::Image renderPage (MainComponent& main, Page p)
    {
        main.showPage (p);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (320);
        return main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
    }

    // The area right of the sidebar and below the top bar, where the studio itself is drawn.
    static juce::Rectangle<int> contentRegion (const MainComponent& main)
    {
        const int sidebarW = main.isSidebarCollapsed() ? SidebarComponent::collapsedWidth : SidebarComponent::expandedWidth;
        return main.getLocalBounds().withTrimmedLeft (sidebarW).withTrimmedTop (TopBarComponent::height);
    }

    void save (const juce::Image& img, const juce::String& fileName)
    {
        const auto dir = juce::SystemStats::getEnvironmentVariable ("AMM_SNAPSHOT_DIR", {});
        if (dir.isEmpty())
            return;
        juce::File d (dir);
        d.createDirectory();
        auto out = d.getChildFile (fileName + ".png").createOutputStream();
        if (out != nullptr)
        {
            out->setPosition (0);
            out->truncate();
            juce::PNGImageFormat().writeImageToStream (img, *out);
        }
    }

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);

        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-ui-" + juce::Uuid().toString());
        AppSettings settings (dir);
        AudioDeviceService audio (false);   // headless: the "no microphone" state

        {
            MainComponent main (settings, audio);

            beginTest ("every page renders real content at desktop size");
            main.setSize (1280, 800);
            for (const auto& info : allPages())
            {
                const auto img = renderPage (main, info.page);
                expect (main.currentPage() == info.page);
                expect (distinctColours (img, contentRegion (main)) > 20, juce::String ("blank content area: ") + info.title);
                save (img, juce::String ("wide-") + info.id);
            }

            beginTest ("narrow window collapses the sidebar and still renders");
            main.setSize (820, 600);
            expect (main.isSidebarCollapsed());
            for (const auto& info : allPages())
            {
                const auto img = renderPage (main, info.page);
                expect (distinctColours (img, contentRegion (main)) > 20, juce::String ("blank narrow content area: ") + info.title);
                save (img, juce::String ("narrow-") + info.id);
            }
            main.setSize (1280, 800);
            expect (! main.isSidebarCollapsed());

            beginTest ("Ctrl+1..8 navigate and the choice is persisted");
            for (int n = 1; n <= 8; ++n)
            {
                const auto key = juce::KeyPress ((int) ('0' + n), juce::ModifierKeys::commandModifier, (juce::juce_wchar) ('0' + n));
                expect (main.keyPressed (key));
                expect (main.currentPage() == allPages()[(size_t) (n - 1)].page);
                expect (settings.lastPage() == main.currentPage());
            }
            expect (! main.keyPressed (juce::KeyPress ('9', juce::ModifierKeys::commandModifier, '9')));
            expect (! main.keyPressed (juce::KeyPress ('x')));

            beginTest ("animations settle without crashing");
            main.showPage (Page::Dashboard);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            expect (main.currentPage() == Page::Dashboard);
        }

        beginTest ("the last page is restored on the next launch");
        {
            { AppSettings s (dir); s.setLastPage (Page::AudioEditor); }
            AppSettings s (dir);
            MainComponent main (s, audio);
            expect (main.currentPage() == Page::AudioEditor);
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        dir.deleteRecursively();
    }
};
static UiSmokeTests uiSmokeTests;
