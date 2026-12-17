#pragma once

#include <array>
#include <vector>
#include <juce_core/juce_core.h>
#include "FactoryTables.h"
#include "Wavetable.h"

// Wavetables made from a short recipe instead of stored waves, so a sound that uses one stays small in a preset,
// in the list of rolls and in a share code:
//   "factory:3"                        a built-in table (here Soft Saw)
//   "grow:123456"                      a rolled wave: a wavetable of its own, grown from a number by the die
//   "morph:factory:3@0.25|grow:77@0.8" a mixed wave: one wave from each of two tables (at those Wave Shapes),
//                                      blending from the first to the second
namespace TableRecipes
{
    // ---- Rolled waves -------------------------------------------------------------------------------------
    // Every number grows a different wavetable: a few keyframes built from harmonics, from a darker wave to a
    // brighter one (like Soft Saw), so Wave Shape still means "brighter" on a rolled wave. Each recipe picks how
    // fast the harmonics fade, how much of the even ones there are, a resonant peak (a formant, like a vowel),
    // sometimes notches or a fold, and a few harmonics of its own, so no two sound alike.
    namespace detail
    {
        constexpr int keyframes = 4;
        constexpr int harmonics = 64;

        inline Wavetable::Frame additive (const std::array<float, harmonics>& amp, const std::array<float, harmonics>& phase, float fold)
        {
            Wavetable::Frame frame ((size_t) Wavetable::tableSize, 0.0f);
            const float twoPi = juce::MathConstants<float>::twoPi;
            for (int k = 0; k < harmonics; ++k)
            {
                if (amp[(size_t) k] < 1.0e-4f)
                    continue;
                const float step = twoPi * (float) (k + 1) / (float) Wavetable::tableSize;
                for (int i = 0; i < Wavetable::tableSize; ++i)
                    frame[(size_t) i] += amp[(size_t) k] * std::sin (step * (float) i + phase[(size_t) k]);
            }

            auto peakOf = [&frame]
            {
                float peak = 0.0f;
                for (auto v : frame) peak = std::max (peak, std::abs (v));
                return peak;
            };
            if (fold > 0.0f)
            {
                // Driven into a sine fold, like the Wavefold table: more fold, more bright, buzzy harmonics.
                const float peak = std::max (peakOf(), 1.0e-6f);
                const float drive = juce::MathConstants<float>::halfPi * (1.0f + 3.0f * fold);
                for (auto& v : frame)
                    v = std::sin (drive * v / peak);
            }

            // Centered, then as loud as a saw (an even level across rolled waves), but never past full scale.
            float mean = 0.0f;
            for (auto v : frame) mean += v;
            mean /= (float) Wavetable::tableSize;
            double sumSquares = 0.0;
            for (auto& v : frame)
            {
                v -= mean;
                sumSquares += (double) v * v;
            }
            const float rms = (float) std::sqrt (sumSquares / Wavetable::tableSize);
            const float peak = peakOf();
            if (rms > 1.0e-6f && peak > 1.0e-6f)
            {
                const float gain = std::min (0.55f / rms, 1.0f / peak);
                for (auto& v : frame)
                    v *= gain;
            }
            return frame;
        }
    }

    inline std::vector<Wavetable::Frame> grow (juce::uint32 seed)
    {
        using namespace detail;
        juce::Random random ((juce::int64) seed * 7919 + 17);
        auto between = [&random] (float low, float high) { return low + random.nextFloat() * (high - low); };
        auto chance = [&random] (float probability) { return random.nextFloat() < probability; };

        // One set of phases for the whole table, so the keyframes blend smoothly into each other.
        std::array<float, harmonics> phase {};
        const int phaseStyle = random.nextInt (3);
        for (int k = 0; k < harmonics; ++k)
        {
            const float h = (float) (k + 1);
            phase[(size_t) k] = phaseStyle == 0 ? 0.0f                                                       // sines lined up: saw-like edges
                              : phaseStyle == 1 ? (k % 2 == 0 ? 0.0f : juce::MathConstants<float>::halfPi)  // rounder, softer edges
                                                : juce::MathConstants<float>::pi * h * (h - 1.0f) / (float) harmonics; // spread out: smooth and even
        }

        // The darkest keyframe and the brightest, and the recipe's own touches.
        const float tiltDark = between (1.5f, 2.6f), tiltBright = between (0.55f, 1.3f);
        const float evenDark = between (0.0f, 1.0f), evenBright = between (0.0f, 1.0f);
        const float formantDark = between (1.5f, 6.0f), formantBright = between (4.0f, 28.0f);
        const float formantWidth = between (1.2f, 5.0f);
        const float formantGainDark = between (0.0f, 2.0f), formantGainBright = between (0.5f, 5.0f);
        const int combPeriod = chance (0.3f) ? 3 + random.nextInt (7) : 0;
        const float combDepth = between (0.4f, 1.0f);
        const float fold = chance (0.25f) ? between (0.15f, 0.7f) : 0.0f;
        std::array<float, 16> jitter {};
        for (auto& j : jitter)
            j = between (0.55f, 1.45f);

        std::vector<Wavetable::Frame> frames;
        for (int f = 0; f < keyframes; ++f)
        {
            const float u = (float) f / (float) (keyframes - 1);
            auto mix = [u] (float a, float b) { return a + (b - a) * u; };
            const float tilt = mix (tiltDark, tiltBright), even = mix (evenDark, evenBright);
            const float centre = mix (formantDark, formantBright), gain = mix (formantGainDark, formantGainBright);

            std::array<float, harmonics> amp {};
            float loudest = 0.0f;
            for (int k = 0; k < harmonics; ++k)
            {
                const float h = (float) (k + 1);
                float a = std::pow (h, -tilt);
                if ((k + 1) % 2 == 0)
                    a *= even;
                const float d = (h - centre) / formantWidth;
                a *= 1.0f + gain * std::exp (-0.5f * d * d);
                if (combPeriod > 0)
                    a *= 1.0f - combDepth * u * (0.5f + 0.5f * std::cos (juce::MathConstants<float>::twoPi * h / (float) combPeriod));
                if (k < (int) jitter.size() && k > 0)
                    a *= jitter[(size_t) k];
                amp[(size_t) k] = a;
                loudest = std::max (loudest, a);
            }
            amp[0] = std::max (amp[0], 0.4f * loudest); // always a clear note underneath
            frames.push_back (additive (amp, phase, fold * u));
        }
        return frames;
    }

    inline juce::String growName (juce::uint32 seed)
    {
        return "Rolled wave " + juce::String::toHexString ((int) (seed & 0xffff)).toUpperCase().paddedLeft ('0', 4);
    }

    // ---- Recipes ------------------------------------------------------------------------------------------

    // All the frames of a table, exactly as drawn.
    inline std::vector<Wavetable::Frame> framesOf (const Wavetable& table)
    {
        std::vector<Wavetable::Frame> frames;
        for (int f = 0; f < table.getNumFrames(); ++f)
            frames.emplace_back (table.getFrame (f), table.getFrame (f) + Wavetable::tableSize);
        return frames;
    }

    // The wave a table plays at a Wave Shape (0 to 1): the two nearest frames, blended the way the voices do.
    inline Wavetable::Frame sample (const std::vector<Wavetable::Frame>& frames, float position)
    {
        if (frames.empty())
            return Wavetable::Frame ((size_t) Wavetable::tableSize, 0.0f);
        const float framePos = juce::jlimit (0.0f, 1.0f, position) * (float) (frames.size() - 1);
        const int a = (int) framePos;
        const int b = std::min (a + 1, (int) frames.size() - 1);
        const float frac = framePos - (float) a;
        Wavetable::Frame out ((size_t) Wavetable::tableSize);
        for (size_t i = 0; i < out.size(); ++i)
            out[i] = frames[(size_t) a][i] + frac * (frames[(size_t) b][i] - frames[(size_t) a][i]);
        return out;
    }

    // A recipe for a built-in table or a rolled wave, the two kinds a mixed wave can come from.
    inline bool isSimple (const juce::String& recipe)
    {
        if (recipe.startsWith ("factory:"))
        {
            const auto index = recipe.fromFirstOccurrenceOf (":", false, false);
            return index.containsOnly ("0123456789") && index.isNotEmpty() && index.getIntValue() < (int) FactoryTables::list.size();
        }
        if (recipe.startsWith ("grow:"))
        {
            const auto seed = recipe.fromFirstOccurrenceOf (":", false, false);
            return seed.containsOnly ("0123456789") && seed.isNotEmpty() && seed.length() <= 10 && seed.getLargeIntValue() <= 0xffffffffLL;
        }
        return false;
    }

    inline juce::String morph (const juce::String& first, float firstPosition, const juce::String& second, float secondPosition)
    {
        return "morph:" + first + "@" + juce::String (juce::jlimit (0.0f, 1.0f, firstPosition), 3)
             + "|" + second + "@" + juce::String (juce::jlimit (0.0f, 1.0f, secondPosition), 3);
    }

    struct MorphParts { juce::String first, second; float firstPosition = 0, secondPosition = 0; };
    inline bool splitMorph (const juce::String& recipe, MorphParts& parts)
    {
        if (! recipe.startsWith ("morph:"))
            return false;
        const auto body = recipe.fromFirstOccurrenceOf ("morph:", false, false);
        const auto a = body.upToFirstOccurrenceOf ("|", false, false), b = body.fromFirstOccurrenceOf ("|", false, false);
        auto part = [] (const juce::String& text, juce::String& simple, float& position)
        {
            simple = text.upToLastOccurrenceOf ("@", false, false);
            const auto number = text.fromLastOccurrenceOf ("@", false, false);
            position = number.getFloatValue();
            return text.contains ("@") && number.containsOnly ("0123456789.") && number.isNotEmpty() && isSimple (simple)
                && position >= 0.0f && position <= 1.0f;
        };
        return part (a, parts.first, parts.firstPosition) && part (b, parts.second, parts.secondPosition);
    }

    inline bool isValid (const juce::String& recipe)
    {
        MorphParts parts;
        return isSimple (recipe) || splitMorph (recipe, parts);
    }

    // The keyframes a recipe makes, or none if it isn't a recipe LAPiZ knows.
    inline std::vector<Wavetable::Frame> frames (const juce::String& recipe)
    {
        if (recipe.startsWith ("factory:") && isSimple (recipe))
            return framesOf (FactoryTables::make (recipe.fromFirstOccurrenceOf (":", false, false).getIntValue()));
        if (recipe.startsWith ("grow:") && isSimple (recipe))
            return grow ((juce::uint32) recipe.fromFirstOccurrenceOf (":", false, false).getLargeIntValue());
        MorphParts parts;
        if (splitMorph (recipe, parts))
            return { sample (frames (parts.first), parts.firstPosition), sample (frames (parts.second), parts.secondPosition) };
        return {};
    }

    // What the wavetable picker and the line over the waves call it.
    inline juce::String name (const juce::String& recipe)
    {
        if (recipe.startsWith ("factory:") && isSimple (recipe))
            return FactoryTables::list[(size_t) recipe.fromFirstOccurrenceOf (":", false, false).getIntValue()].name;
        if (recipe.startsWith ("grow:") && isSimple (recipe))
            return growName ((juce::uint32) recipe.fromFirstOccurrenceOf (":", false, false).getLargeIntValue());
        MorphParts parts;
        if (splitMorph (recipe, parts))
        {
            auto shortName = [] (const juce::String& simple)
            {
                return simple.startsWith ("grow:") ? juce::String ("Rolled ") + name (simple).fromLastOccurrenceOf (" ", false, false)
                                                   : name (simple);
            };
            return shortName (parts.first) + " + " + shortName (parts.second);
        }
        return "Wave";
    }
}
