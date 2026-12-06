#include "Navigation.h"

namespace amm
{
const std::array<PageInfo, 8>& allPages()
{
    static const std::array<PageInfo, 8> pages {{
        { Page::Dashboard, "dashboard", "Dashboard",
          "Your studio at a glance", 1,
          { "Audio device status", "Studio shortcuts", "Recent projects" } },

        { Page::TextToVoice, "text-to-voice", "Text to Voice",
          "Turn scripts into narration with offline speech engines", 5,
          { "Script editor with word, sentence and paragraph counts",
            "Offline voice selection (male / female where the engine provides them)",
            "Speed, pitch, volume, sentence and paragraph pauses",
            "Preview a sentence, regenerate sections, per-section voices",
            "Waveform, playback, WAV and MP3 export" } },

        { Page::VoiceChanger, "voice-changer", "Voice Changer",
          "Record or import audio and transform it", 2,
          { "Microphone selection and recording",
            "Import WAV audio, listen before processing",
            "Voice presets with adjustable intensity",
            "Record processed audio, save and export" } },

        { Page::LiveMicrophone, "live-microphone", "Live Microphone",
          "Real-time voice processing with monitoring", 4,
          { "Input and output level meters, live waveform",
            "Noise gate, compressor, EQ, pitch, formant, reverb in real time",
            "Monitoring with feedback warnings, mute and record" } },

        { Page::AudioEditor, "audio-editor", "Audio Editor",
          "Trim, split, fade and refine recordings", 6,
          { "Waveform timeline with zoom and seek",
            "Trim, split, delete, fades, volume",
            "Undo / redo with non-destructive project history",
            "Apply effects to a selection, export selection" } },

        { Page::VoiceLibrary, "voice-library", "Voice Library",
          "Presets you can preview, favourite and create", 6,
          { "Built-in presets including Warrior Narrator",
            "Create, rename, duplicate and delete your own presets",
            "Favourites and stored effect configurations" } },

        { Page::Projects, "projects", "My Projects",
          "Open, organise and recover your work", 6,
          { "Create, open, rename, delete projects",
            "Recent projects and autosave recovery",
            "Recordings organised per project" } },

        { Page::Settings, "settings", "Settings",
          "Audio, storage and performance options", 7,
          { "Theme, language, startup, autosave",
            "Input / output device, sample rate, buffer size",
            "CPU monitoring, storage folders, preset backup" } },
    }};
    return pages;
}

const PageInfo& infoFor (Page p)
{
    for (const auto& info : allPages())
        if (info.page == p)
            return info;

    jassertfalse;
    return allPages().front();
}

std::optional<Page> pageFromId (const juce::String& id)
{
    for (const auto& info : allPages())
        if (id == info.id)
            return info.page;

    return std::nullopt;
}

bool isImplemented (Page p)
{
    switch (p)
    {
        case Page::Dashboard:
        case Page::TextToVoice:
        case Page::VoiceChanger:
        case Page::LiveMicrophone:
        case Page::AudioEditor:
        case Page::VoiceLibrary:
        case Page::Projects:
        case Page::Settings:
            return true;
    }
    return false;
}
}
