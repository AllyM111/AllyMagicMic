#include <juce_core/juce_core.h>
#include <thread>
#include "Speech/SpeechRenderer.h"

using namespace amm;

namespace
{
/** Deterministic stand-in: a tone whose length depends on the text and speed, so pauses and joins can be measured exactly. */
struct FakeEngine : public SpeechEngine
{
    mutable std::vector<juce::String> calls, voicesUsed;
    mutable std::vector<SpeechSettings> settingsUsed;
    bool available = true;
    mutable int failOn = -1;
    std::atomic<bool>* cancelWhenCalled = nullptr;
    double rate = 22050.0;

    juce::String engineName() const override { return "fake"; }
    bool isAvailable() const override { return available; }
    juce::String unavailableReason() const override { return available ? juce::String() : "fake engine missing"; }
    std::vector<SpeechVoice> voices() const override { return { { "a", "A", "en", SpeechVoice::Gender::male }, { "b", "B", "en", SpeechVoice::Gender::female } }; }
    SynthResult synthesize (const juce::String& text, const juce::String& voice, const SpeechSettings& s, const std::atomic<bool>& cancel) const override
    {
        SynthResult r;
        if (cancelWhenCalled != nullptr) cancelWhenCalled->store (true);
        if (cancel.load()) { r.cancelled = true; r.error = "Cancelled."; return r; }
        if ((int) calls.size() == failOn) { calls.push_back (text); r.error = "boom"; return r; }
        calls.push_back (text); voicesUsed.push_back (voice); settingsUsed.push_back (s);
        const int n = (int) (rate * 0.1 * (text.length() / 10.0 + 1.0) * 160.0 / s.speed);
        r.audio.setSize (1, n);
        for (int i = 0; i < n; ++i)
            r.audio.setSample (0, i, 0.3f * (float) std::sin (i * 0.1) );
        r.sampleRate = rate;
        return r;
    }
};

float peakOf (const juce::AudioBuffer<float>& b, int from, int to)
{
    return b.getMagnitude (0, from, juce::jmax (0, to - from));
}
}

struct SpeechTests : public juce::UnitTest
{
    SpeechTests() : juce::UnitTest ("Speech", "AllyMagicMic") {}
    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
    template <typename T, typename U> void eqAt (int line, T a, U b, const juce::String& = {}) { expect (! (a < (T) b) && ! ((T) b < a), "line " + juce::String (line) + ": expected " + juce::String (b) + ", got " + juce::String (a)); }

    // average fundamental frequency by autocorrelation over the loudest second
    static double meanF0 (const juce::AudioBuffer<float>& b, double rate)
    {
        const int win = (int) (0.04 * rate), hop = win / 2;
        std::vector<double> f0s;
        const float* x = b.getReadPointer (0);
        for (int start = 0; start + win * 2 < b.getNumSamples(); start += hop)
        {
            double energy = 0;
            for (int i = 0; i < win; ++i) energy += x[start + i] * x[start + i];
            if (energy / win < 1e-3) continue;
            double best = 0; int bestLag = 0;
            for (int lag = (int) (rate / 400); lag < (int) (rate / 60); ++lag)
            {
                double c = 0;
                for (int i = 0; i < win; ++i) c += x[start + i] * x[start + i + lag];
                if (c > best) { best = c; bestLag = lag; }
            }
            if (bestLag > 0 && best > 0.5 * energy) f0s.push_back (rate / bestLag);
        }
        if (f0s.empty()) return 0.0;
        std::sort (f0s.begin(), f0s.end());
        return f0s[f0s.size() / 2];
    }

#define expect(...) expectAt (__LINE__, __VA_ARGS__)
#define expectEquals(a, ...) eqAt (__LINE__, a, __VA_ARGS__)
    void runTest() override
    {
        beginTest ("script: sentences, paragraphs and counts");
        {
            auto s = Script::parse ("Hello there. How are you? I am fine!\n\nSecond paragraph, with a comma. Dr. Smith arrived at 3.5 o'clock.\nThird line");
            expectEquals (s.counts.sentences, 6);
            expectEquals (s.counts.paragraphs, 3);
            expectEquals (s.counts.words, 22);   // "3.5" counts as two words: harmless for a count
            expectEquals (s.sentences[0].text, juce::String ("Hello there."));
            expectEquals (s.sentences[4].text, juce::String ("Dr. Smith arrived at 3.5 o'clock."));
            expectEquals (s.sentences[0].paragraph, 0);
            expectEquals (s.sentences[2].paragraph, 0);
            expectEquals (s.sentences[3].paragraph, 1);
            expectEquals (s.sentences[4].paragraph, 1);
            expectEquals (s.sentences[5].paragraph, 2);
            expectEquals (s.paragraphAt (0), 0);
            expectEquals (s.sentenceAt (22), 1);
            expectEquals (s.sentenceAt (100000), 5, "past the end maps to the last sentence");
        }

        beginTest ("script: empty, whitespace, punctuation-only, no terminator, other scripts");
        {
            for (auto t : { juce::String(), juce::String ("   \n\n \t"), juce::String ("... !!! ???"), juce::String ("-- , ;") })
            {
                auto s = Script::parse (t);
                expectEquals (s.counts.sentences, 0, "no speakable text: \"" + t + "\"");
                expectEquals (s.sentenceAt (0), -1);
                expectEquals (s.paragraphAt (0), -1);
            }
            expectEquals (Script::parse ("no terminator at all").counts.sentences, 1);
            expectEquals (Script::parse (juce::String (juce::CharPointer_UTF8 ("\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7\xd8\x9f \xd9\x83\xd9\x8a\xd9\x81 \xd8\xa7\xd9\x84\xd8\xad\xd8\xa7\xd9\x84\xd8\x9f"))).counts.sentences, 2, "Arabic question mark ends a sentence");
            expectEquals (Script::parse ("He said \"Stop.\" Then left.").counts.sentences, 2);
            expectEquals (Script::parse ("Wait... what? Really?!").counts.sentences, 3);
            juce::String big;
            for (int i = 0; i < 5000; ++i) big << "Sentence number " << i << ". ";
            expectEquals (Script::parse (big).counts.sentences, 5000);
        }

        beginTest ("settings are clamped and NaN is harmless");
        {
            SpeechSettings s; s.speed = 1.0e9f; s.pitch = -5; s.volume = std::nanf ("");
            auto c = s.clamped();
            expectEquals (c.speed, 400.0f); expectEquals (c.pitch, 0.0f); expectEquals (c.volume, 100.0f);
            expectEquals (PauseSettings { -1.0f, 99.0f }.clamped().sentence, 0.0f);
            expectEquals (PauseSettings { -1.0f, 99.0f }.clamped().paragraph, 10.0f);
        }

        beginTest ("voice list parsing");
        {
            const auto v = EspeakEngine::parseVoiceList ("Pty Language       Age/Gender VoiceName          File                 Other Languages\n"
                                                         " 5  en-us          --/M      English_(America)  gmw/en-US            (en 3)\n"
                                                         " 5  fr-fr          --/F      French_(France)    roa/fr               (fr 5)\n"
                                                         "garbage line\n\n");
            expectEquals ((int) v.size(), 2);
            if (v.size() == 2)
            {
                expectEquals (v[0].id, juce::String ("en-us"));
                expectEquals (v[0].name, juce::String ("English (America)"));
                expect (v[0].gender == SpeechVoice::Gender::male && v[1].gender == SpeechVoice::Gender::female);
            }
            expect (EspeakEngine::parseVoiceList ({}).empty());
        }

        beginTest ("renderer: pauses are exact, order is kept, progress is monotonic");
        {
            FakeEngine e;
            SpeechRenderer r (e);
            RenderJob job;
            job.script = Script::parse ("One two. Three four.\n\nFive six.");
            job.defaultVoice = "a";
            job.pauses = { 0.5f, 1.5f };
            std::atomic<bool> cancel { false };
            std::vector<float> prog;
            auto res = r.render (job, cancel, [&] (float p) { prog.push_back (p); });
            expect (res.ok(), res.error);
            expectEquals (res.synthesised, 3);
            expectEquals ((int) e.calls.size(), 3);
            expectEquals (e.calls[0], juce::String ("One two."));
            // lengths of the three pieces
            std::vector<int> len;
            for (auto& t : e.calls) len.push_back ((int) (22050.0 * 0.1 * (t.length() / 10.0 + 1.0)));
            const int expected = len[0] + len[1] + len[2] + (int) std::llround (0.5 * 22050.0) + (int) std::llround (1.5 * 22050.0);
            expectEquals (res.audio.getNumSamples(), expected);
            const int gap1 = len[0], gap2 = len[0] + (int) std::llround (0.5 * 22050.0) + len[1];
            expect (peakOf (res.audio, gap1, gap1 + (int) std::llround (0.5 * 22050.0)) < 1e-9f);
            expect (peakOf (res.audio, gap2, gap2 + (int) std::llround (1.5 * 22050.0)) < 1e-9f);
            expect (peakOf (res.audio, 0, len[0]) > 0.1f);
            expect (! prog.empty() && juce::approximatelyEqual (prog.back(), 1.0f));
            for (size_t i = 1; i < prog.size(); ++i) expect (prog[i] >= prog[i - 1]);
        }

        beginTest ("renderer: per-paragraph voices, cache reuse, targeted re-speaking");
        {
            FakeEngine e;
            SpeechRenderer r (e);
            RenderJob job;
            job.script = Script::parse ("Alpha one.\n\nBravo two.\n\nCharlie three.");
            job.defaultVoice = "a";
            job.paragraphVoices[1] = "b";
            std::atomic<bool> cancel { false };
            auto first = r.render (job, cancel);
            expect (first.ok());
            expectEquals (e.voicesUsed[0], juce::String ("a"));
            expectEquals (e.voicesUsed[1], juce::String ("b"));
            expectEquals (e.voicesUsed[2], juce::String ("a"));

            e.calls.clear();
            auto again = r.render (job, cancel);
            expectEquals (again.reused, 3); expectEquals (again.synthesised, 0);
            expectEquals ((int) e.calls.size(), 0);
            expectEquals (again.audio.getNumSamples(), first.audio.getNumSamples());

            job.pauses.sentence = 2.0f; job.pauses.paragraph = 0.1f;      // pauses never need re-speaking
            auto pauseChange = r.render (job, cancel);
            expectEquals ((int) e.calls.size(), 0);
            expect (pauseChange.audio.getNumSamples() != first.audio.getNumSamples());

            job.paragraphVoices[1] = "a";                                  // only that paragraph is re-spoken
            auto voiceChange = r.render (job, cancel);
            expectEquals (voiceChange.synthesised, 1);
            expectEquals (e.calls[0], juce::String ("Bravo two."));

            e.calls.clear();
            job.speech.speed = 300.0f;                                     // a setting change invalidates everything
            auto speed = r.render (job, cancel);
            expectEquals (speed.synthesised, 3);
            expect (speed.audio.getNumSamples() < voiceChange.audio.getNumSamples());
        }

        beginTest ("renderer: errors, empty script, unavailable engine, mixed sample rates, cancel");
        {
            std::atomic<bool> cancel { false };
            FakeEngine e;
            SpeechRenderer r (e);
            RenderJob job;
            job.script = Script::parse ("   ");
            expect (r.render (job, cancel).error.containsIgnoreCase ("empty"));

            job.script = Script::parse ("First one. Second one. Third one.");
            e.failOn = 1;
            auto res = r.render (job, cancel);
            expect (! res.ok() && res.error.contains ("sentence 2") && res.error.contains ("boom"), res.error);

            FakeEngine gone; gone.available = false;
            SpeechRenderer r2 (gone);
            expect (r2.render (job, cancel).error.contains ("missing"));

            // the engine reporting different rates from call to call is joined at the first rate
            struct Mixed : FakeEngine
            {
                mutable int n = 0;
                SynthResult synthesize (const juce::String& t, const juce::String& v, const SpeechSettings& s, const std::atomic<bool>& c) const override
                { const_cast<Mixed*> (this)->rate = (n++ % 2) ? 11025.0 : 22050.0; return FakeEngine::synthesize (t, v, s, c); }
            } mixed;
            SpeechRenderer r3 (mixed);
            auto mx = r3.render (job, cancel);
            expect (mx.ok() && juce::approximatelyEqual (mx.sampleRate, 22050.0));

            FakeEngine e4;
            SpeechRenderer r4 (e4);
            cancel = true;
            auto cres = r4.render (job, cancel);
            expect (cres.cancelled && ! cres.ok());
            expectEquals ((int) e4.calls.size(), 0, "nothing is spoken once cancelled");

            cancel = false;
            FakeEngine e5; e5.cancelWhenCalled = &cancel;
            SpeechRenderer r5 (e5);
            auto mid = r5.render (job, cancel);
            expect (mid.cancelled, "cancelling during the first sentence stops the job");
        }

        // ---- the real engine -------------------------------------------------------------------------------------
        EspeakEngine real;
        if (! real.isAvailable())
        {
            beginTest ("eSpeak NG: not installed here, real-engine tests skipped");
            logMessage ("SKIPPED: " + real.unavailableReason());
            expect (real.unavailableReason().isNotEmpty());
            expect (! real.synthesize ("hello", "en", {}, std::atomic<bool> { false }).ok());
            return;
        }
        logMessage ("Using " + real.version() + " at " + real.executable().getFullPathName());

        beginTest ("eSpeak NG: finds voices, including English with a gender");
        {
            const auto v = real.voices();
            expect (v.size() > 20);
            bool en = false;
            for (auto& x : v) en = en || x.language.startsWith ("en");
            expect (en);
        }

        beginTest ("eSpeak NG: real speech comes out, audible, 22 kHz-ish, not clipped");
        {
            std::atomic<bool> cancel { false };
            auto r = real.synthesize ("Hello world. This is a test of the offline voice.", "en-us", {}, cancel);
            expect (r.ok(), r.error);
            expect (r.sampleRate >= 16000.0);
            expect (r.audio.getNumSamples() > r.sampleRate * 1.5 && r.audio.getNumSamples() < r.sampleRate * 8.0);
            const float peak = r.audio.getMagnitude (0, r.audio.getNumSamples());
            expect (peak > 0.1f && peak <= 1.0f, juce::String (peak));
        }

        beginTest ("eSpeak NG: speed, volume and pitch each really change the audio");
        {
            std::atomic<bool> cancel { false };
            const juce::String t = "The quick brown fox jumps over the lazy dog.";
            SpeechSettings slow, fast; slow.speed = 100.0f; fast.speed = 300.0f;
            auto a = real.synthesize (t, "en-us", slow, cancel), b = real.synthesize (t, "en-us", fast, cancel);
            expect (a.ok() && b.ok());
            expect (a.audio.getNumSamples() > 2.0 * b.audio.getNumSamples(), juce::String (a.audio.getNumSamples()) + " vs " + juce::String (b.audio.getNumSamples()));

            SpeechSettings quiet, loud; quiet.volume = 40.0f; loud.volume = 160.0f;
            auto q = real.synthesize (t, "en-us", quiet, cancel), l = real.synthesize (t, "en-us", loud, cancel);
            const float pq = q.audio.getMagnitude (0, q.audio.getNumSamples()), pl = l.audio.getMagnitude (0, l.audio.getNumSamples());
            expect (pl > 1.8f * pq, juce::String (pq) + " vs " + juce::String (pl));

            SpeechSettings low, high; low.pitch = 15.0f; high.pitch = 85.0f;
            auto lo = real.synthesize ("Ahhhh ohhhh ahhhh ohhhh.", "en-us", low, cancel), hi = real.synthesize ("Ahhhh ohhhh ahhhh ohhhh.", "en-us", high, cancel);
            const double f0lo = meanF0 (lo.audio, lo.sampleRate), f0hi = meanF0 (hi.audio, hi.sampleRate);
            logMessage ("f0 low pitch " + juce::String (f0lo, 1) + " Hz, high pitch " + juce::String (f0hi, 1) + " Hz");
            expect (f0lo > 0 && f0hi > 1.3 * f0lo);
        }

        beginTest ("eSpeak NG: other languages, female variant, unicode, quotes and hostile text");
        {
            std::atomic<bool> cancel { false };
            auto m = real.synthesize ("Hello again, how are you today?", "en-us+m3", {}, cancel);
            auto f = real.synthesize ("Hello again, how are you today?", "en-us+f3", {}, cancel);
            expect (m.ok() && f.ok());
            expect (meanF0 (f.audio, f.sampleRate) > meanF0 (m.audio, m.sampleRate), "the female variant is higher");
            for (auto& t : { juce::String ("Bonjour, comment allez-vous?"), juce::String ("He said \"stop\" & 'go' <now> $HOME `ls` ; rm -rf /"),
                             juce::String (juce::CharPointer_UTF8 ("caf\xc3\xa9 na\xc3\xafve")), juce::String ("1234567890") })
            {
                auto r = real.synthesize (t, t.startsWith ("Bonjour") ? "fr" : "en", {}, cancel);
                expect (r.ok(), t + " -> " + r.error);
            }
            auto ar = real.synthesize (juce::String (juce::CharPointer_UTF8 ("\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 \xd8\xa8\xd9\x83\xd9\x85")), "ar", {}, cancel);
            expect (ar.ok(), ar.error);
            auto bad = real.synthesize ("hello", "no-such-voice-xyz", {}, cancel);
            expect (! bad.ok() || bad.audio.getNumSamples() > 0);   // eSpeak may fall back; it must never crash
            expect (! real.synthesize ("   ", "en", {}, cancel).ok());
        }

        beginTest ("eSpeak NG: cancel stops a long job quickly, temp files are removed");
        {
            std::atomic<bool> cancel { false };
            juce::String longText;
            for (int i = 0; i < 4000; ++i) longText << "This sentence goes on and on. ";
            std::thread t ([&] { juce::Thread::sleep (300); cancel = true; });
            const auto start = juce::Time::getMillisecondCounter();
            auto r = real.synthesize (longText, "en-us", {}, cancel);
            const auto took = juce::Time::getMillisecondCounter() - start;
            t.join();
            expect (r.cancelled || r.ok());
            expect (took < 4000, juce::String ((int) took) + " ms");
            int left = 0;
            for (auto& f : juce::File::getSpecialLocation (juce::File::tempDirectory).findChildFiles (juce::File::findDirectories, false, "amm-tts-*"))
                { ++left; juce::ignoreUnused (f); }
            expectEquals (left, 0, "no temporary folders are left behind");
        }

        beginTest ("eSpeak NG through the renderer: a whole script becomes one clip");
        {
            SpeechRenderer r (real);
            RenderJob job;
            job.script = Script::parse ("First sentence here. Second one follows.\n\nA new paragraph begins.");
            job.defaultVoice = "en-us";
            job.pauses = { 0.4f, 1.0f };
            std::atomic<bool> cancel { false };
            auto res = r.render (job, cancel);
            expect (res.ok(), res.error);
            job.pauses = { 0.0f, 0.0f };
            auto tight = r.render (job, cancel);
            expectEquals (tight.synthesised, 0, "pauses alone reuse the spoken sentences");
            const double extra = (res.audio.getNumSamples() - tight.audio.getNumSamples()) / res.sampleRate;
            expect (std::abs (extra - 1.4) < 0.01, juce::String (extra));
        }
    }
};
static SpeechTests speechTests;
