#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace amm
{
struct ScriptSentence
{
    juce::String text;
    int paragraph = 0;        // index among non-empty paragraphs
    int begin = 0, end = 0;   // character range in the original text
};

struct ScriptCounts { int words = 0, sentences = 0, paragraphs = 0, characters = 0; };

/** A script split into paragraphs (separated by blank lines or line breaks) and sentences. */
struct Script
{
    std::vector<ScriptSentence> sentences;
    int numParagraphs = 0;
    ScriptCounts counts;

    static Script parse (const juce::String& text);

    /** Index of the sentence containing character `pos` (or the nearest one); -1 for an empty script. */
    int sentenceAt (int pos) const;
    int paragraphAt (int pos) const;
};

/** Pauses inserted after sentences and between paragraphs (seconds). */
struct PauseSettings
{
    float sentence = 0.35f;
    float paragraph = 0.9f;
    PauseSettings clamped() const noexcept;
};
}
