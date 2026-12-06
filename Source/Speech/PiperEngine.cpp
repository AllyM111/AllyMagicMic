#include "PiperEngine.h"
#include "Audio/ClipIO.h"
#include <algorithm>
#include <cmath>

namespace amm
{
#if JUCE_WINDOWS
static const char* const kPiperExe = "sherpa-onnx-offline-tts.exe";
#else
static const char* const kPiperExe = "sherpa-onnx-offline-tts";
#endif

juce::Array<juce::File> PiperEngine::searchRoots()
{
    juce::Array<juce::File> dirs;   // always anchored to the running executable, never the working directory
    const auto env = juce::SystemStats::getEnvironmentVariable ("AMM_PIPER", {});
    if (env.isNotEmpty())
        dirs.add (juce::File (env));
    auto appDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    dirs.add (appDir.getChildFile ("piper"));
    auto up = appDir;
    for (int i = 0; i < 6 && up.getParentDirectory() != up; ++i)
    {
        up = up.getParentDirectory();
        dirs.add (up.getChildFile ("ThirdParty").getChildFile ("piper"));
    }
    return dirs;
}

float PiperEngine::lengthScaleForSpeed (float wpm) noexcept
{
    if (! std::isfinite (wpm)) wpm = 160.0f;
    return juce::jlimit (0.4f, 2.5f, 160.0f / juce::jlimit (SpeechSettings::minSpeed, SpeechSettings::maxSpeed, wpm));
}

SpeechVoice PiperEngine::describe (const juce::String& folderName, const juce::String& modelBaseName)
{
    // Piper names look like  en_US-amy-low  (language-speaker-quality).
    auto parts = juce::StringArray::fromTokens (modelBaseName.isNotEmpty() ? modelBaseName : folderName, "-", "");
    SpeechVoice v;
    v.id = juce::String (idPrefix) + folderName;
    const auto lang = parts.size() > 0 ? parts[0] : juce::String();
    const auto speaker = parts.size() > 1 ? parts[1] : juce::String (modelBaseName);
    const auto quality = parts.size() > 2 ? parts[2] : juce::String();
    v.language = lang.replaceCharacter ('_', '-').toLowerCase();
    auto nice = speaker.replaceCharacter ('_', ' ');
    nice = nice.substring (0, 1).toUpperCase() + nice.substring (1);
    v.name = nice + " (" + lang.replaceCharacter ('_', '-') + (quality.isNotEmpty() ? ", " + quality : juce::String()) + ")";

    const auto s = speaker.toLowerCase();
    for (const char* m : { "ryan", "joe", "john", "danny", "norman", "bryce", "kusal", "alan", "male", "arctic", "l2arctic", "sam", "carlfm", "davefx", "cadu", "faber" })
        if (s.contains (m) && ! s.contains ("female")) { v.gender = SpeechVoice::Gender::male; break; }
    for (const char* f : { "amy", "lessac", "kathleen", "kristin", "jenny", "alba", "cori", "female", "ljspeech", "libritts", "hfc_female" })
        if (v.gender == SpeechVoice::Gender::unknown && s.contains (f)) { v.gender = SpeechVoice::Gender::female; break; }
    return v;
}

PiperEngine::PiperEngine (const juce::File& explicitRoot)
{
    juce::Array<juce::File> candidates;
    if (explicitRoot != juce::File()) candidates.add (explicitRoot);
    else candidates = searchRoots();

    for (const auto& dir : candidates)
        if (dir.getChildFile (kPiperExe).existsAsFile()) { rootDir = dir; exe = dir.getChildFile (kPiperExe); break; }

    if (exe == juce::File())
    {
        juce::StringArray where;
        for (const auto& c : candidates) where.add (c.getFullPathName());
        failure = "The program " + juce::String (kPiperExe) + " is not in: " + where.joinIntoString ("; ") + ".";
        return;
    }

    const auto voicesDir = rootDir.getChildFile ("voices");
    juce::StringArray notes;
    for (const auto& folder : voicesDir.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false))
    {
        // The model may sit one level deeper (archives often unpack to <name>/<name>/).
        juce::Array<juce::File> where { folder };
        for (const auto& sub : folder.findChildFiles (juce::File::findDirectories, false))
            where.add (sub);
        for (const auto& d : where)
        {
            auto models = d.findChildFiles (juce::File::findFiles, false, "*.onnx");
            const auto tokens = d.getChildFile ("tokens.txt");
            const auto data = d.getChildFile ("espeak-ng-data");
            if (models.isEmpty() || ! tokens.existsAsFile() || ! data.isDirectory())
            {
                notes.add (d.getFullPathName() + " (" + (models.isEmpty() ? "no .onnx " : "") + (tokens.existsAsFile() ? "" : "no tokens.txt ") + (data.isDirectory() ? "" : "no espeak-ng-data") + ")");
                continue;
            }
            Entry e;
            e.model = models[0]; e.tokens = tokens; e.dataDir = data;
            e.voice = describe (folder.getFileName(), e.model.getFileNameWithoutExtension());
            entries.push_back (e);
            break;
        }
    }
    std::sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.voice.name.compareIgnoreCase (b.voice.name) < 0; });
    for (const auto& e : entries) cachedVoices.push_back (e.voice);
    if (cachedVoices.empty())
        failure = "The program is there (" + exe.getFullPathName() + ") but no usable voice was found in " + voicesDir.getFullPathName()
                  + ". Each voice folder needs a .onnx model, tokens.txt and an espeak-ng-data folder."
                  + (notes.isEmpty() ? juce::String (" The voices folder is " + juce::String (voicesDir.isDirectory() ? "empty." : "missing."))
                                     : " Checked: " + notes.joinIntoString ("; ") + ".");
}

juce::String PiperEngine::unavailableReason() const
{
    return isAvailable() ? juce::String() : "The offline voices could not be loaded. " + failure;
}

static void logPiper (const juce::String& line)
{
    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-piper.log")
        .appendText (juce::Time::getCurrentTime().toString (false, true, true, true) + "  " + line + "\n");
}
SynthResult PiperEngine::synthesize (const juce::String& text, const juce::String& voiceId,
                                     const SpeechSettings& requested, const std::atomic<bool>& cancel) const
{
    SynthResult r;
    if (! isAvailable()) { r.error = unavailableReason(); return r; }
    auto spoken = text.replaceCharacter ('"', '\'').replaceCharacter ('\r', ' ').replaceCharacter ('\n', ' ').trim();
    if (spoken.isEmpty()) { r.error = "There is no text to speak."; return r; }
    if (spoken.length() > 6000) spoken = spoken.substring (0, 6000);

    const Entry* use = &entries.front();
    for (const auto& e : entries)
        if (e.voice.id == voiceId) { use = &e; break; }

    const auto s = requested.clamped();
    const auto tmpDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-piper-" + juce::Uuid().toString());
    tmpDir.createDirectory();
    struct Cleanup { juce::File d; ~Cleanup() { d.deleteRecursively(); } } cleanup { tmpDir };
    const auto wavFile = tmpDir.getChildFile ("out.wav");

    juce::StringArray full;
    full.add (exe.getFullPathName());
    full.add ("--vits-model=" + use->model.getFullPathName());
    full.add ("--vits-tokens=" + use->tokens.getFullPathName());
    full.add ("--vits-data-dir=" + use->dataDir.getFullPathName());
    full.add ("--vits-length-scale=" + juce::String (lengthScaleForSpeed (s.speed), 3));
    full.add ("--num-threads=" + juce::String (juce::jlimit (1, 4, juce::SystemStats::getNumCpus())));
    full.add ("--output-filename=" + wavFile.getFullPathName());
    full.add (spoken);

    juce::ChildProcess p;
    if (! p.start (full, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
    {
        r.error = "The Piper speech program could not be started: " + exe.getFullPathName();
        return r;
    }
    const auto deadline = juce::Time::getMillisecondCounter() + 180000u;
    while (p.isRunning())
    {
        if (cancel.load()) { p.kill(); r.cancelled = true; r.error = "Cancelled."; return r; }
        if (juce::Time::getMillisecondCounter() > deadline) { p.kill(); r.error = "The Piper voice took too long and was stopped."; return r; }
        juce::Thread::sleep (10);
    }
    const auto said = p.readAllProcessOutput().trim();
    logPiper ("text=\"" + spoken.substring (0, 60) + "\" exit=" + juce::String ((int) p.getExitCode()) + " wavBytes=" + juce::String (wavFile.existsAsFile() ? wavFile.getSize() : -1) + " said=" + said.replaceCharacters ("\r\n", "  ").substring (0, 120));
    if (! wavFile.existsAsFile() || wavFile.getSize() < 64)
    {
        r.error = "The Piper voice \"" + use->voice.name + "\" produced no audio" + (said.isNotEmpty() ? ": " + said.upToLastOccurrenceOf ("\n", false, false).substring (0, 200) : juce::String (".")) ;
        return r;
    }
    auto loaded = clipio::load (wavFile);
    if (! loaded.clip.has_value()) { r.error = "The Piper audio could not be read: " + loaded.error; return r; }
    r.audio = std::move (loaded.clip->audio);
    r.sampleRate = loaded.clip->sampleRate;
    logPiper ("  -> " + juce::String (r.audio.getNumSamples()) + " samples at " + juce::String (r.sampleRate) + " Hz");
    const float gain = s.volume / 100.0f;
    if (! juce::approximatelyEqual (gain, 1.0f))
        for (int c = 0; c < r.audio.getNumChannels(); ++c)
        {
            r.audio.applyGain (c, 0, r.audio.getNumSamples(), gain);
            auto* d = r.audio.getWritePointer (c);
            for (int i = 0; i < r.audio.getNumSamples(); ++i) d[i] = juce::jlimit (-1.0f, 1.0f, d[i]);
        }
    return r;
}

// ------------------------------------------------------------------------------------------------
juce::String CombinedSpeechEngine::engineName() const
{
    return piper.isAvailable() ? piper.engineName() : espeak.engineName();
}

juce::String CombinedSpeechEngine::unavailableReason() const
{
    if (isAvailable()) return {};
    return espeak.unavailableReason() + " " + piper.unavailableReason();
}

std::vector<SpeechVoice> CombinedSpeechEngine::voices() const
{
    if (piper.isAvailable())
        return piper.voices();              // the natural voices only; eSpeak NG stays behind the scenes as the fallback
    return espeak.voices();
}

juce::String CombinedSpeechEngine::styledVoiceId (const juce::String& id, int style) const
{
    return PiperEngine::isPiperVoice (id) ? id : espeak.styledVoiceId (id, style);
}

SynthResult CombinedSpeechEngine::synthesize (const juce::String& text, const juce::String& voiceId,
                                              const SpeechSettings& s, const std::atomic<bool>& cancel) const
{
    if (PiperEngine::isPiperVoice (voiceId) && piper.isAvailable())
    {
        return piper.synthesize (text, voiceId, s, cancel);   // errors are shown as they are, never hidden behind another voice
    }
    return espeak.synthesize (text, PiperEngine::isPiperVoice (voiceId) ? juce::String ("en-us") : voiceId, s, cancel);
}
}
