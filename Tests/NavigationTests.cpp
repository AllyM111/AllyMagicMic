#include <juce_core/juce_core.h>
#include <set>
#include "App/Navigation.h"

using namespace amm;

struct NavigationTests : public juce::UnitTest
{
    NavigationTests() : juce::UnitTest ("Navigation", "AllyMagicMic") {}

    void runTest() override
    {
        beginTest ("all eight pages exist in the required sidebar order");
        const char* expected[] { "Dashboard", "Text to Voice", "Voice Changer", "Live Microphone",
                                 "Audio Editor", "Voice Library", "My Projects", "Settings" };
        expectEquals ((int) allPages().size(), 8);
        for (size_t i = 0; i < 8; ++i)
            expectEquals (juce::String (allPages()[i].title), juce::String (expected[i]));

        beginTest ("ids are unique and round-trip");
        std::set<juce::String> ids;
        for (const auto& p : allPages())
        {
            expect (ids.insert (p.id).second, "duplicate id " + juce::String (p.id));
            const auto back = pageFromId (p.id);
            expect (back.has_value() && *back == p.page, "round trip " + juce::String (p.id));
            expect (infoFor (p.page).page == p.page);
        }

        beginTest ("unknown ids are rejected");
        expect (! pageFromId ("").has_value());
        expect (! pageFromId ("nonsense").has_value());
        expect (! pageFromId ("DASHBOARD").has_value());

        beginTest ("only completed milestones are reported as implemented");
        int implemented = 0;
        for (const auto& p : allPages())
            implemented += isImplemented (p.page) ? 1 : 0;
        expect (implemented == 8, "all eight pages are built: " + juce::String (implemented));
        expect (isImplemented (Page::Dashboard));
        expect (isImplemented (Page::TextToVoice) && isImplemented (Page::VoiceChanger) && isImplemented (Page::LiveMicrophone) && isImplemented (Page::AudioEditor));
        expect (isImplemented (Page::VoiceLibrary) && isImplemented (Page::Projects));
        expect (isImplemented (Page::Settings));

        beginTest ("every unfinished page describes what it will contain");
        for (const auto& p : allPages())
        {
            expect (p.milestone >= 1 && p.milestone <= 8);
            expect (juce::String (p.tagline).isNotEmpty());
            expect (! p.planned.empty(), "planned list for " + juce::String (p.title));
        }
    }
};
static NavigationTests navigationTests;
