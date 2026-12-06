#include "PitchFormantShifter.h"

namespace amm
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr int bins = PitchFormantShifter::fftSize / 2 + 1;
}

PitchFormantShifter::PitchFormantShifter()
{
    inFifo.assign ((size_t) fftSize, 0.0f);
    outFifo.assign ((size_t) stepSize, 0.0f);
    outputAccum.assign ((size_t) fftSize * 2, 0.0f);
    window.resize ((size_t) fftSize);
    for (int k = 0; k < fftSize; ++k)
        window[(size_t) k] = (float) (-0.5 * std::cos (2.0 * pi * k / fftSize) + 0.5);

    for (auto* v : { &lastPhase, &sumPhase, &anaMagn, &anaFreq, &synMagn, &synFreq, &envelope, &power })
        v->assign ((size_t) bins, 0.0);
    prefix.assign ((size_t) bins + 1, 0.0);
    work.assign ((size_t) fftSize, {});
    spectrum.assign ((size_t) fftSize, {});
}

void PitchFormantShifter::prepare (double sr)
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    reset();
}

void PitchFormantShifter::reset()
{
    std::fill (inFifo.begin(), inFifo.end(), 0.0f);
    std::fill (outFifo.begin(), outFifo.end(), 0.0f);
    std::fill (outputAccum.begin(), outputAccum.end(), 0.0f);
    std::fill (lastPhase.begin(), lastPhase.end(), 0.0);
    std::fill (sumPhase.begin(), sumPhase.end(), 0.0);
    rover = latencySamples;
}

void PitchFormantShifter::setRatios (float p, float f)
{
    pitchRatio = juce::jlimit (0.25f, 4.0f, p);
    formantRatio = juce::jlimit (0.25f, 4.0f, f);
}

bool PitchFormantShifter::isNeutral() const noexcept
{
    return std::abs (pitchRatio - 1.0f) < 1.0e-4f && std::abs (formantRatio - 1.0f) < 1.0e-4f;
}

void PitchFormantShifter::process (const float* in, float* out, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        inFifo[(size_t) rover] = in[i];
        out[i] = outFifo[(size_t) (rover - latencySamples)];
        if (++rover >= fftSize)
        {
            rover = latencySamples;
            processFrame();
        }
    }
}

void PitchFormantShifter::processFrame()
{
    const double freqPerBin = sampleRate / fftSize;
    const double expct = 2.0 * pi * stepSize / fftSize;

    for (int k = 0; k < fftSize; ++k)
        work[(size_t) k] = { inFifo[(size_t) k] * window[(size_t) k], 0.0f };
    fft.perform (work.data(), spectrum.data(), false);

    // ---- analysis: true frequency of every bin from the phase advance between frames
    for (int k = 0; k < bins; ++k)
    {
        const double re = spectrum[(size_t) k].real(), im = spectrum[(size_t) k].imag();
        const double magn = 2.0 * std::sqrt (re * re + im * im);
        const double phase = std::atan2 (im, re);

        double tmp = phase - lastPhase[(size_t) k];
        lastPhase[(size_t) k] = phase;
        tmp -= k * expct;
        long qpd = (long) (tmp / pi);
        qpd += qpd >= 0 ? (qpd & 1) : -(qpd & 1);
        tmp -= pi * (double) qpd;
        tmp = overlap * tmp / (2.0 * pi);
        anaMagn[(size_t) k] = magn;
        anaFreq[(size_t) k] = k * freqPerBin + tmp * freqPerBin;
    }

    // ---- spectral envelope = smoothed magnitude (power domain), about +-260 Hz wide
    const int halfWidth = juce::jmax (2, (int) std::lround (260.0 / freqPerBin));
    prefix[0] = 0.0;
    for (int k = 0; k < bins; ++k)
    {
        power[(size_t) k] = anaMagn[(size_t) k] * anaMagn[(size_t) k];
        prefix[(size_t) k + 1] = prefix[(size_t) k] + power[(size_t) k];
    }
    for (int k = 0; k < bins; ++k)
    {
        const int lo = juce::jmax (0, k - halfWidth), hi = juce::jmin (bins - 1, k + halfWidth);
        envelope[(size_t) k] = std::sqrt ((prefix[(size_t) hi + 1] - prefix[(size_t) lo]) / (double) (hi - lo + 1)) + 1.0e-9;
    }

    // ---- shift the fine structure (harmonics) by the pitch ratio
    std::fill (synMagn.begin(), synMagn.end(), 0.0);
    std::fill (synFreq.begin(), synFreq.end(), 0.0);
    for (int k = 0; k < bins; ++k)
    {
        const int index = (int) (k * (double) pitchRatio);
        if (index < bins)
        {
            synMagn[(size_t) index] += anaMagn[(size_t) k] / envelope[(size_t) k];
            synFreq[(size_t) index] = anaFreq[(size_t) k] * pitchRatio;
        }
    }

    // ---- re-apply the envelope, moved by the formant ratio, then synthesise
    for (int k = 0; k < bins; ++k)
    {
        const double src = k / (double) formantRatio;
        double env = 1.0e-9;
        if (src < bins - 1)
        {
            const int i0 = (int) src;
            const double fr = src - i0;
            env = envelope[(size_t) i0] * (1.0 - fr) + envelope[(size_t) i0 + 1] * fr;
        }
        const double magn = synMagn[(size_t) k] * env;

        double tmp = synFreq[(size_t) k];
        tmp -= k * freqPerBin;
        tmp /= freqPerBin;
        tmp = 2.0 * pi * tmp / overlap;
        tmp += k * expct;
        sumPhase[(size_t) k] += tmp;
        const double phase = sumPhase[(size_t) k];
        spectrum[(size_t) k] = { (float) (magn * std::cos (phase)), (float) (magn * std::sin (phase)) };
    }
    for (int k = bins; k < fftSize; ++k)
        spectrum[(size_t) k] = {};

    fft.perform (spectrum.data(), work.data(), true);   // JUCE scales the inverse by 1/N

    for (int k = 0; k < fftSize; ++k)
        outputAccum[(size_t) k] += 4.0f * window[(size_t) k] * work[(size_t) k].real() / (float) overlap;

    std::copy (outputAccum.begin(), outputAccum.begin() + stepSize, outFifo.begin());
    std::move (outputAccum.begin() + stepSize, outputAccum.begin() + stepSize + fftSize, outputAccum.begin());
    std::fill (outputAccum.begin() + fftSize, outputAccum.end(), 0.0f);
    std::move (inFifo.begin() + stepSize, inFifo.begin() + stepSize + latencySamples, inFifo.begin());
}
}
