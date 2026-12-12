#pragma once

#include <array>
#include <cmath>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

// The chord progression generator: rolls a musical chord progression in a key and a mood, voiced so the chords
// flow smoothly into each other, and writes it as a MIDI file to drag into FL Studio.
// A progression comes from a few patterns that songs in each mood are built on (pop's I-V-vi-IV, a minor
// i-VI-III-VII, a jazzy ii-V-I...), then each chord may get richer (sevenths, ninths, suspensions) the way that
// mood likes. Every chord is a bar long and has its root in the bass, an octave or two below the rest.
namespace Chords
{
    enum class Mood { any = 0, happy, sad, dreamy, dark, epic, chill };
    inline constexpr std::array<const char*, 7> moodNames { "Any mood", "Happy", "Sad", "Dreamy", "Dark", "Epic", "Chill" };

    // Key choices: "Any key", then C to B.
    inline constexpr int anyKey = -1;
    inline constexpr std::array<const char*, 12> sharpNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    inline constexpr std::array<const char*, 12> flatNames  { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    inline constexpr std::array<const char*, 12> keyNames   { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    inline constexpr std::array<int, 2> lengths { 4, 8 };
    inline constexpr int beatsPerChord = 4;
    inline constexpr int maxChords = 8, maxNotes = 7; // the bass plus up to six notes above it

    enum class Quality { major = 0, minor, diminished, sus2, sus4, major7, minor7, dominant7, major9, minor9, add9, minorAdd9, dominant9, halfDiminished };

    struct QualityInfo { const char* suffix; std::vector<int> intervals; bool minorThird; };
    inline const QualityInfo& info (Quality q)
    {
        static const std::array<QualityInfo, 14> table { {
            { "",        { 0, 4, 7 },          false },
            { "m",       { 0, 3, 7 },          true },
            { "dim",     { 0, 3, 6 },          true },
            { "sus2",    { 0, 2, 7 },          false },
            { "sus4",    { 0, 5, 7 },          false },
            { "maj7",    { 0, 4, 7, 11 },      false },
            { "m7",      { 0, 3, 7, 10 },      true },
            { "7",       { 0, 4, 7, 10 },      false },
            { "maj9",    { 0, 4, 7, 11, 14 },  false },
            { "m9",      { 0, 3, 7, 10, 14 },  true },
            { "add9",    { 0, 4, 7, 14 },      false },
            { "m(add9)", { 0, 3, 7, 14 },      true },
            { "9",       { 0, 4, 7, 10, 14 },  false },
            { "m7b5",    { 0, 3, 6, 10 },      true },
        } };
        return table[(size_t) q];
    }

    struct Chord
    {
        int degree = 0;                // semitones above the key's root (0 = the home chord)
        int root = 0;                  // pitch class, 0 = C
        Quality quality = Quality::major;
        std::vector<int> notes;        // MIDI notes, lowest first: the bass, then the voicing (C5 = 60, as in FL Studio)
    };

    struct Progression
    {
        int key = 0;                   // pitch class of the home note
        bool minor = false;
        Mood mood = Mood::happy;
        std::vector<Chord> chords;
    };

    // Whether a key is usually written with flats (F major, D minor...) or sharps.
    inline bool prefersFlats (int key, bool minor)
    {
        static constexpr std::array<bool, 12> major { false, true, false, true, false, true, false, false, true, false, true, false };
        static constexpr std::array<bool, 12> minorKeys { true, false, true, true, false, true, false, true, false, false, true, false };
        return minor ? minorKeys[(size_t) key] : major[(size_t) key];
    }

    inline juce::String noteName (int pitchClass, bool flats)
    {
        return (flats ? flatNames : sharpNames)[(size_t) (((pitchClass % 12) + 12) % 12)];
    }

    // "Am7", spelled for the key.
    inline juce::String chordName (const Chord& c, const Progression& p)
    {
        return noteName (c.root, prefersFlats (p.key, p.minor)) + info (c.quality).suffix;
    }

    // "A minor", "Eb major".
    inline juce::String keyName (const Progression& p)
    {
        return noteName (p.key, prefersFlats (p.key, p.minor)) + (p.minor ? " minor" : " major");
    }

    // The chord's place in the key as a Roman numeral: upper case for major chords, lower case for minor ones,
    // with a flat sign for notes outside the major (or, in a minor key, the natural minor) scale.
    inline juce::String numeral (const Chord& c, const Progression& p)
    {
        static constexpr std::array<const char*, 12> inMajor { "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII" };
        static constexpr std::array<const char*, 12> inMinor { "I", "bII", "II", "III", "#III", "IV", "#IV", "V", "VI", "#VI", "VII", "#VII" };
        juce::String text ((p.minor ? inMinor : inMajor)[(size_t) (((c.degree % 12) + 12) % 12)]);
        const auto& q = info (c.quality);
        if (q.minorThird)
        {
            const auto prefix = text.startsWithChar ('b') || text.startsWithChar ('#') ? text.substring (0, 1) : juce::String();
            text = prefix + text.substring (prefix.length()).toLowerCase();
        }
        if (c.quality == Quality::diminished)     text << juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")); // degree sign
        if (c.quality == Quality::halfDiminished) text << juce::String (juce::CharPointer_UTF8 ("\xc3\xb8"));
        if (c.quality == Quality::major7)                                      text << "maj7";
        if (c.quality == Quality::major9)                                      text << "maj9";
        if (c.quality == Quality::dominant7 || c.quality == Quality::minor7)   text << "7";
        if (c.quality == Quality::dominant9 || c.quality == Quality::minor9)   text << "9";
        if (c.quality == Quality::sus2 || c.quality == Quality::sus4)          text << info (c.quality).suffix;
        if (c.quality == Quality::add9 || c.quality == Quality::minorAdd9)     text << "add9";
        return text;
    }

    // ---- The patterns each mood is built on ----
    struct Step { int degree; Quality quality; };
    struct Pattern { bool minor; std::vector<Step> steps; };

    inline const std::vector<Pattern>& patternsFor (Mood mood)
    {
        using Q = Quality;
        static const std::vector<Pattern> happy {
            { false, { { 0, Q::major }, { 7, Q::major }, { 9, Q::minor }, { 5, Q::major } } },   // I V vi IV
            { false, { { 0, Q::major }, { 9, Q::minor }, { 5, Q::major }, { 7, Q::major } } },   // I vi IV V
            { false, { { 5, Q::major }, { 0, Q::major }, { 7, Q::major }, { 9, Q::minor } } },   // IV I V vi
            { false, { { 0, Q::major }, { 5, Q::major }, { 9, Q::minor }, { 7, Q::major } } },   // I IV vi V
            { false, { { 0, Q::major }, { 4, Q::minor }, { 5, Q::major }, { 7, Q::major } } },   // I iii IV V
            { false, { { 0, Q::major }, { 2, Q::minor }, { 5, Q::major }, { 7, Q::major } } },   // I ii IV V
        };
        static const std::vector<Pattern> sad {
            { true,  { { 0, Q::minor }, { 8, Q::major }, { 3, Q::major }, { 10, Q::major } } },  // i VI III VII
            { true,  { { 0, Q::minor }, { 5, Q::minor }, { 8, Q::major }, { 7, Q::minor } } },   // i iv VI v
            { true,  { { 0, Q::minor }, { 10, Q::major }, { 8, Q::major }, { 10, Q::major } } }, // i VII VI VII
            { true,  { { 8, Q::major }, { 5, Q::minor }, { 0, Q::minor }, { 7, Q::minor } } },   // VI iv i v
            { true,  { { 0, Q::minor }, { 3, Q::major }, { 5, Q::minor }, { 8, Q::major } } },   // i III iv VI
            { false, { { 9, Q::minor }, { 5, Q::major }, { 0, Q::major }, { 7, Q::major } } },   // vi IV I V (sad in a major key)
        };
        static const std::vector<Pattern> dreamy {
            { false, { { 0, Q::major7 }, { 4, Q::minor7 }, { 9, Q::minor7 }, { 5, Q::major7 } } },  // Imaj7 iii7 vi7 IVmaj7
            { false, { { 5, Q::major7 }, { 0, Q::major7 }, { 5, Q::major7 }, { 0, Q::major7 } } },  // IVmaj7 Imaj7, floating
            { false, { { 0, Q::major }, { 2, Q::major }, { 5, Q::major }, { 0, Q::major } } },      // I II IV I (a bright, lifted II)
            { false, { { 0, Q::major7 }, { 9, Q::minor7 }, { 4, Q::minor7 }, { 5, Q::major7 } } },  // Imaj7 vi7 iii7 IVmaj7
            { false, { { 5, Q::major7 }, { 4, Q::minor7 }, { 2, Q::minor7 }, { 0, Q::major7 } } },  // IVmaj7 iii7 ii7 Imaj7
        };
        static const std::vector<Pattern> dark {
            { true, { { 0, Q::minor }, { 1, Q::major }, { 0, Q::minor }, { 10, Q::major } } },   // i bII i VII
            { true, { { 0, Q::minor }, { 8, Q::major }, { 5, Q::minor }, { 7, Q::major } } },    // i VI iv V
            { true, { { 0, Q::minor }, { 5, Q::minor }, { 0, Q::minor }, { 7, Q::major } } },    // i iv i V
            { true, { { 0, Q::minor }, { 8, Q::major }, { 1, Q::major }, { 7, Q::major } } },    // i VI bII V
            { true, { { 0, Q::minor }, { 3, Q::major }, { 2, Q::diminished }, { 7, Q::major } } }, // i III ii° V
        };
        static const std::vector<Pattern> epic {
            { true,  { { 0, Q::minor }, { 8, Q::major }, { 3, Q::major }, { 10, Q::major } } },  // i VI III VII
            { true,  { { 8, Q::major }, { 10, Q::major }, { 0, Q::minor }, { 0, Q::minor } } },  // VI VII i i
            { true,  { { 0, Q::minor }, { 10, Q::major }, { 8, Q::major }, { 7, Q::major } } },  // i VII VI V
            { true,  { { 8, Q::major }, { 3, Q::major }, { 10, Q::major }, { 0, Q::minor } } },  // VI III VII i
            { false, { { 5, Q::major }, { 7, Q::major }, { 9, Q::minor }, { 9, Q::minor } } },   // IV V vi vi
        };
        static const std::vector<Pattern> chill {
            { false, { { 2, Q::minor7 }, { 7, Q::dominant7 }, { 0, Q::major7 }, { 0, Q::major7 } } },  // ii7 V7 Imaj7
            { false, { { 0, Q::major7 }, { 9, Q::minor7 }, { 2, Q::minor7 }, { 7, Q::dominant7 } } }, // Imaj7 vi7 ii7 V7
            { false, { { 5, Q::major7 }, { 4, Q::minor7 }, { 2, Q::minor7 }, { 0, Q::major7 } } },    // IVmaj7 iii7 ii7 Imaj7
            { true,  { { 0, Q::minor7 }, { 5, Q::minor7 }, { 10, Q::dominant7 }, { 3, Q::major7 } } }, // i7 iv7 VII7 IIImaj7
            { true,  { { 0, Q::minor9 }, { 5, Q::minor7 }, { 0, Q::minor9 }, { 5, Q::minor7 } } },    // i9 iv7, a lazy loop
            { false, { { 2, Q::minor9 }, { 7, Q::dominant9 }, { 0, Q::major9 }, { 9, Q::minor7 } } }, // ii9 V9 Imaj9 vi7
        };
        switch (mood)
        {
            case Mood::sad:    return sad;
            case Mood::dreamy: return dreamy;
            case Mood::dark:   return dark;
            case Mood::epic:   return epic;
            case Mood::chill:  return chill;
            case Mood::happy:
            case Mood::any:
            default:           return happy;
        }
    }

    // How often a plain chord becomes a richer one, in each mood.
    inline float richness (Mood mood)
    {
        switch (mood)
        {
            case Mood::happy:  return 0.15f;
            case Mood::sad:    return 0.3f;
            case Mood::dreamy: return 0.6f;
            case Mood::dark:   return 0.1f;
            case Mood::epic:   return 0.25f;
            case Mood::chill:  return 0.5f;
            default:           return 0.2f;
        }
    }

    // A richer version of a plain chord, in the mood's taste.
    inline Quality enrich (Quality q, int degree, bool minorKey, Mood mood, juce::Random& random)
    {
        const bool dominant = q == Quality::major && degree == 7;
        const auto pick = [&random] (std::initializer_list<Quality> options) { return *(options.begin() + random.nextInt ((int) options.size())); };

        if (mood == Mood::epic)
            return q == Quality::major ? pick ({ Quality::sus2, Quality::sus4, Quality::add9 }) : q == Quality::minor ? Quality::minorAdd9 : q;
        if (q == Quality::major)
        {
            if (dominant)
                return mood == Mood::chill ? pick ({ Quality::dominant7, Quality::dominant9 }) : pick ({ Quality::dominant7, Quality::sus4 });
            if (mood == Mood::happy)
                return pick ({ Quality::add9, Quality::sus2, Quality::major7 });
            return pick ({ Quality::major7, Quality::major9, Quality::add9 });
        }
        if (q == Quality::minor)
        {
            if (mood == Mood::dark)
                return Quality::minorAdd9;
            return pick ({ Quality::minor7, Quality::minor9, Quality::minorAdd9 });
        }
        if (q == Quality::major7 && (mood == Mood::dreamy || mood == Mood::chill))
            return Quality::major9;
        if (q == Quality::minor7 && (mood == Mood::dreamy || mood == Mood::chill))
            return Quality::minor9;
        if (q == Quality::diminished && minorKey)
            return Quality::halfDiminished;
        return q;
    }

    // ---- Voicing: each chord placed close to the one before, so the notes move as little as possible ----

    // Every way to stack the chord's notes (each inversion, in a few octaves) with the lowest note between
    // C4 and C5 (FL Studio names; MIDI 48 to 60) and the top below about G6. The one closest to `previous` wins;
    // with nothing before it, the one nearest the middle.
    inline std::vector<int> voice (int root, Quality quality, const std::vector<int>& previous)
    {
        std::vector<int> pitchClasses;
        for (int interval : info (quality).intervals)
        {
            const int pc = (root + interval) % 12;
            if (std::find (pitchClasses.begin(), pitchClasses.end(), pc) == pitchClasses.end())
                pitchClasses.push_back (pc);
        }

        std::vector<int> best;
        double bestCost = 1.0e9;
        const int n = (int) pitchClasses.size();
        for (int inversion = 0; inversion < n; ++inversion)
            for (int low = 48; low <= 60; ++low)
            {
                if (low % 12 != pitchClasses[(size_t) inversion])
                    continue;
                std::vector<int> notes { low };
                for (int i = 1; i < n; ++i)
                {
                    int next = notes.back() + 1;
                    while (next % 12 != pitchClasses[(size_t) ((inversion + i) % n)])
                        ++next;
                    notes.push_back (next);
                }
                if (notes.back() > 79)
                    continue;

                double cost = 0.0;
                if (previous.empty())
                {
                    cost = std::abs ((notes.front() + notes.back()) * 0.5 - 62.0);
                }
                else
                {
                    // Each note's distance to the nearest note of the last chord, both ways, so no voice jumps.
                    for (int note : notes)
                    {
                        int nearest = 99;
                        for (int p : previous)
                            nearest = std::min (nearest, std::abs (note - p));
                        cost += nearest;
                    }
                    for (int p : previous)
                    {
                        int nearest = 99;
                        for (int note : notes)
                            nearest = std::min (nearest, std::abs (note - p));
                        cost += nearest;
                    }
                    cost += 0.05 * std::abs ((notes.front() + notes.back()) * 0.5 - 62.0); // and drifts back toward the middle
                }
                if (cost < bestCost)
                {
                    bestCost = cost;
                    best = notes;
                }
            }
        return best;
    }

    // The bass: the chord's root, from E2 up to D#3 (FL Studio names; MIDI 28 to 39) so it sits under everything.
    inline int bassNote (int root)
    {
        int note = 36 + root;
        if (note > 39)
            note -= 12;
        return note;
    }

    inline void voiceAll (Progression& p)
    {
        std::vector<int> previous;
        for (auto& c : p.chords)
        {
            const auto upper = voice (c.root, c.quality, previous);
            c.notes.clear();
            c.notes.push_back (bassNote (c.root));
            c.notes.insert (c.notes.end(), upper.begin(), upper.end());
            previous = upper;
        }
    }

    // Rolls a progression. mood any picks one at random; key anyKey picks the key at random.
    inline Progression make (juce::Random& random, Mood mood = Mood::any, int key = anyKey, int length = 4)
    {
        Progression p;
        p.mood = mood == Mood::any ? (Mood) (1 + random.nextInt ((int) moodNames.size() - 1)) : mood;
        p.key = key == anyKey ? random.nextInt (12) : juce::jlimit (0, 11, key);
        length = length >= 8 ? 8 : 4;

        const auto& patterns = patternsFor (p.mood);
        const auto& first = patterns[(size_t) random.nextInt ((int) patterns.size())];
        p.minor = first.minor;

        // Eight chords: the pattern twice with different colors, or followed by another pattern in the same kind of key.
        std::vector<Step> steps = first.steps;
        if (length == 8)
        {
            const Pattern* second = &first;
            if (random.nextBool())
            {
                for (int tries = 0; tries < 8; ++tries)
                {
                    const auto& candidate = patterns[(size_t) random.nextInt ((int) patterns.size())];
                    if (candidate.minor == first.minor)
                    {
                        second = &candidate;
                        break;
                    }
                }
            }
            steps.insert (steps.end(), second->steps.begin(), second->steps.end());
        }

        const float rich = richness (p.mood);
        for (const auto& step : steps)
        {
            Chord c;
            c.degree = step.degree;
            c.root = (p.key + step.degree) % 12;
            c.quality = random.nextFloat() < rich ? enrich (step.quality, step.degree, p.minor, p.mood, random) : step.quality;
            p.chords.push_back (c);
        }
        voiceAll (p);
        return p;
    }

    // "A minor · Sad · 4 chords"
    inline juce::String title (const Progression& p)
    {
        return keyName (p) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + moodNames[(size_t) p.mood]
             + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String ((int) p.chords.size()) + " chords";
    }

    // ---- MIDI ----
    inline constexpr int ticksPerBeat = 96;

    // The progression as a standard MIDI file: one track, every chord a bar of 4/4, the bass a little louder.
    inline juce::MidiFile toMidi (const Progression& p, double bpm)
    {
        juce::MidiMessageSequence track;
        track.addEvent (juce::MidiMessage::textMetaEvent (3, "LAPiZ Chords"), 0.0);
        track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / juce::jlimit (20.0, 999.0, bpm))), 0.0);
        track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);

        double start = 0.0;
        const double length = (double) (beatsPerChord * ticksPerBeat);
        for (const auto& c : p.chords)
        {
            for (size_t i = 0; i < c.notes.size(); ++i)
            {
                const juce::uint8 velocity = i == 0 ? 96 : 84;
                track.addEvent (juce::MidiMessage::noteOn (1, c.notes[i], velocity), start);
                track.addEvent (juce::MidiMessage::noteOff (1, c.notes[i]), start + length);
            }
            start += length;
        }
        track.updateMatchedPairs();
        track.sort();

        juce::MidiFile file;
        file.setTicksPerQuarterNote (ticksPerBeat);
        file.addTrack (track);
        return file;
    }

    inline bool writeMidi (const Progression& p, double bpm, const juce::File& file)
    {
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out (file);
        return out.openedOk() && toMidi (p, bpm).writeTo (out);
    }

    // A file name like "LAPiZ Chords - A minor Sad.mid".
    inline juce::String fileName (const Progression& p)
    {
        return juce::File::createLegalFileName ("LAPiZ Chords - " + keyName (p) + " " + moodNames[(size_t) p.mood] + ".mid");
    }

    // ---- Saving with the project ----
    inline std::unique_ptr<juce::XmlElement> toXml (const Progression& p)
    {
        auto xml = std::make_unique<juce::XmlElement> ("Chords");
        xml->setAttribute ("key", p.key);
        xml->setAttribute ("minor", p.minor);
        xml->setAttribute ("mood", (int) p.mood);
        for (const auto& c : p.chords)
        {
            auto* e = xml->createNewChildElement ("Chord");
            e->setAttribute ("degree", c.degree);
            e->setAttribute ("root", c.root);
            e->setAttribute ("quality", (int) c.quality);
            juce::StringArray notes;
            for (int n : c.notes)
                notes.add (juce::String (n));
            e->setAttribute ("notes", notes.joinIntoString (" "));
        }
        return xml;
    }

    // False (and p untouched) if the XML isn't a sensible progression.
    inline bool fromXml (const juce::XmlElement& xml, Progression& p)
    {
        if (! xml.hasTagName ("Chords"))
            return false;
        Progression read;
        read.key = juce::jlimit (0, 11, xml.getIntAttribute ("key"));
        read.minor = xml.getBoolAttribute ("minor");
        read.mood = (Mood) juce::jlimit (1, (int) moodNames.size() - 1, xml.getIntAttribute ("mood", 1));
        for (auto* e : xml.getChildWithTagNameIterator ("Chord"))
        {
            if ((int) read.chords.size() >= maxChords)
                break;
            Chord c;
            c.degree = juce::jlimit (0, 11, e->getIntAttribute ("degree"));
            c.root = juce::jlimit (0, 11, e->getIntAttribute ("root"));
            c.quality = (Quality) juce::jlimit (0, 13, e->getIntAttribute ("quality"));
            for (auto& n : juce::StringArray::fromTokens (e->getStringAttribute ("notes"), " ", ""))
                if ((int) c.notes.size() < maxNotes)
                    c.notes.push_back (juce::jlimit (0, 127, n.getIntValue()));
            if (c.notes.empty())
                return false;
            read.chords.push_back (c);
        }
        if (read.chords.empty())
            return false;
        p = read;
        return true;
    }
}
