#pragma once

#include <map>
#include <vector>
#include <juce_core/juce_core.h>
#include "Wavetable.h"

// A whole sound, held apart from the plugin: every control and the wavetable. Mixing two sounds and share codes
// work on these, so they can use any sound (the one playing, a built-in preset, one of yours, a roll) without
// loading it first.
struct Snapshot
{
    juce::String name;
    std::map<juce::String, float> values;   // every control, from 0 to 1 (as the host sees it)
    juce::String recipe;                    // the wavetable as a recipe (TableRecipes.h), or empty when it's in frames
    std::vector<Wavetable::Frame> frames;   // a drawn or loaded wavetable's waves, when there's no recipe
    juce::String tableName;                 // for frames: what the drawing or file was called

    float get (const juce::String& id, float fallback = 0.0f) const
    {
        const auto found = values.find (id);
        return found != values.end() ? found->second : fallback;
    }
};
