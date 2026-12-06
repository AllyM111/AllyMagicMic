#pragma once
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <vector>

namespace amm
{
/** Phase-vocoder pitch shifter with an independent formant control, mono, streaming.

    - pitch ratio  : 2^(semitones/12). Changes the fundamental frequency of the voice.
    - formant ratio: moves the spectral envelope (the "size of the vocal tract") separately from the pitch, so a voice
                     can go lower without just sounding slowed down, or "bigger" by also lowering the formants.

    The formant envelope is estimated by smoothing the magnitude spectrum, which is a pragmatic method: it works well
    for speech but is not a studio-grade vocoder (see Documentation/STATUS.md for known artefacts).
    Algorithm family: Bernsee-style STFT phase vocoder, FFT 2048, 4x overlap. Latency is `latencySamples`. */
class PitchFormantShifter
{
public:
    static constexpr int fftOrder = 11;
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int overlap = 4;
    static constexpr int stepSize = fftSize / overlap;
    static constexpr int latencySamples = fftSize - stepSize;

    PitchFormantShifter();

    void prepare (double sampleRate);
    void reset();
    void setRatios (float pitchRatio, float formantRatio);

    /** True when both ratios are 1 and the shifter would be a pure delay. */
    bool isNeutral() const noexcept;

    /** Streaming: output sample i corresponds to input sample i - latencySamples. In and out may be the same pointer. */
    void process (const float* in, float* out, int numSamples);

    static float semitonesToRatio (float semitones) noexcept { return std::pow (2.0f, semitones / 12.0f); }

private:
    void processFrame();

    juce::dsp::FFT fft { fftOrder };
    double sampleRate = 44100.0;
    float pitchRatio = 1.0f, formantRatio = 1.0f;

    std::vector<float> inFifo, outFifo, outputAccum, window;
    std::vector<double> lastPhase, sumPhase, anaMagn, anaFreq, synMagn, synFreq, envelope, power, prefix;
    std::vector<std::complex<float>> work, spectrum;
    int rover = latencySamples;
};
}
