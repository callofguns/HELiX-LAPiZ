#pragma once

#include <set>
#include "Snapshot.h"
#include "Surprise.h"
#include "TableRecipes.h"

// Mixing two sounds: every mix lands somewhere between them, borrowing whole parts from one or the other (its
// envelope, its filter, its echo) and blending the rest, so the same two sounds make a new sound each time.
// Also "Vary": the sound you have, with small changes all over.
namespace Mix
{
    // Controls that are a choice (or a switch), not a knob: a mix takes them from one sound, never "halfway".
    inline const std::set<juce::String>& choices()
    {
        static const std::set<juce::String> ids { "filterType", "filterSlope", "circuit", "lfoShape", "lfoTarget", "lfoSync",
                                                  "lfoDivision", "lfoRetrigger", "mono", "distOn", "distCircuit", "chorusOn",
                                                  "delayOn", "delayDivision", "reverbOn", "tapeOn", "halfTimeOn", "halfTimeLength",
                                                  "osc2Table", "osc2Pitch", "lfo2Shape", "lfo2Target", "lfo2Sync",
                                                  "lfo2Division", "phaserOn" };
        return ids;
    }

    // The parts of a sound a mix treats as one, each with what says it's in use (an effect's switch, or the LFO's
    // amount): a part only one of the sounds uses is taken whole from one of them, with its own settings.
    struct Part
    {
        std::vector<const char*> ids;
        const char* inUse = nullptr; // a control that's above 0.5 (normalized) or above 0 when the part is in use
    };

    inline const std::vector<Part>& parts()
    {
        static const std::vector<Part> all {
            { { "attack", "decay", "sustain", "release" } },
            { { "filterType", "cutoff", "resonance", "filterSlope", "circuit", "lowCut",
                "fenvAttack", "fenvDecay", "fenvSustain", "fenvRelease", "fenvAmount" } },
            { { "lfoShape", "lfoTarget", "lfoAmount", "lfoSync", "lfoRate", "lfoDivision", "lfoRetrigger" }, "lfoAmount" },
            { { "glide", "mono" } },
            { { "analog", "sub", "unisonVoices", "unisonDetune", "unisonWidth" } },
            { { "distOn", "distDrive", "distTone", "distMix", "distCircuit" }, "distOn" },
            { { "chorusOn", "chorusRate", "chorusDepth", "chorusMix" }, "chorusOn" },
            { { "delayOn", "delayDivision", "delayFeedback", "delayMix" }, "delayOn" },
            { { "reverbOn", "reverbSize", "reverbDamping", "reverbMix" }, "reverbOn" },
            { { "tapeOn", "tapeWarmth", "tapeWobble", "tapeHiss" }, "tapeOn" },
            { { "halfTimeOn", "halfTimeLength" }, "halfTimeOn" },
            { { "osc2Level", "osc2Table", "osc2Position", "osc2Pitch", "osc2Fine" }, "osc2Level" },
            { { "pitchEnvAmount", "pitchEnvTime" }, "pitchEnvAmount" },
            { { "noiseLevel", "noiseColor", "noiseFade" }, "noiseLevel" },
            { { "velBright" } },
            { { "lfo2Shape", "lfo2Target", "lfo2Amount", "lfo2Sync", "lfo2Rate", "lfo2Division" }, "lfo2Amount" },
            { { "phaserOn", "phaserRate", "phaserDepth", "phaserMix" }, "phaserOn" },
            { { "reverbShimmer" } },
        };
        return all;
    }

    // A name for a mix: the first word of one and the last of the other ("Velvet" + "Rain"), or a new word when
    // that doesn't work, never a built-in preset's name or one of the two sounds' own.
    inline juce::String nameFor (juce::Random& random, const juce::String& first, const juce::String& second)
    {
        auto words = [] (const juce::String& s) { return juce::StringArray::fromTokens (s.trim(), " ", ""); };
        const auto a = words (first), b = words (second);
        juce::String name;
        if (a.size() > 1 && b.size() > 0)
            name = a[0] + " " + b[b.size() - 1];
        const auto lastWord = b.size() > 0 ? b[b.size() - 1] : juce::String ("Blend");
        for (int attempt = 0; attempt < 30 && (name.isEmpty() || name == first || name == second || Surprise::isTaken (name)); ++attempt)
            name = Surprise::adjective (random) + " " + lastWord;
        if (Surprise::isTaken (name) || name == first || name == second)
            name = Surprise::adjective (random) + " Blend";
        return name;
    }

    // Mixes a and b. `defaults`: every control's default (0 to 1).
    inline Snapshot blend (juce::Random& random, const Snapshot& a, const Snapshot& b, const std::map<juce::String, float>& defaults)
    {
        auto between = [&random] (float low, float high) { return low + random.nextFloat() * (high - low); };
        const float overall = between (0.3f, 0.7f); // how far towards b, on the whole

        Snapshot mix;
        mix.name = nameFor (random, a.name, b.name);
        mix.values = defaults;
        std::set<juce::String> done;

        for (auto& part : parts())
        {
            const auto& choiceIds = choices();
            auto inUse = [&part] (const Snapshot& s) { return part.inUse == nullptr || s.get (part.inUse) > 1.0e-4f; };
            const float t = juce::jlimit (0.12f, 0.88f, overall + between (-0.22f, 0.22f));
            const bool fromB = random.nextFloat() < t;
            const auto& leader = fromB ? b : a;

            // Taken whole: a third of the time, or when only one sound uses this part (or neither does).
            const bool whole = random.nextFloat() < 0.33f || inUse (a) != inUse (b) || ! inUse (a);
            for (const char* id : part.ids)
            {
                done.insert (id);
                if (whole)
                    mix.values[id] = leader.get (id, defaults.count (id) ? defaults.at (id) : 0.0f);
                else if (choiceIds.count (id) != 0)
                    mix.values[id] = leader.get (id);
                else
                    mix.values[id] = a.get (id) + t * (b.get (id) - a.get (id));
            }
        }

        // Anything else (the level, and controls newer than this list) is blended.
        for (auto& [id, fallback] : defaults)
            if (done.count (id) == 0 && id != "position")
                mix.values[id] = choices().count (id) != 0 ? (random.nextFloat() < overall ? b.get (id, fallback) : a.get (id, fallback))
                                                           : a.get (id, fallback) + overall * (b.get (id, fallback) - a.get (id, fallback));

        // The level: between the two, but never louder than the louder of them, and a little under the blend, since
        // a mix can put one sound's copies with the other's effects.
        if (defaults.count ("volume") != 0)
            mix.values["volume"] = std::min (std::max (a.get ("volume"), b.get ("volume")), 0.92f * mix.values["volume"]);

        // The wavetable. Same table: it stays, at a Wave Shape between theirs. Otherwise usually a mixed wave that
        // blends from a's wave to b's (Wave Shape sits partway), sometimes one sound's table as it was.
        const float aPos = a.get ("position"), bPos = b.get ("position");
        const bool sameTable = a.recipe.isNotEmpty() && a.recipe == b.recipe;
        if (sameTable)
        {
            mix.recipe = a.recipe;
            mix.values["position"] = aPos + overall * (bPos - aPos);
        }
        else if (random.nextFloat() < 0.3f)
        {
            const auto& from = random.nextFloat() < overall ? b : a;
            mix.recipe = from.recipe;
            mix.frames = from.frames;
            mix.tableName = from.tableName;
            mix.values["position"] = from.get ("position");
        }
        else
        {
            mix.values["position"] = juce::jlimit (0.15f, 0.85f, overall + between (-0.1f, 0.1f));
            if (TableRecipes::isSimple (a.recipe) && TableRecipes::isSimple (b.recipe))
            {
                mix.recipe = TableRecipes::morph (a.recipe, aPos, b.recipe, bPos);
            }
            else
            {
                // A drawing or a file (or a mixed wave) on one side: the two waves themselves.
                auto framesOf = [] (const Snapshot& s) { return s.recipe.isNotEmpty() ? TableRecipes::frames (s.recipe) : s.frames; };
                mix.frames = { TableRecipes::sample (framesOf (a), aPos), TableRecipes::sample (framesOf (b), bPos) };
                mix.tableName = "Mixed wave";
            }
        }
        return mix;
    }

    // The sound you have, changed a little: the knobs it uses move a small way (some more than others), its
    // switches and wavetable stay, and it gets a new name.
    inline Snapshot vary (juce::Random& random, const Snapshot& sound, const std::map<juce::String, float>& defaults)
    {
        Snapshot varied = sound;
        const float amount = 0.05f + 0.07f * random.nextFloat();
        for (auto& [id, value] : varied.values)
        {
            const auto fallback = defaults.find (id);
            if (choices().count (id) != 0 || id == "volume" || id == "unisonVoices")
                continue;
            const bool inUse = fallback == defaults.end() || std::abs (value - fallback->second) > 1.0e-4f || id == "position" || id == "cutoff";
            if (inUse && random.nextFloat() < 0.75f)
                value = juce::jlimit (0.0f, 1.0f, value + amount * (2.0f * random.nextFloat() - 1.0f));
        }
        // The level stays a touch under where it was, so turning resonance or drive up a bit can't make it jump.
        varied.values["volume"] = sound.get ("volume", 0.7f) * 0.97f;
        const auto words = juce::StringArray::fromTokens (sound.name.trim(), " ", "");
        const auto noun = words.size() > 0 ? words[words.size() - 1] : juce::String ("Variation");
        varied.name = Surprise::adjective (random) + " " + noun;
        for (int attempt = 0; attempt < 30 && (varied.name == sound.name || Surprise::isTaken (varied.name)); ++attempt)
            varied.name = Surprise::adjective (random) + " " + noun;
        return varied;
    }
}
