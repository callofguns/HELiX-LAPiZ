#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Settings.h"
#include "../FactoryPresets.h"
#include "../PluginProcessor.h"

// Starring the sound that's playing, shared by the star in the preset bar and the one beside the Roll button.
// A built-in preset is remembered as "factory:<name>", one of yours as "file:<full path>". A roll of the die
// has no file yet, so starring it first saves it into your presets folder under its own name.
namespace Favorites
{
    // The current sound's favorites key, or empty for an unsaved sound (a roll).
    inline juce::String currentKey (const LapizAudioProcessor& processor)
    {
        const auto file = processor.getPresetFile();
        if (file != juce::File())
            return "file:" + file.getFullPathName();
        const auto name = processor.getPresetName();
        for (auto& preset : FactoryPresets::list())
            if (name == preset.name)
                return juce::String ("factory:") + preset.name;
        return {};
    }

    inline bool canStar (const LapizAudioProcessor& processor)
    {
        return currentKey (processor).isNotEmpty() || processor.isOnRoll();
    }

    inline bool isStarred (const LapizAudioProcessor& processor)
    {
        const auto key = currentKey (processor);
        return key.isNotEmpty() && Settings::loadFavorites().contains (key);
    }

    // Stars the current sound, or takes its star off. Returns false if nothing changed.
    inline bool toggle (LapizAudioProcessor& processor)
    {
        auto key = currentKey (processor);
        if (key.isEmpty() && processor.isOnRoll())
        {
            const auto file = processor.keepRoll();
            if (file == juce::File())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't save this sound",
                                                        "LAPiZ couldn't write to " + LapizAudioProcessor::presetFolder().getFullPathName());
                return false;
            }
            key = "file:" + file.getFullPathName();
        }
        if (key.isEmpty())
            return false;

        auto favorites = Settings::loadFavorites();
        if (favorites.contains (key))
            favorites.removeString (key);
        else
            favorites.add (key);
        Settings::saveFavorites (favorites);
        return true;
    }
}
