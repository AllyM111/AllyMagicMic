#include <juce_core/juce_core.h>
#include "Speech/PiperEngine.h"

using namespace amm;

namespace
{
struct PiperTests : public juce::UnitTest
{
    PiperTests() : juce::UnitTest ("Piper voices", "AllyMagicMic") {}

    static void makeVoice (const juce::File& voices, const juce::String& folder, const juce::String& model)
    {
        auto d = voices.getChildFile (folder).getChildFile (folder);      // archives unpack to <name>/<name>/
        d.getChildFile ("espeak-ng-data").createDirectory();
        d.getChildFile (model + ".onnx").replaceWithText ("x");
        d.getChildFile ("tokens.txt").replaceWithText ("x");
    }

    void runTest() override
    {
        beginTest ("voice names, languages and genders are described");
        {
            const auto amy = PiperEngine::describe ("vits-piper-en_US-amy-low", "en_US-amy-low");
            expectEquals (amy.id, juce::String ("piper:vits-piper-en_US-amy-low"));
            expectEquals (amy.name, juce::String ("Amy (en-US, low)"));
            expectEquals (amy.language, juce::String ("en-us"));
            expect (amy.gender == SpeechVoice::Gender::female);
            expect (PiperEngine::describe ("r", "en_US-ryan-medium").gender == SpeechVoice::Gender::male);
            expect (PiperEngine::describe ("x", "en_US-zzz-low").gender == SpeechVoice::Gender::unknown);
        }

        beginTest ("speed maps to a sane length scale");
        {
            expectEquals (PiperEngine::lengthScaleForSpeed (160.0f), 1.0f);
            expect (PiperEngine::lengthScaleForSpeed (320.0f) < 1.0f);
            expect (PiperEngine::lengthScaleForSpeed (80.0f) > 1.0f);
            expect (PiperEngine::lengthScaleForSpeed (std::nanf ("")) == 1.0f);
            expect (PiperEngine::lengthScaleForSpeed (1.0e9f) >= 0.4f);
        }

        beginTest ("a missing or empty Piper folder is reported, not hidden");
        {
            const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-piper-" + juce::Uuid().toString());
            PiperEngine none (root.getChildFile ("nope"));
            expect (! none.isAvailable());
            expect (none.unavailableReason().isNotEmpty());
            root.getChildFile ("piper").createDirectory();
            root.getChildFile ("piper").getChildFile ("sherpa-onnx-offline-tts.exe").replaceWithText ("x");
            root.getChildFile ("piper").getChildFile ("sherpa-onnx-offline-tts").replaceWithText ("x");
            PiperEngine noVoices (root.getChildFile ("piper"));
            expect (! noVoices.isAvailable());
            expect (noVoices.unavailableReason().contains ("voice"), noVoices.unavailableReason());
            root.deleteRecursively();
        }

        beginTest ("voice folders are discovered, including nested archive folders, and routed by id");
        {
            const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-piper-" + juce::Uuid().toString());
            const auto piper = root.getChildFile ("piper");
            piper.createDirectory();
            piper.getChildFile ("sherpa-onnx-offline-tts.exe").replaceWithText ("x");
            piper.getChildFile ("sherpa-onnx-offline-tts").replaceWithText ("x");
            makeVoice (piper.getChildFile ("voices"), "vits-piper-en_US-amy-low", "en_US-amy-low");
            makeVoice (piper.getChildFile ("voices"), "vits-piper-en_US-ryan-low", "en_US-ryan-low");
            piper.getChildFile ("voices").getChildFile ("broken").createDirectory();      // no model: ignored

            PiperEngine e (piper);
            expect (e.isAvailable(), e.unavailableReason());
            expectEquals ((int) e.voices().size(), 2);

            CombinedSpeechEngine both (root.getChildFile ("no-espeak"), piper);
            expect (both.isAvailable());
            const auto v = both.voices();
            expectEquals ((int) v.size(), 2);
            for (const auto& one : v) expect (PiperEngine::isPiperVoice (one.id), "only Piper voices are listed when Piper is installed");
            expectEquals (both.styledVoiceId ("piper:x", 1), juce::String ("piper:x"));
            expectEquals (both.engineName(), juce::String ("Piper"));
            root.deleteRecursively();
        }

        beginTest ("with neither engine the reason mentions both");
        {
            const auto none = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-none-" + juce::Uuid().toString());
            CombinedSpeechEngine c (none.getChildFile ("e"), none.getChildFile ("p"));
            expect (! c.isAvailable());
            expect (c.unavailableReason().contains ("eSpeak") && c.unavailableReason().contains ("Piper"));
            std::atomic<bool> cancel { false };
            expect (! c.synthesize ("hello", "piper:x", {}, cancel).ok());
        }
    }
};
static PiperTests piperTests;
}
