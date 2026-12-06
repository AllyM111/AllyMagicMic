#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <optional>
#include <vector>

namespace amm
{
enum class Page
{
    Dashboard,
    TextToVoice,
    VoiceChanger,
    LiveMicrophone,
    AudioEditor,
    VoiceLibrary,
    Projects,
    Settings
};

struct PageInfo
{
    Page page;
    const char* id;        // stable identifier persisted in settings
    const char* title;     // sidebar / header title
    const char* tagline;   // one-line description
    int milestone;         // milestone in which the page becomes functional
    std::vector<const char*> planned;  // what the page will contain
};

/** Pages that are built and tested. Several pages can share one planned milestone (Audio Editor, Voice Library and
    Projects are all milestone 6), so availability is listed per page rather than derived from a milestone number.
    Everything else is shown honestly as "not available yet" rather than as a working screen. */

const std::array<PageInfo, 8>& allPages();
const PageInfo& infoFor (Page);
std::optional<Page> pageFromId (const juce::String& id);
bool isImplemented (Page);
}
