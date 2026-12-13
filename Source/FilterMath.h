#pragma once

#include <cmath>
#include <complex>
#include <juce_core/juce_core.h>

// Shared by the audio code and the on-screen filter curve, so the curve you see
// is calculated the same way as the filter you hear.
namespace FilterMath
{
    // Same order as the "Filter Type" choices in the processor.
    enum Type { lowPass = 0, highPass = 1, bandPass = 2 };

    // The Emphasis knob (0..1) is turned into the filter's Q value here.
    // 0 gives 0.707 (a flat, standard 12 dB/octave filter); 1 gives roughly 9.9 (a strong peak).
    inline float resonanceToQ (float resonance)
    {
        return 0.7071f * std::pow (14.0f, resonance);
    }

    // The filter must stay below half the sample rate, so keep the cutoff safely under it.
    inline float clampCutoff (float cutoffHz, double sampleRate)
    {
        return juce::jlimit (20.0f, (float) (sampleRate * 0.45), cutoffHz);
    }

    // Linear gain of the filter at freqHz. This is the transfer function of the
    // state-variable filter, with the frequency warping JUCE's filter uses.
    // The band-pass is the 0 dB version (peak gain of 1 at the cutoff).
    inline float magnitudeAt (int type, float freqHz, float cutoffHz, float q, double sampleRate)
    {
        const double pi = juce::MathConstants<double>::pi;
        const double w = std::tan (pi * freqHz / sampleRate) / std::tan (pi * cutoffHz / sampleRate);

        const double re = 1.0 - w * w;
        const double im = w / q;
        const double denominator = std::sqrt (re * re + im * im);

        switch (type)
        {
            case highPass: return (float) ((w * w) / denominator);
            case bandPass: return (float) ((w / q) / denominator);
            default:       return (float) (1.0 / denominator);
        }
    }
    // The same for the Ladder circuit (Circuits.h), with its saturation left out (as for quiet notes).
    // Each stage is a one-pole low-pass G; the fourth stage feeds back by k, and the outputs are mixed from the
    // stages. outputGain is the level the ladder gives that output. The ladder runs at twice the sample rate.
    inline float ladderMagnitudeAt (int type, bool steep, float freqHz, float cutoffHz, float k, float outputGain, double sampleRate)
    {
        const double pi = juce::MathConstants<double>::pi;
        const double rate = sampleRate * 2.0;
        const double w = std::tan (pi * freqHz / rate) / std::tan (pi * juce::jlimit (10.0, sampleRate * 0.45, (double) cutoffHz) / rate);
        const std::complex<double> G = 1.0 / std::complex<double> (1.0, w);
        const auto G2 = G * G, G4 = G2 * G2;
        const auto u = 1.0 / (1.0 + (double) k * G4);
        const auto one = std::complex<double> (1.0, 0.0);

        std::complex<double> out;
        switch (type)
        {
            case highPass: out = steep ? (one - G) * (one - G) * (one - G) * (one - G) : (one - G) * (one - G); break;
            case bandPass: out = steep ? 4.0 * G2 * (one - G) * (one - G) : 2.0 * G * (one - G); break;
            default:       out = steep ? G4 : G2; break;
        }
        return (float) (std::abs (out * u) * (double) outputGain);
    }

    // The same for the diode ladder (Circuits.h): four stages that load each other by `coupling`, the fourth feeding
    // back by k, with the stages tuned cutoffScale times the knob. Solves the four stages' equations at this frequency.
    inline float diodeMagnitudeAt (int type, bool steep, float freqHz, float cutoffHz, float k, float outputGain,
                                   float coupling, float cutoffScale, double sampleRate)
    {
        using C = std::complex<double>;
        const double pi = juce::MathConstants<double>::pi;
        const double rate = sampleRate * 2.0;
        const double stageHz = juce::jmin ((double) cutoffHz * cutoffScale, sampleRate * 0.9);
        const double w = std::tan (pi * juce::jmin ((double) freqHz, sampleRate * 0.49) / rate) / std::tan (pi * stageHz / rate);
        const double cpl = coupling;

        // (jw - A + k b e4) y = b, for an input of 1.
        C m[4][5] {
            { C (1.0 + cpl, w), C (-cpl, 0.0), C (0.0, 0.0), C (k, 0.0), C (1.0, 0.0) },
            { C (-1.0, 0.0), C (1.0 + cpl, w), C (-cpl, 0.0), C (0.0, 0.0), C (0.0, 0.0) },
            { C (0.0, 0.0), C (-1.0, 0.0), C (1.0 + cpl, w), C (-cpl, 0.0), C (0.0, 0.0) },
            { C (0.0, 0.0), C (0.0, 0.0), C (-1.0, 0.0), C (1.0, w), C (0.0, 0.0) },
        };
        for (int col = 0; col < 4; ++col)
            for (int row = col + 1; row < 4; ++row)
            {
                const C f = m[row][col] / m[col][col];
                for (int j = col; j < 5; ++j)
                    m[row][j] -= f * m[col][j];
            }
        C y[4];
        for (int row = 3; row >= 0; --row)
        {
            C sum = m[row][4];
            for (int j = row + 1; j < 4; ++j)
                sum -= m[row][j] * y[j];
            y[row] = sum / m[row][row];
        }
        const C u = 1.0 - (double) k * y[3];
        C out;
        switch (type)
        {
            case highPass: out = u - (steep ? y[3] : y[1]); break;
            case bandPass: out = steep ? y[0] - y[3] : y[0] - y[1]; break;
            default:       out = steep ? y[3] : y[1]; break;
        }
        return (float) (std::abs (out) * (double) outputGain);
    }
}
