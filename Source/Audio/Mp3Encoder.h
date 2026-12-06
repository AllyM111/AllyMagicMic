#pragma once
#include <juce_audio_formats/juce_audio_formats.h>

namespace amm
{
/** MP3 export through LAME.

    LAME is LGPL. It is NOT linked into the app: it is loaded at run time from a separate library file
    (libmp3lame.dll on Windows, libmp3lame.so.0 on Linux), so the user can replace it and the app's own licence is not
    affected. If the library cannot be found, MP3 export is simply unavailable and WAV keeps working. */
namespace mp3
{
constexpr int defaultKbps = 192;

/** Where the library is looked for, first match wins: AMM_LAME_PATH (a file), then next to the program
    (`libmp3lame.dll`, `lame/libmp3lame.dll`, `lame_enc.dll`), then the system library path. */
juce::StringArray searchCandidates();

/** Test hooks: search only these paths (an empty list means "nothing found"), then go back to the normal search. */
void useLibraryCandidatesForTesting (const juce::StringArray& only);
void restoreDefaultLibrarySearch();

/** True when the LAME library was found and loaded. The result is cached after the first call. */
bool available();

/** Version text from the loaded library, e.g. "3.100"; empty when unavailable. */
juce::String libraryVersion();

/** Why MP3 is unavailable (user-facing, includes where it looked). Empty when available(). */
juce::String unavailableReason();

/** Writes mono audio as a constant-bit-rate MP3. Same safety as clipio::writeWav: encoded to a temporary file in the
    target folder and moved into place, so a failure never leaves a half-written file under the chosen name.
    Sample rates MP3 does not support are converted to 44.1 kHz first. kbps: 64..320. */
juce::Result write (const juce::File& target, const juce::AudioBuffer<float>& mono, double sampleRate, int kbps = defaultKbps);
}
}
