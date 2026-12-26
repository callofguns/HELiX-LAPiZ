#pragma once

#include <map>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Settings.h"
#include "../FactoryPresets.h"
#include "../PluginProcessor.h"
#include "../Taste.h"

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

    // Your favorites that still exist, in the order you starred them.
    struct Item
    {
        juce::String name;
        int factoryIndex = -1; // -1 for one of your presets
        juce::File file;
        juce::String key;
    };

    inline std::vector<Item> list()
    {
        std::vector<Item> found;
        for (auto& key : Settings::loadFavorites())
        {
            if (key.startsWith ("factory:"))
            {
                const auto name = key.fromFirstOccurrenceOf ("factory:", false, false);
                for (int i = 0; i < (int) FactoryPresets::list().size(); ++i)
                    if (name == FactoryPresets::list()[(size_t) i].name)
                        found.push_back ({ name, i, {}, key });
            }
            else if (key.startsWith ("file:"))
            {
                const juce::File file (key.fromFirstOccurrenceOf ("file:", false, false));
                if (file.existsAsFile())
                    found.push_back ({ file.getFileNameWithoutExtension(), -1, file, key });
            }
        }
        return found;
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

    // ---- The smart die (Taste.h): what you starred, as the die sees it ----

    // Your stars, newest last. A preset file is only read again when it has changed. Message thread only.
    inline std::vector<Taste::Star> taste (const LapizAudioProcessor& processor)
    {
        constexpr size_t most = 200; // the newest, if you've starred more than that
        struct Known { juce::int64 changed = 0; bool readable = false; Taste::Star star; };
        static std::map<juce::String, Known> known;

        auto items = list();
        if (items.size() > most)
            items.erase (items.begin(), items.end() - (std::ptrdiff_t) most);
        std::vector<Taste::Star> stars;
        std::map<juce::String, Known> stillThere;
        for (auto& item : items)
        {
            const auto changed = item.factoryIndex >= 0 ? (juce::int64) 1 : item.file.getLastModificationTime().toMilliseconds();
            auto entry = known[item.key];
            if (entry.changed != changed)
            {
                Snapshot sound;
                entry.changed = changed;
                entry.readable = item.factoryIndex >= 0 || processor.snapshotOfFile (item.file, sound);
                if (item.factoryIndex >= 0)
                    sound = processor.snapshotOfFactoryPreset (item.factoryIndex);
                if (entry.readable)
                    entry.star = processor.starOf (sound);
            }
            if (entry.readable)
                stars.push_back (entry.star);
            stillThere[item.key] = std::move (entry);
        }
        known = std::move (stillThere);
        return stars;
    }

    // Rolls the die, leaning toward your stars if the smart die is on. Both dice (the big one and the header's) do this.
    inline void roll (LapizAudioProcessor& processor)
    {
        processor.setTaste (Settings::loadSmartDie() ? taste (processor) : std::vector<Taste::Star>(), (Taste::Lean) Settings::loadSmartLean());
        processor.loadSurprise ((Surprise::Kind) Settings::loadRollKind());
    }
}
