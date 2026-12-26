#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <algorithm>
#include "Theme.h"
#include "../Wheels.h"

// Preferences that apply to every LAPiZ, saved in the user's app-data folder
// (on Windows: %APPDATA%\LAPiZ\LAPiZ.settings).
namespace Settings
{
    inline juce::PropertiesFile::Options fileOptions()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "LAPiZ";
        options.folderName = "LAPiZ";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        return options;
    }

    inline Theme::Look loadLook()
    {
        juce::PropertiesFile file (fileOptions());
        return file.getValue ("look", "dark") == "daylight" ? Theme::Look::daylight : Theme::Look::dark;
    }

    inline void saveLook (Theme::Look look)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("look", look == Theme::Look::daylight ? "daylight" : "dark");
        file.saveIfNeeded();
    }

    // The tab that was open last ("simple", "waves", "advanced" or "effects"), so LAPiZ reopens where you left off.
    inline juce::String loadPage()
    {
        juce::PropertiesFile file (fileOptions());
        return file.getValue ("page", "simple");
    }

    inline void savePage (const juce::String& page)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("page", page);
        file.saveIfNeeded();
    }

    // Whether LAPiZ looks for and installs new versions by itself (on unless you turn it off).
    inline bool loadAutoUpdate()
    {
        juce::PropertiesFile file (fileOptions());
        return file.getBoolValue ("autoUpdate", true);
    }

    inline void saveAutoUpdate (bool on)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("autoUpdate", on);
        file.saveIfNeeded();
    }

    // Whether LAPiZ animates (the settings menu). Until you choose, it follows Windows' own "Animation effects".
    inline bool loadAnimations (bool systemDefault)
    {
        juce::PropertiesFile file (fileOptions());
        return file.getBoolValue ("animations", systemDefault);
    }

    inline void saveAnimations (bool on)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("animations", on);
        file.saveIfNeeded();
    }

    // When LAPiZ last asked GitHub for a new version (milliseconds since 1970), so it only asks a few times a day.
    inline juce::int64 loadLastUpdateCheck()
    {
        juce::PropertiesFile file (fileOptions());
        return file.getValue ("lastUpdateCheck", "0").getLargeIntValue();
    }

    inline void saveLastUpdateCheck (juce::int64 when)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("lastUpdateCheck", juce::String (when));
        file.saveIfNeeded();
    }

    // How big the window is: 1.0 = 100 % (900 x 644). Shared by every LAPiZ you open.
    inline float loadWindowScale()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0.75f, 2.0f, (float) file.getDoubleValue ("windowScale", 1.0));
    }

    inline void saveWindowScale (float scale)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("windowScale", (double) scale);
        file.saveIfNeeded();
    }

    // The pitch wheel and mod wheel: how far the pitch wheel bends (semitones each way) and what the mod
    // wheel moves (see Wheels.h). They're yours, not part of a sound, so choosing a preset doesn't change them.
    inline float loadBendRange()
    {
        juce::PropertiesFile file (fileOptions());
        const int semitones = file.getIntValue ("bendRange", Wheels::defaultBendRange);
        return (float) (std::find (Wheels::bendRanges.begin(), Wheels::bendRanges.end(), semitones) != Wheels::bendRanges.end()
                            ? semitones : Wheels::defaultBendRange);
    }

    inline void saveBendRange (int semitones)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("bendRange", semitones);
        file.saveIfNeeded();
    }

    inline int loadModTarget()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0, (int) Wheels::modTargetNames.size() - 1, file.getIntValue ("modTarget", Wheels::vibrato));
    }

    inline void saveModTarget (int target)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("modTarget", target);
        file.saveIfNeeded();
    }

    // Presets you loaded most recently, newest first (same "factory:" / "file:" keys as favorites), up to 20.
    inline juce::StringArray loadRecent()
    {
        juce::PropertiesFile file (fileOptions());
        auto recent = juce::StringArray::fromLines (file.getValue ("recent"));
        recent.removeEmptyStrings();
        return recent;
    }

    inline void addRecent (const juce::String& key)
    {
        if (key.isEmpty())
            return;
        auto recent = loadRecent();
        recent.removeString (key);
        recent.insert (0, key);
        while (recent.size() > 20)
            recent.remove (recent.size() - 1);
        juce::PropertiesFile file (fileOptions());
        file.setValue ("recent", recent.joinIntoString ("\n"));
        file.saveIfNeeded();
    }

    // Which view LAPiZ opens on: "play" (the preset library), "chords" (the chord generator) or "edit" (the full synth).
    inline juce::String loadView()
    {
        juce::PropertiesFile file (fileOptions());
        const auto view = file.getValue ("view", "play");
        return view == "edit" || view == "chords" ? view : "play";
    }

    inline void saveView (const juce::String& view)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("view", view);
        file.saveIfNeeded();
    }

    // What kind of sound the die makes: an index into Surprise::kindNames (0 is Anything).
    inline int loadRollKind()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0, 8, file.getIntValue ("rollKind", 0));
    }

    inline void saveRollKind (int kind)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("rollKind", kind);
        file.saveIfNeeded();
    }

    // Which parts of the sound the die keeps (Surprise::Lock bits; 0 rolls everything).
    inline int loadRollLocks()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0, 63, file.getIntValue ("rollLocks", 0));
    }

    inline void saveRollLocks (int locks)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("rollLocks", locks);
        file.saveIfNeeded();
    }

    // The smart die (Taste.h): whether rolls lean toward the sounds you starred (on unless you turn it off), and
    // how close they stay (an index into Taste::leanNames).
    inline bool loadSmartDie()
    {
        juce::PropertiesFile file (fileOptions());
        return file.getBoolValue ("smartDie", true);
    }

    inline void saveSmartDie (bool on)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("smartDie", on);
        file.saveIfNeeded();
    }

    inline int loadSmartLean()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0, 2, file.getIntValue ("smartLean", 1));
    }

    inline void saveSmartLean (int lean)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("smartLean", lean);
        file.saveIfNeeded();
    }

    // The Chords page's choices: the mood (an index into Chords::moodNames, 0 is Any), the key (-1 is Any,
    // else 0 = C to 11 = B) and how many chords (4 or 8).
    inline int loadChordMood()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0, 6, file.getIntValue ("chordMood", 0));
    }

    inline int loadChordKey()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (-1, 11, file.getIntValue ("chordKey", -1));
    }

    inline int loadChordLength()
    {
        juce::PropertiesFile file (fileOptions());
        return file.getIntValue ("chordLength", 4) >= 8 ? 8 : 4;
    }

    // The Chords page's style (an index into Chords::styleNames, 0 is Any) and the kind of line its die rolls
    // (1 melody, 2 bassline).
    inline int loadChordStyle()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (0, 4, file.getIntValue ("chordStyle", 0));
    }

    inline int loadLineKind()
    {
        juce::PropertiesFile file (fileOptions());
        return juce::jlimit (1, 2, file.getIntValue ("chordLine", 1));
    }

    inline void saveChordStyleAndLine (int style, int line)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("chordStyle", style);
        file.setValue ("chordLine", line);
        file.saveIfNeeded();
    }

    inline void saveChordChoices (int mood, int key, int length)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("chordMood", mood);
        file.setValue ("chordKey", key);
        file.setValue ("chordLength", length);
        file.saveIfNeeded();
    }

    // Starred presets, so they're easy to find. A built-in preset is stored as "factory:<name>",
    // one of yours as "file:<full path>".
    inline juce::StringArray loadFavorites()
    {
        juce::PropertiesFile file (fileOptions());
        auto favorites = juce::StringArray::fromLines (file.getValue ("favorites"));
        favorites.removeEmptyStrings();
        return favorites;
    }

    inline void saveFavorites (const juce::StringArray& favorites)
    {
        juce::PropertiesFile file (fileOptions());
        file.setValue ("favorites", favorites.joinIntoString ("\n"));
        file.saveIfNeeded();
    }
}
