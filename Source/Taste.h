#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>
#include <juce_core/juce_core.h>

// The smart die: rolls lean toward the sounds you starred. Each roll picks one of your stars to lean toward, works out
// what kind of sound it is, makes a crowd of ordinary rolls of that kind, and keeps one that's close to it. So every smart roll is still a normal, musical roll
// (nothing is copied from the star), you get the whole spread of what you like rather than an average of it, and
// some rolls ignore your stars, so there are always surprises.
namespace Taste
{
    // How far from your stars the rolls wander.
    enum class Lean { close = 0, balanced, adventurous };
    inline constexpr std::array<const char*, 3> leanNames { "Close to my stars", "Balanced", "Adventurous" };

    struct Character
    {
        int candidates;     // how many rolls to choose from: more of them come closer to the star
        float freeRolls;    // how often a roll ignores your stars, however many you have
        float patience;     // how many stars it takes to lean half as often as it ever will
        float stale;        // how many of the candidates are passed over for sounding like your last rolls, 0 to 1
    };
    inline Character characterOf (Lean lean)
    {
        switch (lean)
        {
            case Lean::close:       return { 500, 0.1f, 0.5f, 0.15f };
            case Lean::adventurous: return { 40, 0.4f, 3.0f, 0.5f };
            case Lean::balanced:
            default:                return { 150, 0.2f, 1.5f, 0.35f };
        }
    }

    // How often a roll leans toward a star, 0 to 1. One star says little about your taste, so it starts gently (your
    // first starred pad doesn't make every roll a pad) and grows as you star more.
    inline float leanChance (Lean lean, int stars)
    {
        const auto c = characterOf (lean);
        return stars <= 0 ? 0.0f : (1.0f - c.freeRolls) * (float) stars / ((float) stars + c.patience);
    }

    // A sound you starred: its name and what it's like (the processor's fingerprint: the features, then the wavetable).
    struct Star
    {
        juce::String name;
        std::vector<float> print;
    };

    inline constexpr float ownWave = 100.0f; // a fingerprint's wavetable from here up is a rolled, mixed or drawn one

    // How unlike two sounds are. The weights say how much each feature counts, with the wavetable last.
    inline float distance (const std::vector<float>& a, const std::vector<float>& b, const std::vector<float>& weights)
    {
        float sum = 0.0f;
        for (size_t i = 0; i + 1 < a.size(); ++i)
            sum += weights[i] * std::abs (a[i] - b[i]);
        if (a.back() != b.back())
            sum += weights.back() * (a.back() >= ownWave && b.back() >= ownWave ? 0.15f : 0.3f);
        return sum;
    }

    // Sample rolls of every kind (samples[k] are of kind k + 1), to tell what kind of sound a star is.
    using Samples = std::vector<std::vector<std::vector<float>>>;

    inline float nearest (const Star& star, const std::vector<std::vector<float>>& prints, const std::vector<float>& weights)
    {
        float best = std::numeric_limits<float>::max();
        for (auto& print : prints)
            best = std::min (best, distance (print, star.print, weights));
        return best;
    }

    // The kind of sound a star is most like, as an index into the samples.
    inline int kindOf (const Star& star, const Samples& samples, const std::vector<float>& weights)
    {
        int kind = 0;
        for (int k = 1; k < (int) samples.size(); ++k)
            if (nearest (star, samples[(size_t) k], weights) < nearest (star, samples[(size_t) kind], weights))
                kind = k;
        return kind;
    }

    // Which star this roll leans toward: any that suits the kind being rolled (an index into the samples, or -1 for
    // any kind), but not the last one again if there's another. A star suits its own kind and ones much like it
    // (a pluck suits arps; a pad says nothing about basses). -1 if none of them suit.
    inline int pickStar (juce::Random& random, const std::vector<Star>& stars, const Samples& samples, int wantedKind,
                         const std::vector<float>& weights, const juce::String& lastStar)
    {
        constexpr float alike = 0.4f;
        std::vector<int> suited;
        for (int s = 0; s < (int) stars.size(); ++s)
        {
            const auto& star = stars[(size_t) s];
            if (wantedKind < 0 || nearest (star, samples[(size_t) wantedKind], weights)
                                      <= nearest (star, samples[(size_t) kindOf (star, samples, weights)], weights) + alike)
                suited.push_back (s);
        }
        if (suited.size() > 1)
            suited.erase (std::remove_if (suited.begin(), suited.end(), [&] (int s) { return stars[(size_t) s].name == lastStar; }), suited.end());
        return suited.empty() ? -1 : suited[(size_t) random.nextInt ((int) suited.size())];
    }

    // The candidate closest to the star, passing over the ones most like your last rolls (freshness is how far each
    // one is from them, and `stale` the share to pass over).
    inline int pickCandidate (const Star& star, const std::vector<std::vector<float>>& candidates, const std::vector<float>& freshness,
                              const std::vector<float>& weights, float stale)
    {
        auto sorted = freshness;
        std::sort (sorted.begin(), sorted.end());
        const float freshEnough = sorted[(size_t) (stale * (float) (sorted.size() - 1))];
        int best = -1;
        float closest = std::numeric_limits<float>::max();
        for (int i = 0; i < (int) candidates.size(); ++i)
            if (const float d = distance (candidates[(size_t) i], star.print, weights); freshness[(size_t) i] >= freshEnough && d < closest)
            {
                best = i;
                closest = d;
            }
        return best;
    }
}
