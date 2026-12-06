#include "Script.h"

namespace amm
{
PauseSettings PauseSettings::clamped() const noexcept
{
    return { juce::jlimit (0.0f, 5.0f, std::isfinite (sentence) ? sentence : 0.35f),
             juce::jlimit (0.0f, 10.0f, std::isfinite (paragraph) ? paragraph : 0.9f) };
}

static bool isTerminator (juce::juce_wchar c)
{
    return c == '.' || c == '!' || c == '?' || c == 0x2026 /* … */ || c == 0x061F /* ؟ */ || c == 0x06D4 /* ۔ */
        || c == 0x3002 /* 。 */ || c == 0xFF01 || c == 0xFF1F;
}

static bool isAbbreviation (const juce::String& before)
{
    // the word that ends right before a '.', e.g. "Dr" in "Dr. Smith"
    static const char* abbreviations[] = { "mr", "mrs", "ms", "dr", "prof", "sr", "jr", "st", "vs", "etc", "e.g", "i.e", "no" };
    const auto word = before.trimEnd().fromLastOccurrenceOf (" ", false, false).fromLastOccurrenceOf ("\n", false, false)
                          .toLowerCase().trimCharactersAtStart ("\"'([");
    for (auto* a : abbreviations)
        if (word == a)
            return true;
    return word.length() == 1 && juce::CharacterFunctions::isLetter (word[0]);   // an initial: "J. Smith"
}

/** Letters and digits of any script. JUCE's isLetter() only knows Latin in some C libraries, so everything above ASCII that is not
    whitespace or general punctuation (U+2000..U+206F, CJK punctuation) counts as part of a word: Arabic, Hebrew, Cyrillic, CJK... */
static bool isWordChar (juce::juce_wchar c)
{
    if (c < 128)
        return juce::CharacterFunctions::isLetterOrDigit (c);
    if (juce::CharacterFunctions::isWhitespace (c) || isTerminator (c) || (c >= 0x2000 && c <= 0x206F) || (c >= 0x3000 && c <= 0x303F)
        || c == 0x060C /* Arabic comma */ || c == 0x061B /* Arabic semicolon */ || c == 0x00A0 || (c >= 0x00A1 && c <= 0x00BF && c != 0x00AA && c != 0x00B5 && c != 0x00BA))
        return false;
    return true;
}

static int countWords (const juce::String& s)
{
    int n = 0;
    bool in = false;
    for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p)
    {
        const bool w = isWordChar (*p);
        if (w && ! in) ++n;
        in = w || (in && (*p == '\'' || *p == 0x2019 || *p == '-'));
    }
    return n;
}

Script Script::parse (const juce::String& text)
{
    Script s;
    s.counts.characters = text.length();
    s.counts.words = countWords (text);

    const int n = text.length();
    int paragraph = -1;
    bool newParagraph = true;
    int i = 0;
    while (i < n)
    {
        // skip whitespace; a line break ends the paragraph
        while (i < n && juce::CharacterFunctions::isWhitespace (text[i]))
        {
            if (text[i] == '\n' || text[i] == '\r') newParagraph = true;
            ++i;
        }
        if (i >= n) break;
        const int start = i;
        int j = i;
        while (j < n)
        {
            const auto c = text[j];
            if (c == '\n' || c == '\r') break;
            if (isTerminator (c))
            {
                int k = j;
                while (k + 1 < n && (isTerminator (text[k + 1]) || text[k + 1] == '"' || text[k + 1] == '\'' || text[k + 1] == ')' || text[k + 1] == 0x201D))
                    ++k;
                const bool atEnd = k + 1 >= n || juce::CharacterFunctions::isWhitespace (text[k + 1]);
                // digits such as 3.5 do not end a sentence; abbreviations do not either
                if (atEnd && ! (c == '.' && k == j && isAbbreviation (text.substring (start, j))))
                {
                    j = k + 1;
                    break;
                }
                j = k;
            }
            ++j;
        }
        const auto piece = text.substring (start, j).trim();
        if (countWords (piece) > 0)
        {
            if (newParagraph) { ++paragraph; newParagraph = false; }
            s.sentences.push_back ({ piece, paragraph, start, j });
        }
        i = juce::jmax (j, start + 1);
    }
    s.numParagraphs = paragraph + 1;
    s.counts.sentences = (int) s.sentences.size();
    s.counts.paragraphs = s.numParagraphs;
    return s;
}

int Script::sentenceAt (int pos) const
{
    if (sentences.empty())
        return -1;
    for (size_t i = 0; i < sentences.size(); ++i)
        if (pos < sentences[i].end)
            return (int) i;
    return (int) sentences.size() - 1;
}

int Script::paragraphAt (int pos) const
{
    const int i = sentenceAt (pos);
    return i < 0 ? -1 : sentences[(size_t) i].paragraph;
}
}
