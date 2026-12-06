#include "Mp3Encoder.h"
#include <atomic>
#include <mutex>

namespace amm::mp3
{
namespace
{
// The few LAME 3.100 entry points we use. Declared here (not from lame.h) because the library is loaded at run time;
// these signatures have been stable across LAME 3.x.
using lame_t = void*;
struct Api
{
    lame_t      (*init)() = nullptr;
    int         (*setInRate)(lame_t, int) = nullptr;
    int         (*setOutRate)(lame_t, int) = nullptr;
    int         (*setChannels)(lame_t, int) = nullptr;
    int         (*setBrate)(lame_t, int) = nullptr;
    int         (*setMode)(lame_t, int) = nullptr;         // 3 = MONO
    int         (*setQuality)(lame_t, int) = nullptr;
    int         (*initParams)(lame_t) = nullptr;
    int         (*encodeFloat)(lame_t, const float*, const float*, int, unsigned char*, int) = nullptr;   // samples in +-1.0
    int         (*flush)(lame_t, unsigned char*, int) = nullptr;
    int         (*close)(lame_t) = nullptr;
    const char* (*version)() = nullptr;
};

struct Loaded
{
    juce::DynamicLibrary lib;
    Api api;
    juce::String where, reason;
    bool ok = false;
};

juce::StringArray& testOverride() { static juce::StringArray o; return o; }
bool& testOverrideActive() { static bool a = false; return a; }

juce::StringArray candidates()
{
    if (testOverrideActive())
        return testOverride();
    juce::StringArray c;
    const auto env = juce::SystemStats::getEnvironmentVariable ("AMM_LAME_PATH", {});
    if (env.isNotEmpty())
        c.add (env);
    const auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
   #if JUCE_WINDOWS
    c.add (exeDir.getChildFile ("libmp3lame.dll").getFullPathName());
    c.add (exeDir.getChildFile ("lame").getChildFile ("libmp3lame.dll").getFullPathName());
    c.add (exeDir.getChildFile ("lame_enc.dll").getFullPathName());
    c.add ("libmp3lame.dll");
   #elif JUCE_MAC
    c.add (exeDir.getChildFile ("libmp3lame.dylib").getFullPathName());
    c.add ("libmp3lame.dylib");
   #else
    c.add (exeDir.getChildFile ("libmp3lame.so.0").getFullPathName());
    c.add ("libmp3lame.so.0");
    c.add ("libmp3lame.so");
   #endif
    return c;
}

bool& resetRequested() { static bool r = false; return r; }

Loaded& loaded()
{
    static Loaded L;
    static bool tried = false;
    static std::mutex m;
    std::lock_guard<std::mutex> lock (m);
    if (resetRequested()) { resetRequested() = false; tried = false; L.lib.close(); L.api = Api(); L.where = {}; L.reason = {}; L.ok = false; }
    if (! tried)
    {
        tried = true;
        const auto cands = candidates();
        for (const auto& path : cands)
        {
            juce::DynamicLibrary lib;
            if (! lib.open (path))
                continue;
            Api a;
            a.init        = (decltype (a.init))        lib.getFunction ("lame_init");
            a.setInRate   = (decltype (a.setInRate))   lib.getFunction ("lame_set_in_samplerate");
            a.setOutRate  = (decltype (a.setOutRate))  lib.getFunction ("lame_set_out_samplerate");
            a.setChannels = (decltype (a.setChannels)) lib.getFunction ("lame_set_num_channels");
            a.setBrate    = (decltype (a.setBrate))    lib.getFunction ("lame_set_brate");
            a.setMode     = (decltype (a.setMode))     lib.getFunction ("lame_set_mode");
            a.setQuality  = (decltype (a.setQuality))  lib.getFunction ("lame_set_quality");
            a.initParams  = (decltype (a.initParams))  lib.getFunction ("lame_init_params");
            a.encodeFloat = (decltype (a.encodeFloat)) lib.getFunction ("lame_encode_buffer_ieee_float");
            a.flush       = (decltype (a.flush))       lib.getFunction ("lame_encode_flush");
            a.close       = (decltype (a.close))       lib.getFunction ("lame_close");
            a.version     = (decltype (a.version))     lib.getFunction ("get_lame_version");
            if (! (a.init && a.setInRate && a.setOutRate && a.setChannels && a.setBrate && a.setMode && a.setQuality
                   && a.initParams && a.encodeFloat && a.flush && a.close))
                continue;            // some other library with that name
            L.api = a;
            L.where = path;
            L.lib.open (path);       // keep one handle for the life of the program
            L.ok = L.lib.getNativeHandle() != nullptr;
            if (L.ok)
                return L;
        }
        L.reason = "MP3 export needs the LAME library (libmp3lame), which was not found next to the program. "
                   "WAV export still works.";
    }
    return L;
}

bool supportedRate (int r)
{
    static const int ok[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
    for (int v : ok) if (v == r) return true;
    return false;
}
}

juce::StringArray searchCandidates() { return candidates(); }

void useLibraryCandidatesForTesting (const juce::StringArray& only)
{
    testOverride() = only;
    testOverrideActive() = true;
    resetRequested() = true;
}

void restoreDefaultLibrarySearch()
{
    testOverrideActive() = false;
    resetRequested() = true;
}
bool available() { return loaded().ok; }
juce::String libraryVersion() { auto& L = loaded(); return L.ok && L.api.version != nullptr ? juce::String (L.api.version()) : juce::String(); }
juce::String unavailableReason() { auto& L = loaded(); return L.ok ? juce::String() : L.reason; }

juce::Result write (const juce::File& target, const juce::AudioBuffer<float>& mono, double sampleRate, int kbps)
{
    if (mono.getNumSamples() == 0 || mono.getNumChannels() == 0)
        return juce::Result::fail ("There is no audio to save.");
    auto& L = loaded();
    if (! L.ok)
        return juce::Result::fail (L.reason);
    if (kbps < 64 || kbps > 320)
        return juce::Result::fail ("The MP3 bit rate must be between 64 and 320 kbps.");

    // MP3 only supports a fixed list of sample rates.
    juce::AudioBuffer<float> converted;
    const float* src = mono.getReadPointer (0);
    int count = mono.getNumSamples();
    int rate = juce::roundToInt (sampleRate);
    if (! supportedRate (rate))
    {
        const double outRate = 44100.0;
        const double ratio = sampleRate / outRate;
        const int outCount = (int) std::ceil ((double) count / ratio);
        converted.setSize (1, outCount);
        juce::LagrangeInterpolator interp;
        interp.process (ratio, src, converted.getWritePointer (0), outCount);
        src = converted.getReadPointer (0);
        count = outCount;
        rate = 44100;
    }

    const auto dir = target.getParentDirectory();
    if (! dir.exists() && ! dir.createDirectory().wasOk())
        return juce::Result::fail ("The folder could not be created: " + dir.getFullPathName());

    const auto temp = dir.getNonexistentChildFile (target.getFileNameWithoutExtension() + ".writing", ".tmp", false);
    struct Closer { Api& a; lame_t h; ~Closer() { if (h) a.close (h); } };
    lame_t h = L.api.init();
    if (h == nullptr)
        return juce::Result::fail ("The MP3 encoder could not be started.");
    Closer closer { L.api, h };
    L.api.setInRate (h, rate);
    L.api.setOutRate (h, rate);
    L.api.setChannels (h, 1);
    L.api.setMode (h, 3);
    L.api.setBrate (h, kbps);
    L.api.setQuality (h, 2);
    if (L.api.initParams (h) < 0)
        return juce::Result::fail ("The MP3 encoder rejected these settings.");

    {
        auto stream = temp.createOutputStream();
        if (stream == nullptr)
            return juce::Result::fail ("Cannot write to " + dir.getFullPathName() + ". Check the folder permissions.");

        constexpr int chunk = 8192;
        std::vector<unsigned char> out ((size_t) (chunk * 5 / 4 + 7200));
        bool good = true;
        for (int pos = 0; pos < count && good; pos += chunk)
        {
            const int n = juce::jmin (chunk, count - pos);
            const int bytes = L.api.encodeFloat (h, src + pos, src + pos, n, out.data(), (int) out.size());
            if (bytes < 0)
            {
                temp.deleteFile();
                return juce::Result::fail ("The MP3 encoder failed (code " + juce::String (bytes) + ").");
            }
            good = stream->write (out.data(), (size_t) bytes);
        }
        if (good)
        {
            const int bytes = L.api.flush (h, out.data(), (int) out.size());
            good = bytes >= 0 && stream->write (out.data(), (size_t) bytes);
        }
        stream->flush();
        if (! good || stream->getStatus().failed())
        {
            stream.reset();
            temp.deleteFile();
            return juce::Result::fail ("Writing failed. The disk may be full.");
        }
    }

    if (target.existsAsFile() && ! target.deleteFile())
    {
        temp.deleteFile();
        return juce::Result::fail ("The existing file could not be replaced: " + target.getFileName());
    }
    if (! temp.moveFileTo (target))
    {
        temp.deleteFile();
        return juce::Result::fail ("The file could not be saved as " + target.getFileName());
    }
    return juce::Result::ok();
}
}
