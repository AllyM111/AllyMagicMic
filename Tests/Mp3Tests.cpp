#include <juce_gui_basics/juce_gui_basics.h>
#include "Audio/ClipIO.h"
#include "Audio/Mp3Encoder.h"
#include "UI/AudioEditorPage.h"
#include "UI/TextToVoicePage.h"
#include "UI/VoiceChangerPage.h"
#include "UI/SettingsPage.h"
#include "UI/AmmLookAndFeel.h"
#include "Speech/SpeechEngine.h"
#include "Storage/Schema.h"

using namespace amm;

struct Mp3Tests : public juce::UnitTest
{
    Mp3Tests() : juce::UnitTest ("MP3 export", "AllyMagicMic") {}
    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)

    static juce::AudioBuffer<float> sine (double seconds, double rate, double f = 440.0, float a = 0.5f)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> b (1, n);
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, a * (float) std::sin (2.0 * juce::MathConstants<double>::pi * f * i / rate));
        return b;
    }

    /** Decodes an MP3 with ffmpeg (an independent decoder, not LAME) to a WAV. Empty file when ffmpeg is missing. */
    static juce::File decode (const juce::File& mp3File, const juce::File& dir)
    {
        const auto out = dir.getChildFile (mp3File.getFileNameWithoutExtension() + "-decoded.wav");
        juce::ChildProcess p;
        if (! p.start (juce::StringArray { "ffmpeg", "-y", "-v", "error", "-i", mp3File.getFullPathName(), "-ac", "1", out.getFullPathName() }))
            return {};
        p.waitForProcessToFinish (30000);
        return out.existsAsFile() ? out : juce::File();
    }
    static bool haveFfmpeg()
    {
        juce::ChildProcess p;
        return p.start (juce::StringArray { "ffmpeg", "-version" }) && p.waitForProcessToFinish (5000) && p.getExitCode() == 0;
    }
    static float rms (const juce::AudioBuffer<float>& b, int from, int len)
    {
        double s = 0;
        for (int i = from; i < from + len; ++i) s += (double) b.getSample (0, i) * b.getSample (0, i);
        return (float) std::sqrt (s / len);
    }
    static float peakFrequency (const juce::AudioBuffer<float>& b, double rate)
    {
        // zero crossings over the middle of the clip: cheap and good enough for a clean sine
        const int from = b.getNumSamples() / 4, to = b.getNumSamples() * 3 / 4;
        int crossings = 0;
        for (int i = from + 1; i < to; ++i)
            if ((b.getSample (0, i - 1) < 0) != (b.getSample (0, i) < 0)) ++crossings;
        return (float) (0.5 * crossings * rate / (to - from));
    }

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-mp3-" + juce::Uuid().toString());
        root.createDirectory();
        const bool lame = mp3::available();
        const bool ffmpeg = haveFfmpeg();
        logMessage (juce::String ("LAME present: ") + (lame ? "yes, " + mp3::libraryVersion() : "NO") + "; ffmpeg decoder present: " + (ffmpeg ? "yes" : "NO"));

        beginTest ("the library is found, loaded at run time, and says what it is");
        {
            expect (lame, "the test machine must have libmp3lame; without it none of the checks below mean anything");
            expect (mp3::libraryVersion().isNotEmpty());
            expect (mp3::unavailableReason().isEmpty());
            expect (mp3::searchCandidates().size() >= 2);
            expect (clipio::exportPattern() == "*.wav;*.mp3");
            expect (clipio::canWriteFormat (root.getChildFile ("a.mp3")) && clipio::canWriteFormat (root.getChildFile ("a.wav")) && ! clipio::canWriteFormat (root.getChildFile ("a.flac")));
        }

        beginTest ("a real MP3 is written: valid frames, expected size, decodes back to the same tone");
        {
            const auto src = sine (2.0, 44100.0, 440.0, 0.5f);
            const auto f = root.getChildFile ("tone.mp3");
            expect (mp3::write (f, src, 44100.0, 128).wasOk());
            expect (f.existsAsFile());
            juce::MemoryBlock bytes; f.loadFileAsData (bytes);
            const auto* d = static_cast<const unsigned char*> (bytes.getData());
            // MP3 frame sync: 11 set bits (an optional ID3 tag could come first, LAME writes none through this API)
            expect (bytes.getSize() > 4 && d[0] == 0xFF && (d[1] & 0xE0) == 0xE0, "starts with an MP3 frame header");
            const double expected = 128000.0 / 8.0 * 2.0;      // CBR: bytes per second * seconds
            expect (std::abs ((double) bytes.getSize() - expected) < expected * 0.08, "size " + juce::String ((int) bytes.getSize()) + " vs about " + juce::String ((int) expected));
            if (ffmpeg)
            {
                const auto wav = decode (f, root);
                expect (wav.existsAsFile(), "ffmpeg could decode it");
                auto back = clipio::load (wav);
                expect (back.clip.has_value());
                if (back.clip.has_value())
                {
                    const auto& b = back.clip->audio;
                    expect (std::abs (back.clip->sampleRate - 44100.0) < 1.0);
                    expect (std::abs (b.getNumSamples() - src.getNumSamples()) < 4600, "length within the encoder delay: " + juce::String (b.getNumSamples()));
                    const float level = rms (b, 10000, 20000);
                    expect (std::abs (level - 0.3535f) < 0.03f, "level survived (a wrong input scale would be ~0 or clipped): " + juce::String (level));
                    expect (std::abs (peakFrequency (b, 44100.0) - 440.0f) < 8.0f, "pitch survived: " + juce::String (peakFrequency (b, 44100.0)));
                }
            }
            expect (root.findChildFiles (juce::File::findFiles, false, "*.tmp").isEmpty(), "no temp file left behind");
        }

        beginTest ("bit rate changes the file size; out-of-range bit rates are refused");
        {
            const auto src = sine (3.0, 44100.0);
            const auto lo = root.getChildFile ("lo.mp3"), hi = root.getChildFile ("hi.mp3");
            expect (mp3::write (lo, src, 44100.0, 96).wasOk() && mp3::write (hi, src, 44100.0, 320).wasOk());
            expect (hi.getSize() > lo.getSize() * 2, "320 kbps is about 3.3x the size of 96 kbps");
            for (int bad : { 0, 32, 63, 321, 1000, -1 })
                expect (! mp3::write (root.getChildFile ("bad.mp3"), src, 44100.0, bad).wasOk() && ! root.getChildFile ("bad.mp3").exists(), juce::String (bad));
        }

        beginTest ("every sample rate works, including ones MP3 does not support (converted to 44.1 kHz)");
        {
            for (double rate : { 8000.0, 16000.0, 22050.0, 32000.0, 44100.0, 48000.0, 96000.0, 11000.0, 17000.0 })
            {
                const auto f = root.getChildFile ("rate-" + juce::String ((int) rate) + ".mp3");
                const auto r = mp3::write (f, sine (1.0, rate), rate, 128);
                expect (r.wasOk() && f.getSize() > 1000, juce::String (rate) + " " + r.getErrorMessage());
                if (ffmpeg && r.wasOk())
                {
                    auto back = clipio::load (decode (f, root));
                    expect (back.clip.has_value());
                    if (back.clip.has_value())
                    {
                        const double outRate = back.clip->sampleRate;
                        // MP3 adds encoder delay (1105 samples) and pads to whole frames (576 or 1152 samples) plus one flushed frame,
                        // which is longer in seconds at low rates. The bound is derived from that, not a guess.
                        const int ri = (int) rate;
                        const bool mp3Rate = ri == 8000 || ri == 11025 || ri == 12000 || ri == 16000 || ri == 22050 || ri == 24000 || ri == 32000 || ri == 44100 || ri == 48000;
                        const double enc = mp3Rate ? rate : 44100.0;
                        const double frame = enc >= 32000.0 ? 1152.0 : 576.0;
                        const double maxExtra = (1105.0 + 2.0 * frame) / enc + 0.02;
                        const double extra = back.clip->seconds() - 1.0;
                        expect (extra > -0.02 && extra < maxExtra, juce::String (rate) + " duration " + juce::String (back.clip->seconds()) + " allowed extra " + juce::String (maxExtra));
                        expect (std::abs (peakFrequency (back.clip->audio, outRate) - 440.0f) < 12.0f, juce::String (rate) + " pitch " + juce::String (peakFrequency (back.clip->audio, outRate)));
                    }
                }
            }
        }

        beginTest ("odd input: silence, one sample, loud clipping signal, no audio");
        {
            juce::AudioBuffer<float> silence (1, 44100);
            silence.clear();
            expect (mp3::write (root.getChildFile ("silence.mp3"), silence, 44100.0).wasOk());
            juce::AudioBuffer<float> one (1, 1);
            one.setSample (0, 0, 0.5f);
            expect (mp3::write (root.getChildFile ("one.mp3"), one, 44100.0).wasOk());
            auto loud = sine (1.0, 44100.0, 300.0, 3.0f);        // far over full scale
            expect (mp3::write (root.getChildFile ("loud.mp3"), loud, 44100.0).wasOk());
            juce::AudioBuffer<float> none (1, 0);
            expect (! mp3::write (root.getChildFile ("none.mp3"), none, 44100.0).wasOk() && ! root.getChildFile ("none.mp3").exists());
            expect (! mp3::write (root.getChildFile ("none2.mp3"), juce::AudioBuffer<float>(), 44100.0).wasOk());
        }

        beginTest ("a failed export never damages an existing file or leaves a half file");
        {
            const auto f = root.getChildFile ("keep.mp3");
            expect (mp3::write (f, sine (1.0, 44100.0), 44100.0, 128).wasOk());
            juce::MemoryBlock before; f.loadFileAsData (before);
            expect (! mp3::write (f, sine (1.0, 44100.0), 44100.0, 5).wasOk(), "bad bit rate");
            juce::MemoryBlock after; f.loadFileAsData (after);
            expect (before == after, "the old file is untouched");
            expect (! mp3::write (juce::File ("/proc/not/writable.mp3"), sine (1.0, 44100.0), 44100.0).wasOk());
            // replacing works
            expect (mp3::write (f, sine (3.0, 44100.0), 44100.0, 128).wasOk() && f.getSize() > (juce::int64) before.getSize() * 2);
            expect (root.findChildFiles (juce::File::findFiles, false, "keep*.tmp").isEmpty());
        }

        beginTest ("writeAudio chooses the format by extension; WAV is unchanged");
        {
            const auto src = sine (1.0, 44100.0);
            const auto w = root.getChildFile ("viaaudio.wav"), m = root.getChildFile ("viaaudio.mp3");
            expect (clipio::writeAudio (w, src, 44100.0).wasOk() && clipio::writeAudio (m, src, 44100.0, 128).wasOk());
            auto back = clipio::load (w);
            expect (back.clip.has_value() && back.clip->numSamples() == src.getNumSamples(), "WAV is bit-for-bit the same length");
            expect (m.getSize() < w.getSize() / 4, "the MP3 is much smaller");
            expect (clipio::withExportExtension (root.getChildFile ("x")).hasFileExtension ("wav"));
            expect (clipio::withExportExtension (root.getChildFile ("x.mp3")).hasFileExtension ("mp3"));
            expect (clipio::withExportExtension (root.getChildFile ("x.ogg")).hasFileExtension ("wav"));
            expect (clipio::mp3NoteText (160).contains ("160 kbps"));
        }

        beginTest ("settings: bit rate default, persistence, invalid values ignored");
        {
            const auto dir = root.getChildFile ("settings-a");
            {
                AppSettings s (dir);
                expect (s.mp3Kbps() == 192);
                s.setMp3Kbps (128);
                expect (s.mp3Kbps() == 128);
                s.setMp3Kbps (200);  expect (s.mp3Kbps() == 128, "not a choice: ignored");
                s.setMp3Kbps (0);    expect (s.mp3Kbps() == 128);
                s.setMp3Kbps (-96);  expect (s.mp3Kbps() == 128);
            }
            { AppSettings s (dir); expect (s.mp3Kbps() == 128, "survives a restart"); }
            const auto f = dir.findChildFiles (juce::File::findFiles, false, "*.props");
            expect (f.size() == 1, "found the settings file to corrupt");
            for (auto bad : { "abc", "", "99999999999", "-5", "128.5" })
            {
                for (auto& file : f) file.replaceWithText (juce::String ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<PROPERTIES><VALUE name=\"mp3Kbps\" val=\"") + bad + "\"/></PROPERTIES>");
                AppSettings s (dir);
                expect (s.mp3Kbps() == 192, juce::String ("bad stored value: ") + bad);
            }
        }

        beginTest ("Audio Editor: exports .mp3 and .wav; an MP3 does not count as saving the edit");
        {
            AppSettings settings (root.getChildFile ("settings-b"));
            const auto rec = root.getChildFile ("rec-b");
            settings.setRecordingsDirectory (rec);
            settings.setMp3Kbps (160);
            AudioDeviceService audio (false);
            const auto src = root.getChildFile ("editor-src.wav");
            expect (clipio::writeWav (src, sine (3.0, 44100.0), 44100.0).wasOk());
            AudioEditorPage page (audio, settings);
            page.setSize (1100, 900);
            expect (page.openFile (src).isEmpty());
            expect (page.applyGain (0.5f).isEmpty() && page.hasUnsavedWork());

            const auto m = rec.getChildFile ("out.mp3");
            expect (page.exportWav (m).wasOk() && m.existsAsFile());
            expect (page.hasUnsavedWork(), "an MP3 is a lossy copy, so the edit is still unsaved");
            expect (std::abs ((double) m.getSize() - 160000.0 / 8.0 * 3.0) < 20000.0, "uses the 160 kbps setting: " + juce::String (m.getSize()));

            const auto noExt = rec.getChildFile ("plain");
            expect (page.exportWav (noExt).wasOk() && rec.getChildFile ("plain.wav").existsAsFile(), "no extension becomes .wav");
            expect (! page.hasUnsavedWork(), "a WAV export does count as saved");

            expect (page.exportSelection (rec.getChildFile ("sel.mp3")).wasOk() == false, "no selection yet");
            auto before = rec.findChildFiles (juce::File::findFiles, false, "*").size();
            juce::ignoreUnused (before);
        }

        beginTest ("Text to Voice: exports .mp3 (script needs a voice, so only the refusal paths run without eSpeak)");
        {
            AppSettings settings (root.getChildFile ("settings-c"));
            settings.setRecordingsDirectory (root.getChildFile ("rec-c"));
            AudioDeviceService audio (false);
            EspeakEngine none (root.getChildFile ("no-espeak"));
            TextToVoicePage page (audio, settings, none);
            page.setSize (1100, 900);
            expect (! page.exportWav (root.getChildFile ("t.mp3")).wasOk() && ! root.getChildFile ("t.mp3").exists(), "nothing generated yet");
        }

        beginTest ("Settings page: the MP3 quality row is real, saved, and explained");
        {
            AppSettings settings (root.getChildFile ("settings-d"));
            AudioDeviceService audio (false);
            Database db; openAppDatabase (db, root.getChildFile ("d.db"));
            PresetStore presets (db);
            ProjectStore projects (db, settings.projectsRoot());
            EspeakEngine none (root.getChildFile ("no-espeak"));
            SettingsPage page (audio, settings, presets, projects, none);
            page.setSize (1000, 800);
            page.refresh();
            expect (page.isMp3ControlEnabled() && page.mp3Text() == "192 kbps", page.mp3Text());
            page.setMp3Kbps (96);
            expect (settings.mp3Kbps() == 96 && page.mp3Text() == "96 kbps" && page.statusSeverity() == SettingsPage::Severity::good && page.statusText().contains ("96"));
            page.setMp3Kbps (123);
            expect (settings.mp3Kbps() == 96, "invalid choice changes nothing");
        }

        beginTest ("without the LAME library: MP3 is refused with a clear reason, WAV still works, the UI says so");
        {
            mp3::useLibraryCandidatesForTesting ({ root.getChildFile ("not-there.so").getFullPathName(), root.getChildFile ("garbage.so").getFullPathName() });
            root.getChildFile ("garbage.so").replaceWithText ("this is not a shared library");
            expect (! mp3::available() && mp3::unavailableReason().contains ("LAME") && mp3::libraryVersion().isEmpty());
            expect (clipio::exportPattern() == "*.wav" && ! clipio::canWriteFormat (root.getChildFile ("a.mp3")));
            const auto r = mp3::write (root.getChildFile ("no.mp3"), sine (1.0, 44100.0), 44100.0);
            expect (r.failed() && r.getErrorMessage().contains ("LAME") && ! root.getChildFile ("no.mp3").exists());
            expect (clipio::writeAudio (root.getChildFile ("still.wav"), sine (1.0, 44100.0), 44100.0).wasOk(), "WAV is unaffected");
            expect (clipio::withExportExtension (root.getChildFile ("x.mp3")).hasFileExtension ("wav"), "an .mp3 name is turned into .wav when MP3 is unavailable");
            expect (clipio::mp3NoteText (192).contains ("WAV (24-bit) only"));
            {
                AppSettings settings (root.getChildFile ("settings-e"));
                AudioDeviceService audio (false);
                AudioEditorPage page (audio, settings);
                page.setSize (1100, 900);
                const auto src = root.getChildFile ("e.wav");
                clipio::writeWav (src, sine (1.0, 44100.0), 44100.0);
                expect (page.openFile (src).isEmpty());
                const auto out = root.getChildFile ("fallback.mp3");
                expect (page.exportWav (out).wasOk() && ! out.exists() && root.getChildFile ("fallback.wav").existsAsFile(), "saved as WAV instead of failing");
                Database db; openAppDatabase (db, root.getChildFile ("e.db"));
                PresetStore presets (db);
                ProjectStore projects (db, settings.projectsRoot());
                EspeakEngine none (root.getChildFile ("no-espeak"));
                SettingsPage sp (audio, settings, presets, projects, none);
                sp.setSize (1000, 800);
                sp.refresh();
                expect (! sp.isMp3ControlEnabled(), "the control is disabled when there is no encoder");
                sp.setMp3Kbps (256);
                expect (settings.mp3Kbps() == 256 && sp.statusSeverity() == SettingsPage::Severity::warning && sp.statusText().contains ("not found"));
            }
            mp3::restoreDefaultLibrarySearch();
            expect (mp3::available(), "the library loads again after the override is removed");
        }

        root.deleteRecursively();
    }
};
static Mp3Tests mp3Tests;
