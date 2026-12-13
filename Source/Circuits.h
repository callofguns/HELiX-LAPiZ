#pragma once

#include <array>
#include <cmath>
#include <juce_core/juce_core.h>
#include "FilterMath.h"

// Filter circuits: models of the filters in vintage analog synths, chosen with the filter's Circuit setting.
//   Clean  - LAPiZ's own smooth filter (Analog::WarmFilter), the sound it always had.
//   Ladder - the classic four-stage transistor ladder: fat and round, the lows thin out as Emphasis goes up,
//            and it saturates in its own way when pushed.
//   Diode  - the diode ladder from the little silver bass machines of acid house: the stages aren't buffered, so
//            each one loads the next. Softer and rounder at the cutoff, squelchy and rubbery with Emphasis up.
// The circuits are modeled part by part: each stage of the ladder is a transistor pair that bends the signal
// (tanh), and the stages pull on each other through the feedback loop, so the tone changes with how hard it's driven.
namespace Circuits
{
    enum Circuit { clean = 0, ladder = 1, diode = 2 };
    inline const juce::StringArray names { "Clean", "Ladder", "Diode" };

    // The diode ladder: how strongly each stage loads the one before it (0 would be the buffered Ladder), the
    // feedback where it whistles on its own at that loading, and where its stages sit against the Brightness knob
    // (so the knob lands between where it starts to dull the sound and where Emphasis rings).
    inline constexpr float diodeCoupling = 0.5f;
    inline constexpr float diodeSelfOscillation = 8.63f;
    inline constexpr float maxDiodeFeedback = 0.95f * diodeSelfOscillation;
    inline constexpr float diodeCutoffScale = 1.4f;
    inline float diodeFeedback (float emphasis) { return maxDiodeFeedback * juce::jlimit (0.0f, 1.0f, emphasis); }

    // Emphasis 0..1 -> how strongly the ladder's output feeds back to its input (4 would whistle on its own).
    inline constexpr float maxLadderFeedback = 3.75f;
    inline float ladderFeedback (float emphasis) { return maxLadderFeedback * juce::jlimit (0.0f, 1.0f, emphasis); }

    // How hard the circuit is driven: a little saturation at Analog 0, a lot more at full Analog.
    inline float ladderDrive (float analog) { return 0.8f + 1.2f * juce::jlimit (0.0f, 1.0f, analog); }

    // tanh(x) / x, from a rational curve that meets tanh's limit of 1 smoothly at x = 3. Fast and never divides by 0.
    inline float tanhOverX (float x)
    {
        const float x2 = x * x;
        return x2 < 9.0f ? (27.0f + x2) / (27.0f + 9.0f * x2) : 1.0f / std::abs (x);
    }

    // Doubles the sample rate and brings it back down, with half-band filters made of all-pass sections
    // (6 coefficients: flat to 20 kHz, about 75 dB of rejection above it). The ladder runs in between, so the
    // harmonics its saturation adds don't fold back down as harsh, out-of-tune tones.
    class HalfBand
    {
    public:
        static constexpr int numCoefficients = 6;

        void reset() { up = {}; down = {}; lastOdd = 0.0f; }

        // One sample in, two out.
        void upsample (float x, float& first, float& second)
        {
            first = up.path (x, 0);
            second = up.path (x, 1);
        }

        // Two samples in, one out.
        float downsample (float first, float second)
        {
            const float even = down.path (first, 0);
            const float result = 0.5f * (even + lastOdd);
            lastOdd = down.path (second, 1);
            return result;
        }

    private:
        static constexpr std::array<float, numCoefficients> coefficients {
            0.068204076045f, 0.240270357972f, 0.448676235926f, 0.641122367146f, 0.799997563690f, 0.934482235535f
        };

        // Two chains of first-order all-pass sections: path 0 uses the even coefficients, path 1 the odd ones.
        struct Paths
        {
            std::array<float, numCoefficients> x {}, y {};

            float path (float input, int which)
            {
                for (int i = which; i < numCoefficients; i += 2)
                {
                    const float output = coefficients[(size_t) i] * (input - y[(size_t) i]) + x[(size_t) i];
                    x[(size_t) i] = input;
                    y[(size_t) i] = output;
                    input = output;
                }
                return input;
            }
        };

        Paths up, down;
        float lastOdd = 0.0f;
    };

    // The transistor ladder (or, with setModel (diode), the diode ladder), in stereo (left and right, for unison copies spread across the stereo field).
    // Each stage is a one-pole low-pass whose input and output go through tanh, like the transistor pairs in the
    // real circuit; the last stage feeds back to the first for Emphasis. It's solved without a one-sample delay
    // in the loop (zero-delay feedback), with tanh straightened around where each stage is, so it stays in tune and
    // stable at any cutoff. It runs at twice the sample rate.
    // Slope picks the 2-stage (gentle, 12 dB per octave) or 4-stage (steep, 24 dB) output; high-pass and
    // band-pass are mixed from the stages, as some vintage synths did.
    class Ladder
    {
    public:
        void prepare (double newSampleRate) { sampleRate = newSampleRate; update(); reset(); }

        void reset()
        {
            for (auto& c : channels)
                c = {};
        }

        void setModel (int newModel)          { if (newModel != model) { model = newModel == diode ? diode : ladder; update(); reset(); setEmphasis (emphasis); } }
        int getModel() const                  { return model; }
        void setType (int newType)            { type = newType; }
        void setSteep (bool newSteep)         { steep = newSteep; }
        void setEmphasis (float newEmphasis)  { emphasis = newEmphasis; k = model == diode ? diodeFeedback (emphasis) : ladderFeedback (emphasis); }
        void setDrive (float newDrive)        { drive = newDrive; }
        void setCutoffFrequency (float newHz) { cutoff = newHz; update(); }

        float processSample (int channel, float x)
        {
            auto& c = channels[(size_t) channel];
            float a, b;
            c.oversampling.upsample (x, a, b);
            if (model == diode)
            {
                a = diodeTick (c, a);
                b = diodeTick (c, b);
            }
            else
            {
                a = tick (c, a);
                b = tick (c, b);
            }
            return c.oversampling.downsample (a, b);
        }

        // The gain the ladder gives each output, so turning up Emphasis changes the tone more than the volume.
        // Low-pass keeps some of its famous thinning of the lows; band-pass is kept at 0 dB at its peak.
        static float outputGain (int type, float k)
        {
            if (type == FilterMath::lowPass)  return 1.0f + 0.7f * k;
            if (type == FilterMath::bandPass) return 1.0f - 0.25f * k;
            return 1.0f;
        }

        // The same for the diode ladder, whose resonance rings louder in the high-pass and band-pass outputs.
        // Band-pass is scaled to about 0 dB at its peak.
        static float diodeOutputGain (int type, bool steep, float k)
        {
            if (type == FilterMath::lowPass)  return 1.0f + 0.9f * k; // its lows thin more as Emphasis rises, so more is given back
            if (type == FilterMath::bandPass) return (steep ? 1.22f : 2.5f) / (1.0f + 0.12f * k * k);
            return 1.0f / (1.0f + 0.15f * k);
        }

    private:
        struct Channel
        {
            std::array<float, 4> s {}; // the four stages' integrator states
            HalfBand oversampling;
        };

        float tick (Channel& c, float x)
        {
            auto& s = c.s;
            const float input = x * drive;

            // How much tanh squashes at each point, estimated from where the stages are now.
            const float tIn = tanhOverX (input - k * s[3]);
            const std::array<float, 4> t { tanhOverX (s[0]), tanhOverX (s[1]), tanhOverX (s[2]), tanhOverX (s[3]) };

            // Each stage becomes y = alpha * (its input) + beta. Chain them, then close the feedback loop.
            std::array<float, 4> alpha {}, beta {};
            float chainA = 1.0f, chainB = 0.0f;
            for (size_t i = 0; i < 4; ++i)
            {
                const float tInput = i == 0 ? tIn : t[i - 1];
                const float denominator = 1.0f / (1.0f + g * t[i]);
                alpha[i] = g * tInput * denominator;
                beta[i] = s[i] * denominator;
                chainB = alpha[i] * chainB + beta[i];
                chainA *= alpha[i];
            }
            const float y4 = (chainA * input + chainB) / (1.0f + k * chainA);
            const float u = input - k * y4;

            std::array<float, 4> y {};
            float stageIn = u;
            for (size_t i = 0; i < 4; ++i)
            {
                y[i] = alpha[i] * stageIn + beta[i];
                s[i] = 2.0f * y[i] - s[i];
                stageIn = y[i];
            }

            float out;
            switch (type)
            {
                case FilterMath::highPass:
                    out = steep ? u - 4.0f * y[0] + 6.0f * y[1] - 4.0f * y[2] + y[3] : u - 2.0f * y[0] + y[1];
                    break;
                case FilterMath::bandPass:
                    out = steep ? 4.0f * (y[1] - 2.0f * y[2] + y[3]) : 2.0f * (y[0] - y[1]);
                    break;
                default:
                    out = steep ? y[3] : y[1];
                    break;
            }
            return out * outputGain (type, k) / drive;
        }

        // The diode ladder. Each stage is a capacitor charged through a pair of diodes from the stage before, and
        // (unbuffered) it gives some of that back: the current between stages i-1 and i is a_i * (y[i-1] - y[i]),
        // with a_i how much the diodes pass at that voltage (tanh, straightened around where the stages are now),
        // and stage i-1 feels diodeCoupling of it. That's four equations tied together, solved at once each sample
        // (zero-delay feedback, like the Ladder), with the last stage feeding back to the input for Emphasis.
        float diodeTick (Channel& c, float x)
        {
            auto& s = c.s;
            const float input = x * drive;
            const float cpl = diodeCoupling;
            const float a1 = tanhOverX (input - k * s[3] - s[0]);
            const float a2 = tanhOverX (s[0] - s[1]), a3 = tanhOverX (s[1] - s[2]), a4 = tanhOverX (s[2] - s[3]);

            // Rows of N y = r (see the comment above), N mostly tridiagonal plus the feedback in row 1, column 4.
            float m[4][5] {
                { 1.0f + g * a1 + g * cpl * a2, -g * cpl * a2,                 0.0f,                        g * a1 * k,     s[0] + g * a1 * input },
                { -g * a2,                       1.0f + g * a2 + g * cpl * a3, -g * cpl * a3,                0.0f,           s[1] },
                { 0.0f,                          -g * a3,                       1.0f + g * a3 + g * cpl * a4, -g * cpl * a4,  s[2] },
                { 0.0f,                          0.0f,                          -g * a4,                     1.0f + g * a4,  s[3] },
            };
            // Gaussian elimination without pivoting: the diagonal always outweighs the rest of its column here.
            for (int col = 0; col < 4; ++col)
                for (int row = col + 1; row < 4; ++row)
                    if (m[row][col] != 0.0f)
                    {
                        const float f = m[row][col] / m[col][col];
                        for (int j = col; j < 5; ++j)
                            m[row][j] -= f * m[col][j];
                    }
            std::array<float, 4> y {};
            for (int row = 3; row >= 0; --row)
            {
                float sum = m[row][4];
                for (int j = row + 1; j < 4; ++j)
                    sum -= m[row][j] * y[(size_t) j];
                y[(size_t) row] = sum / m[row][row];
            }
            for (size_t i = 0; i < 4; ++i)
                s[i] = 2.0f * y[i] - s[i];

            const float u = input - k * y[3];
            float out;
            switch (type)
            {
                case FilterMath::highPass: out = u - (steep ? y[3] : y[1]); break;
                case FilterMath::bandPass: out = steep ? y[0] - y[3] : y[0] - y[1]; break;
                default:                   out = steep ? y[3] : y[1]; break;
            }
            return out * diodeOutputGain (type, steep, k) / drive;
        }

        void update()
        {
            // The cutoff, warped for the doubled sample rate. The diode's stages sit a little above the knob.
            const double scale = model == diode ? (double) diodeCutoffScale : 1.0;
            const double limited = juce::jlimit (10.0, sampleRate * 0.9, (double) cutoff * scale);
            g = (float) std::tan (juce::MathConstants<double>::pi * juce::jmin (limited, sampleRate * (model == diode ? 0.9 : 0.45)) / (2.0 * sampleRate));
        }

        double sampleRate = 44100.0;
        float cutoff = 1000.0f, g = 0.0f, k = 0.0f, drive = 1.0f, emphasis = 0.0f;
        int model = ladder;
        int type = FilterMath::lowPass;
        bool steep = true;
        std::array<Channel, 2> channels;
    };
}
