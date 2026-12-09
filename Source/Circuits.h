#pragma once

#include <array>
#include <cmath>
#include <juce_core/juce_core.h>
#include "FilterMath.h"

// Filter circuits: models of the filters in vintage analog synths, chosen with the filter's Circuit setting.
//   Clean  - LAPiZ's own smooth filter (Analog::WarmFilter), the sound it always had.
//   Ladder - the classic four-stage transistor ladder: fat and round, the lows thin out as Emphasis goes up,
//            and it saturates in its own way when pushed.
// The circuits are modeled part by part: each stage of the ladder is a transistor pair that bends the signal
// (tanh), and the stages pull on each other through the feedback loop, so the tone changes with how hard it's driven.
namespace Circuits
{
    enum Circuit { clean = 0, ladder = 1 };
    inline const juce::StringArray names { "Clean", "Ladder" };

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

    // The transistor ladder, in stereo (left and right, for unison copies spread across the stereo field).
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

        void setType (int newType)            { type = newType; }
        void setSteep (bool newSteep)         { steep = newSteep; }
        void setEmphasis (float emphasis)     { k = ladderFeedback (emphasis); }
        void setDrive (float newDrive)        { drive = newDrive; }
        void setCutoffFrequency (float newHz) { cutoff = newHz; update(); }

        float processSample (int channel, float x)
        {
            auto& c = channels[(size_t) channel];
            float a, b;
            c.oversampling.upsample (x, a, b);
            a = tick (c, a);
            b = tick (c, b);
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

        void update()
        {
            // The cutoff, warped for the doubled sample rate.
            const double limited = juce::jlimit (10.0, sampleRate * 0.45, (double) cutoff);
            g = (float) std::tan (juce::MathConstants<double>::pi * limited / (2.0 * sampleRate));
        }

        double sampleRate = 44100.0;
        float cutoff = 1000.0f, g = 0.0f, k = 0.0f, drive = 1.0f;
        int type = FilterMath::lowPass;
        bool steep = true;
        std::array<Channel, 2> channels;
    };
}
