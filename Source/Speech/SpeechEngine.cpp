#include "SpeechEngine.h"
#include "Audio/ClipIO.h"
#include <stdlib.h>

namespace amm
{
SpeechSettings SpeechSettings::clamped() const noexcept
{
    SpeechSettings s;
    s.speed  = juce::jlimit (minSpeed, maxSpeed, std::isfinite (speed) ? speed : 160.0f);
    s.pitch  = juce::jlimit (0.0f, 99.0f, std::isfinite (pitch) ? pitch : 50.0f);
    s.volume = juce::jlimit (0.0f, 200.0f, std::isfinite (volume) ? volume : 100.0f);
    return s;
}

bool SpeechSettings::operator== (const SpeechSettings& o) const noexcept
{
    return juce::exactlyEqual (speed, o.speed) && juce::exactlyEqual (pitch, o.pitch) && juce::exactlyEqual (volume, o.volume);
}

#if JUCE_WINDOWS
static const char* const kPathSep = ";";
#else
static const char* const kPathSep = ":";
#endif

#if JUCE_WINDOWS
static const char* const kExeName = "espeak-ng.exe";
#else
static const char* const kExeName = "espeak-ng";
#endif

juce::Array<juce::File> EspeakEngine::searchLocations()
{
    // Always anchored to the running executable, never to the current working directory.
    juce::Array<juce::File> dirs;
    const auto env = juce::SystemStats::getEnvironmentVariable ("AMM_ESPEAK", {});
    if (env.isNotEmpty())
        dirs.add (juce::File (env).getParentDirectory());
    const auto appDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    dirs.add (appDir.getChildFile ("espeak-ng"));       // packaged layout
    dirs.add (appDir);
    auto up = appDir;                                    // development: <repo>/ThirdParty/espeak-ng above build/.../Release
    for (int i = 0; i < 6 && up.getParentDirectory() != up; ++i)
    {
        up = up.getParentDirectory();
        dirs.add (up.getChildFile ("ThirdParty").getChildFile ("espeak-ng"));
    }
   #if JUCE_WINDOWS
    for (const char* var : { "ProgramFiles", "ProgramFiles(x86)" })
    {
        const auto pf = juce::SystemStats::getEnvironmentVariable (var, {});
        if (pf.isNotEmpty())
            dirs.add (juce::File (pf).getChildFile ("eSpeak NG"));
    }
   #endif
    for (const auto& dir : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), kPathSep, "\""))
        if (dir.isNotEmpty() && juce::File::isAbsolutePath (dir))
            dirs.add (juce::File (dir));
    return dirs;
}

static juce::File findExecutable (const juce::File& explicitPath)
{
    if (explicitPath != juce::File())
        return explicitPath.existsAsFile() ? explicitPath : juce::File();

    const auto env = juce::SystemStats::getEnvironmentVariable ("AMM_ESPEAK", {});
    if (env.isNotEmpty() && juce::File (env).existsAsFile())
        return juce::File (env);
    for (const auto& dir : EspeakEngine::searchLocations())
        if (dir.getChildFile (kExeName).existsAsFile())
            return dir.getChildFile (kExeName);
    return {};
}

/** "--path=<dir>" tells eSpeak NG where espeak-ng-data lives. Passed only when that folder really sits beside the executable,
    so a system install that keeps its data elsewhere still uses its own default. */
static juce::StringArray dataPathArgs (const juce::File& exe)
{
    juce::StringArray a;
    const auto dir = exe.getParentDirectory();
    if (dir.getChildFile ("espeak-ng-data").isDirectory())
        a.add ("--path=" + dir.getFullPathName());
    return a;
}

static juce::String runCapture (const juce::File& exe, const juce::StringArray& args, int timeoutMs)
{
    juce::ChildProcess p;
    juce::StringArray full;
    full.add (exe.getFullPathName());
    full.addArray (args);
    if (! p.start (full, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        return {};
    const auto out = p.readAllProcessOutput();
    p.waitForProcessToFinish (timeoutMs);
    return out;
}

std::vector<SpeechVoice> EspeakEngine::parseVoiceList (const juce::String& output)
{
    // Pty Language       Age/Gender VoiceName          File                 Other Languages
    //  5  en-us          --/M      English_(America)  gmw/en-US            (en 3)
    std::vector<SpeechVoice> result;
    for (const auto& line : juce::StringArray::fromLines (output))
    {
        auto cols = juce::StringArray::fromTokens (line.trim(), " \t", "");
        cols.removeEmptyStrings();      // runs of spaces produce empty tokens
        if (cols.size() < 5 || ! cols[0].containsOnly ("0123456789"))
            continue;
        SpeechVoice v;
        v.language = cols[1];
        v.id = cols[1];
        const auto ag = cols[2];
        v.gender = ag.endsWithIgnoreCase ("/M") ? SpeechVoice::Gender::male
                 : ag.endsWithIgnoreCase ("/F") ? SpeechVoice::Gender::female : SpeechVoice::Gender::unknown;
        v.name = cols[3].replaceCharacter ('_', ' ');
        result.push_back (v);
    }
    return result;
}

EspeakEngine::EspeakEngine (const juce::File& executable) : exe (findExecutable (executable))
{
    if (exe == juce::File())
    {
        failure = executable != juce::File() ? "There is no file at " + executable.getFullPathName() + "."
                                             : "Looked for " + juce::String (kExeName) + " in the \"espeak-ng\" folder next to the application and in the standard install and PATH locations.";
        return;
    }
    versionText = runCapture (exe, { "--version" }, 5000).upToFirstOccurrenceOf ("\n", false, false).trim();
    // This Windows build has "/usr/share/espeak-ng-data" baked in, so it must be told where its data is. Two ways, both used:
    // the ESPEAK_DATA_PATH environment variable (no quoting issues) and "--path=" placed BEFORE "--voices" (options run in order).
    const bool haveData = exe.getParentDirectory().getChildFile ("espeak-ng-data").isDirectory();
    if (haveData)
    {
       #if JUCE_WINDOWS
        _wputenv_s (L"ESPEAK_DATA_PATH", exe.getParentDirectory().getFullPathName().toWideCharPointer());
       #else
        setenv ("ESPEAK_DATA_PATH", exe.getParentDirectory().getFullPathName().toRawUTF8(), 1);
       #endif
        passDataPath = true;
    }
    juce::StringArray voiceArgs (dataPathArgs (exe));
    voiceArgs.add ("--voices");
    juce::String raw = runCapture (exe, voiceArgs, 10000);
    cachedVoices = parseVoiceList (raw);
    if (cachedVoices.empty())
    {
        // Present but not working. Say so, and show what the engine actually printed.
        const auto said = raw.trim().replaceCharacters ("\r\n", "  ").substring (0, 160);
        failure = "Found " + exe.getFullPathName() + " but it listed no voices (" + (said.isNotEmpty() ? "it printed: " + said : juce::String ("it printed nothing")) + ").";
        exe = juce::File();
        versionText.clear();
    }
}

juce::String EspeakEngine::unavailableReason() const
{
    if (isAvailable())
        return {};
    return "The offline speech engine (eSpeak NG) was not found. Install it, or place espeak-ng.exe and its espeak-ng-data folder in an "
           "\"espeak-ng\" folder next to Ally Magic Mic." + (failure.isNotEmpty() ? " " + failure : juce::String());
}

SynthResult EspeakEngine::synthesize (const juce::String& text, const juce::String& voiceId,
                                      const SpeechSettings& requested, const std::atomic<bool>& cancel) const
{
    SynthResult r;
    if (! isAvailable())
    {
        r.error = unavailableReason();
        return r;
    }
    if (text.trim().isEmpty())
    {
        r.error = "There is no text to speak.";
        return r;
    }
    const auto s = requested.clamped();
    const auto tmpDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-tts-" + juce::Uuid().toString());
    tmpDir.createDirectory();
    struct Cleanup { juce::File d; ~Cleanup() { d.deleteRecursively(); } } cleanup { tmpDir };

    const auto textFile = tmpDir.getChildFile ("in.txt");
    const auto wavFile = tmpDir.getChildFile ("out.wav");
    if (! textFile.replaceWithText (text, false, false, "\n"))
    {
        r.error = "Could not write a temporary file for the speech engine.";
        return r;
    }

    juce::StringArray args;
    if (passDataPath)
        args.addArray (dataPathArgs (exe));
    args.add ("-v"); args.add (voiceId.isNotEmpty() ? voiceId : "en");
    args.add ("-s"); args.add (juce::String (juce::roundToInt (s.speed)));
    args.add ("-p"); args.add (juce::String (juce::roundToInt (s.pitch)));
    args.add ("-a"); args.add (juce::String (juce::roundToInt (s.volume)));
    args.add ("-b"); args.add ("1");
    args.add ("-w"); args.add (wavFile.getFullPathName());
    args.add ("-f"); args.add (textFile.getFullPathName());

    juce::ChildProcess p;
    juce::StringArray full;
    full.add (exe.getFullPathName());
    full.addArray (args);
    if (! p.start (full, juce::ChildProcess::wantStdErr))
    {
        r.error = "The speech engine could not be started.";
        return r;
    }

    const auto deadline = juce::Time::getMillisecondCounter() + 120000u;
    while (p.isRunning())
    {
        if (cancel.load())
        {
            p.kill();
            r.cancelled = true;
            r.error = "Cancelled.";
            return r;
        }
        if (juce::Time::getMillisecondCounter() > deadline)
        {
            p.kill();
            r.error = "The speech engine took too long and was stopped.";
            return r;
        }
        juce::Thread::sleep (10);
    }
    const auto stderrText = p.readAllProcessOutput().trim();
    const auto exitCode = p.getExitCode();
    if (exitCode != 0 && (! wavFile.existsAsFile() || wavFile.getSize() < 64))
    {
        r.error = "The speech engine stopped with an error (code " + juce::String ((int) exitCode) + ")"
                  + (stderrText.isNotEmpty() ? ": " + stderrText.upToFirstOccurrenceOf ("\n", false, false) : juce::String (".")) ;
        return r;
    }
    if (! wavFile.existsAsFile() || wavFile.getSize() < 64)
    {
        r.error = "The speech engine produced no audio" + (stderrText.isNotEmpty() ? ": " + stderrText.upToFirstOccurrenceOf ("\n", false, false) : juce::String (".")) 
                  + " Check that the voice \"" + voiceId + "\" exists.";
        return r;
    }
    auto loaded = clipio::load (wavFile);
    if (! loaded.clip.has_value())
    {
        r.error = "The speech engine's audio could not be read: " + loaded.error;
        return r;
    }
    r.audio = std::move (loaded.clip->audio);
    r.sampleRate = loaded.clip->sampleRate;
    return r;
}
}
