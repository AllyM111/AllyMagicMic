#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <optional>

namespace amm
{
/** A mono clip held in memory. */
struct AudioClip
{
    juce::AudioBuffer<float> audio;   // 1 channel
    double sampleRate = 44100.0;
    juce::String name;                // display name, without extension

    int numSamples() const noexcept { return audio.getNumSamples(); }
    double seconds() const noexcept { return sampleRate > 0 ? numSamples() / sampleRate : 0.0; }
};

struct LoadResult
{
    std::optional<AudioClip> clip;
    juce::String error;               // user-facing reason when clip is empty
};

namespace clipio
{
constexpr double maxSeconds = 30.0 * 60.0;   // memory guard: 30 minutes of mono float audio ~ 330 MB at 48 kHz

/** Reads a WAV (also AIFF/FLAC/OGG that JUCE can decode) and mixes it down to mono. Never throws. */
LoadResult load (const juce::File&);

/** Writes mono audio as a WAV. Written to a temporary file and moved into place, so a failed export never leaves a
    half-written file under the chosen name. bitsPerSample: 16 or 24. */
juce::Result writeWav (const juce::File&, const juce::AudioBuffer<float>& mono, double sampleRate, int bitsPerSample = 24);

/** True when `file` has an extension that writeAudio() understands (.wav, or .mp3 when the LAME library is present). */
bool canWriteFormat (const juce::File&);

/** Saves by file extension: ".mp3" -> MP3 at `mp3Kbps` (needs the LAME library; fails with a clear message otherwise),
    anything else -> 24-bit WAV. Same temp-file-then-move safety as writeWav. */
juce::Result writeAudio (const juce::File&, const juce::AudioBuffer<float>& mono, double sampleRate, int mp3Kbps = 192);

/** The file-chooser pattern for export dialogs: "*.wav;*.mp3" when MP3 is available, otherwise "*.wav". */
juce::String exportPattern();

/** `file` with its extension forced to .wav or .mp3 (an unknown or missing extension becomes .wav; .mp3 is kept only
    when MP3 is available). */
juce::File withExportExtension (const juce::File&);

/** The one-line note under the export buttons: says whether MP3 is available and at what bit rate. */
juce::String mp3NoteText (int kbps);

/** "my voice 2026-11-21 12-30-05.wav"-style unique file name in `dir`. */
juce::File uniqueFile (const juce::File& dir, const juce::String& baseName, const juce::String& extension = ".wav");

/** Replaces characters that Windows does not allow in file names. */
juce::String safeName (const juce::String&);
}
}
