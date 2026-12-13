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
    inline constexpr int maxLineNotes = 8 * 16;          // a melody or bassline: at most sixteen notes a bar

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

    // How the chords are played: held for the bar, pulsing in eighths, strummed like a guitar, or one note at a time.
    // "Any style" picks one for each roll.
    enum class Style { any = 0, block, pulse, strum, arp };
    inline constexpr std::array<const char*, 5> styleNames { "Any style", "Block", "Pulse", "Strum", "Arp" };

    // A line over (or under) the chords: a melody, or a bassline that takes over the low end.
    enum class Line { none = 0, melody, bassline };
    inline constexpr std::array<const char*, 3> lineNames { "No line", "Melody", "Bassline" };

    // One note in time, in beats from the start (a bar is 4 beats).
    struct Note
    {
        int note = 60;
        double start = 0.0, length = 1.0;
        int velocity = 84;             // 1 to 127
        double end() const { return start + length; }
    };

    struct Progression
    {
        int key = 0;                   // pitch class of the home note
        bool minor = false;
        Mood mood = Mood::happy;
        Style style = Style::block;
        std::vector<Chord> chords;
        Line line = Line::none;
        std::vector<Note> lineNotes;   // the melody or bassline, when there is one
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
    inline Progression make (juce::Random& random, Mood mood = Mood::any, int key = anyKey, int length = 4, Style style = Style::block)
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
        p.style = style == Style::any ? (Style) (1 + random.nextInt ((int) styleNames.size() - 1)) : style;
        return p;
    }

    // ---- Notes in time: the chords in their style, and the line ----

    inline double totalBeats (const Progression& p) { return (double) (beatsPerChord * (int) p.chords.size()); }

    // Arps run in sixteenths for the brighter, busier moods and in eighths for the rest.
    inline double arpStep (Mood mood) { return mood == Mood::happy || mood == Mood::epic || mood == Mood::dark ? 0.25 : 0.5; }

    // The chords as notes, played in the progression's style. With a bassline, the chords leave the low root to it.
    inline std::vector<Note> chordNotes (const Progression& p)
    {
        std::vector<Note> out;
        const bool withBass = p.line != Line::bassline;
        for (size_t i = 0; i < p.chords.size(); ++i)
        {
            const auto& c = p.chords[i];
            if (c.notes.empty())
                continue;
            const double bar = (double) (beatsPerChord * (int) i);
            const std::vector<int> upper (c.notes.begin() + 1, c.notes.end());
            auto add = [&out] (int note, double start, double length, int velocity) { out.push_back ({ note, start, length, velocity }); };

            switch (p.style)
            {
                case Style::pulse:
                    // Eighths, the beats a little louder; the bass on beats 1 and 3.
                    if (withBass)
                        for (int half = 0; half < 2; ++half)
                            add (c.notes.front(), bar + 2.0 * half, 1.9, 96);
                    for (int k = 0; k < 8; ++k)
                        for (int n : upper)
                            add (n, bar + 0.5 * k, 0.42, k % 2 == 0 ? 88 : 70);
                    break;

                case Style::strum:
                {
                    // Down, down-up, up-down-up: down strums roll up from the lowest note, up strums come back down
                    // over the top three, softer. Each note rings until the next strum.
                    static constexpr double hits[] { 0.0, 1.0, 1.5, 2.5, 3.0, 3.5 };
                    if (withBass)
                        add (c.notes.front(), bar, 3.9, 96);
                    for (int h = 0; h < 6; ++h)
                    {
                        const bool down = h == 0 || h == 1 || h == 4;
                        const double next = h + 1 < 6 ? hits[h + 1] : 4.0;
                        std::vector<int> strings = upper;
                        if (! down)
                        {
                            strings.assign (upper.end() - juce::jmin ((int) upper.size(), 3), upper.end());
                            std::reverse (strings.begin(), strings.end());
                        }
                        for (size_t n = 0; n < strings.size(); ++n)
                        {
                            const double start = bar + hits[h] + 0.035 * (double) n;
                            add (strings[n], start, juce::jmax (0.1, bar + next - 0.04 - start), down ? 90 - 3 * (int) n : 68);
                        }
                    }
                    break;
                }

                case Style::arp:
                {
                    // Up and back down through the notes above the bass, which holds the bar.
                    if (withBass)
                        add (c.notes.front(), bar, 3.9, 92);
                    std::vector<int> order = upper;
                    for (int n = (int) upper.size() - 2; n >= 1; --n)
                        order.push_back (upper[(size_t) n]);
                    const double step = arpStep (p.mood);
                    const int steps = juce::roundToInt (4.0 / step);
                    for (int k = 0; k < steps && ! order.empty(); ++k)
                        add (order[(size_t) k % order.size()], bar + step * k, step * 0.9, k % juce::roundToInt (1.0 / step) == 0 ? 90 : 76);
                    break;
                }

                case Style::any:
                case Style::block:
                default:
                    for (size_t n = 0; n < c.notes.size(); ++n)
                        if (n > 0 || withBass)
                            add (c.notes[n], bar, (double) beatsPerChord, n == 0 ? 96 : 84);
                    break;
            }
        }
        return out;
    }

    // Everything that plays: the chords in their style, then the line.
    inline std::vector<Note> allNotes (const Progression& p)
    {
        auto out = chordNotes (p);
        out.insert (out.end(), p.lineNotes.begin(), p.lineNotes.end());
        return out;
    }

    // The key's scale: major, or natural minor.
    inline bool inScale (int note, const Progression& p)
    {
        static constexpr std::array<bool, 12> major { true, false, true, false, true, true, false, true, false, true, false, true };
        static constexpr std::array<bool, 12> minor { true, false, true, true, false, true, false, true, true, false, true, false };
        const int degree = (((note - p.key) % 12) + 12) % 12;
        return (p.minor ? minor : major)[(size_t) degree];
    }

    inline bool inChord (int note, const Chord& c)
    {
        for (int interval : info (c.quality).intervals)
            if ((((note - c.root - interval) % 12) + 12) % 12 == 0)
                return true;
        return false;
    }

    // The scale note `steps` scale steps from `note` (up when positive).
    inline int scaleStep (int note, int steps, const Progression& p)
    {
        int n = note;
        while (! inScale (n, p))
            --n;
        for (int s = 0; s < std::abs (steps); ++s)
        {
            n += steps > 0 ? 1 : -1;
            while (! inScale (n, p))
                n += steps > 0 ? 1 : -1;
        }
        return n;
    }

    // The chord's note nearest `target` (ties go up), optionally within lo..hi.
    inline int nearestChordTone (const Chord& c, int target, int lo = 0, int hi = 127)
    {
        int best = target, bestDistance = 999;
        for (int n = juce::jmax (lo, target - 12); n <= juce::jmin (hi, target + 12); ++n)
            if (inChord (n, c) && std::abs (n - target) < bestDistance)
            {
                best = n;
                bestDistance = std::abs (n - target);
            }
        return best;
    }

    inline constexpr int melodyLow = 65, melodyHigh = 88; // F4 to E6 in FL Studio's names: above the chords
    inline constexpr int bassLow = 28, bassHigh = 47;

    // A melody that fits the chords: chord notes on the strong beats (1 and 3), scale steps between them, a
    // rhythm that comes back like a phrase does (A A B A), and an ending on a note of the last chord.
    inline std::vector<Note> makeMelody (juce::Random& random, const Progression& p)
    {
        using Rhythm = std::vector<double>;
        static const std::vector<Rhythm> sparse { { 0.0, 2.0 }, { 0.0, 1.5, 3.0 }, { 0.0, 3.0 }, { 0.0, 1.0, 2.0 }, { 0.0, 2.0, 3.0 } };
        static const std::vector<Rhythm> medium { { 0.0, 1.0, 1.5, 2.0, 3.0 }, { 0.0, 0.5, 1.0, 2.0, 3.0 }, { 0.0, 1.5, 2.0, 2.5, 3.0 },
                                                  { 0.0, 1.0, 2.0, 2.5, 3.0, 3.5 }, { 0.0, 1.5, 2.5, 3.0 } };
        static const std::vector<Rhythm> busy   { { 0.0, 0.5, 1.0, 1.5, 2.0, 3.0 }, { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 },
                                                  { 0.0, 0.75, 1.5, 2.0, 2.5, 3.0 }, { 0.0, 0.5, 1.5, 2.0, 2.5, 3.5 } };
        const bool calm = p.mood == Mood::dreamy || p.mood == Mood::chill || p.mood == Mood::sad;
        const bool lively = p.mood == Mood::happy || p.mood == Mood::epic;
        auto pick = [&] () -> const Rhythm&
        {
            const float r = random.nextFloat();
            const auto& set = calm ? (r < 0.55f ? sparse : medium) : lively ? (r < 0.5f ? medium : busy) : (r < 0.7f ? medium : sparse);
            return set[(size_t) random.nextInt ((int) set.size())];
        };
        const Rhythm a = pick(), b = pick();
        static const Rhythm ending { 0.0, 1.0, 2.0 };

        std::vector<Note> out;
        const int bars = (int) p.chords.size();
        int previous = nearestChordTone (p.chords.front(), 72 + random.nextInt (5), melodyLow, melodyHigh);
        int direction = random.nextBool() ? 1 : -1;
        for (int bar = 0; bar < bars; ++bar)
        {
            const auto& chord = p.chords[(size_t) bar];
            const bool last = bar == bars - 1;
            const auto& rhythm = last ? ending : (bar % 4 == 2 ? b : a);
            // Now and then a phrase breathes: the bar before the turn-around drops its last note.
            const bool rest = ! last && bar % 4 == 1 && rhythm.size() > 2 && random.nextFloat() < 0.35f;
            const int count = (int) rhythm.size() - (rest ? 1 : 0);
            for (int k = 0; k < count; ++k)
            {
                const double at = rhythm[(size_t) k];
                const bool strong = at == 0.0 || at == 2.0;
                int note;
                if (last && k == count - 1)
                {
                    // The ending: the home note if the last chord has it, else the chord's nearest note.
                    note = nearestChordTone (chord, previous, melodyLow, melodyHigh);
                    if (inChord (p.key, chord))
                        for (int n = melodyLow, best = 999; n <= melodyHigh; ++n)
                            if ((n - p.key) % 12 == 0 && std::abs (n - previous) < best)
                            {
                                note = n;
                                best = std::abs (n - previous);
                            }
                }
                else if (strong)
                {
                    // A chord note near the last one, leaning the way the line is going.
                    note = nearestChordTone (chord, previous + direction * (1 + random.nextInt (3)), melodyLow, melodyHigh);
                }
                else
                {
                    const float r = random.nextFloat();
                    if (r < 0.25f)
                        direction = -direction;
                    note = r > 0.92f ? previous : scaleStep (previous, direction * (r > 0.78f ? 2 : 1), p);
                }
                if (note < melodyLow || note > melodyHigh)
                {
                    direction = note < melodyLow ? 1 : -1;
                    note = strong ? nearestChordTone (chord, previous + direction * 2, melodyLow, melodyHigh)
                                  : scaleStep (previous, direction, p);
                }
                note = juce::jlimit (melodyLow, melodyHigh, note);

                const double next = k + 1 < count ? rhythm[(size_t) k + 1] : (rest ? rhythm.back() : 4.0);
                const double start = bar * 4.0 + at;
                const double length = last && k == count - 1 ? 4.0 - at - 0.1 : juce::jmin (2.0, next - at - 0.06);
                out.push_back ({ note, start, length, juce::jlimit (1, 127, (strong ? 92 : 78) + random.nextInt (7) - 3) });
                previous = note;
            }
        }
        return out;
    }

    // A bassline on the chords' roots, in one groove for the whole progression (the mood picks which), with fifths,
    // octaves and a step into the next chord's root at the end of the bar.
    inline std::vector<Note> makeBassline (juce::Random& random, const Progression& p)
    {
        enum Role { root, fifth, octave, approach };
        struct Hit { double at, length; Role role; };
        using Groove = std::vector<Hit>;
        static const Groove simple   { { 0.0, 1.9, root }, { 2.0, 1.4, root }, { 3.5, 0.45, approach } };
        static const Groove bounce   { { 0.0, 0.45, root }, { 0.5, 0.45, octave }, { 1.0, 0.45, root }, { 1.5, 0.45, octave },
                                       { 2.0, 0.45, root }, { 2.5, 0.45, octave }, { 3.0, 0.45, root }, { 3.5, 0.45, approach } };
        static const Groove syncopated { { 0.0, 0.7, root }, { 0.75, 0.7, root }, { 1.5, 0.9, fifth }, { 2.5, 0.45, root },
                                         { 3.0, 0.45, octave }, { 3.5, 0.45, approach } };
        static const Groove held     { { 0.0, 3.9, root } };
        static const Groove rootFifth { { 0.0, 1.4, root }, { 1.5, 0.9, fifth }, { 2.5, 0.9, root }, { 3.5, 0.45, approach } };
        static const Groove driving  { { 0.0, 0.45, root }, { 0.5, 0.45, root }, { 1.0, 0.45, root }, { 1.5, 0.45, root },
                                       { 2.0, 0.45, root }, { 2.5, 0.45, root }, { 3.0, 0.45, root }, { 3.5, 0.45, approach } };

        std::vector<const Groove*> choices;
        switch (p.mood)
        {
            case Mood::happy:  choices = { &bounce, &syncopated, &rootFifth, &driving }; break;
            case Mood::epic:   choices = { &driving, &bounce, &rootFifth }; break;
            case Mood::dark:   choices = { &syncopated, &driving, &simple }; break;
            case Mood::sad:    choices = { &simple, &held, &rootFifth }; break;
            case Mood::any:
            case Mood::dreamy:
            case Mood::chill:
            default:           choices = { &simple, &held, &rootFifth, &syncopated }; break;
        }
        const auto& groove = *choices[(size_t) random.nextInt ((int) choices.size())];

        std::vector<Note> out;
        const int bars = (int) p.chords.size();
        for (int bar = 0; bar < bars; ++bar)
        {
            const auto& chord = p.chords[(size_t) bar];
            const int low = bassNote (chord.root);
            const int nextRoot = bar + 1 < bars ? bassNote (p.chords[(size_t) bar + 1].root) : bassNote (p.key);
            const bool last = bar == bars - 1;
            for (const auto& hit : groove)
            {
                int note = low;
                switch (hit.role)
                {
                    case fifth:    note = inChord (low + 7, chord) ? low + 7 : low + 12; break;
                    case octave:   note = low + 12; break;
                    case approach:
                        // A scale step (or a half step) into the next root, from whichever side is nearer.
                        if (last)
                            note = low + 7;
                        else if (nextRoot == low)
                            note = low + 12;
                        else
                        {
                            const int fromBelow = scaleStep (nextRoot, -1, p), fromAbove = scaleStep (nextRoot, 1, p);
                            note = std::abs (fromBelow - low) <= std::abs (fromAbove - low) ? fromBelow : fromAbove;
                        }
                        break;
                    case root:
                    default:       break;
                }
                if (last && hit.at == 0.0 && groove.size() > 1)
                {
                    out.push_back ({ low, bar * 4.0, 3.9, 100 }); // the last bar rings out on the root
                    break;
                }
                note = juce::jlimit (bassLow, bassHigh, note);
                const bool onBeat = std::abs (hit.at - std::round (hit.at)) < 0.01;
                out.push_back ({ note, bar * 4.0 + hit.at, hit.length, juce::jlimit (1, 127, (onBeat ? 100 : 86) + random.nextInt (7) - 3) });
            }
        }
        return out;
    }

    // Gives the progression a new line of the given kind (or takes it away with Line::none).
    inline void rollLine (juce::Random& random, Progression& p, Line kind)
    {
        p.line = p.chords.empty() ? Line::none : kind;
        p.lineNotes = p.line == Line::melody ? makeMelody (random, p) : p.line == Line::bassline ? makeBassline (random, p) : std::vector<Note>();
    }

    // "A minor · Sad · 4 chords"
    inline juce::String title (const Progression& p)
    {
        return keyName (p) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + moodNames[(size_t) p.mood]
             + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String ((int) p.chords.size()) + " chords";
    }

    // ---- MIDI ----
    inline constexpr int ticksPerBeat = 96;

    // Notes as a standard MIDI file: one track, 4/4 at the song's tempo.
    inline juce::MidiFile toMidi (const std::vector<Note>& notes, double bpm, const juce::String& name)
    {
        juce::MidiMessageSequence track;
        track.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0.0);
        track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / juce::jlimit (20.0, 999.0, bpm))), 0.0);
        track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
        for (const auto& n : notes)
        {
            const double on = std::round (n.start * ticksPerBeat), off = juce::jmax (on + 1.0, std::round (n.end() * ticksPerBeat));
            track.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) juce::jlimit (1, 127, n.velocity)), on);
            track.addEvent (juce::MidiMessage::noteOff (1, n.note), off);
        }
        track.sort();
        track.updateMatchedPairs();

        juce::MidiFile file;
        file.setTicksPerQuarterNote (ticksPerBeat);
        file.addTrack (track);
        return file;
    }

    // The chords, in their style, as a MIDI file.
    inline juce::MidiFile toMidi (const Progression& p, double bpm) { return toMidi (chordNotes (p), bpm, "LAPiZ Chords"); }

    // The melody or bassline as a MIDI file of its own, to drop on another instrument.
    inline juce::MidiFile lineToMidi (const Progression& p, double bpm) { return toMidi (p.lineNotes, bpm, juce::String ("LAPiZ ") + lineNames[(size_t) p.line]); }

    inline bool writeMidi (const juce::MidiFile& midi, const juce::File& file)
    {
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out (file);
        return out.openedOk() && midi.writeTo (out);
    }

    inline bool writeMidi (const Progression& p, double bpm, const juce::File& file) { return writeMidi (toMidi (p, bpm), file); }

    // A file name like "LAPiZ Chords - A minor Sad.mid", or "LAPiZ Melody - A minor Sad.mid" for the line.
    inline juce::String fileName (const Progression& p, bool line = false)
    {
        const juce::String what = line ? juce::String (lineNames[(size_t) p.line]) : juce::String ("Chords");
        return juce::File::createLegalFileName ("LAPiZ " + what + " - " + keyName (p) + " " + moodNames[(size_t) p.mood] + ".mid");
    }

    // ---- Saving with the project ----
    inline std::unique_ptr<juce::XmlElement> toXml (const Progression& p)
    {
        auto xml = std::make_unique<juce::XmlElement> ("Chords");
        xml->setAttribute ("key", p.key);
        xml->setAttribute ("minor", p.minor);
        xml->setAttribute ("mood", (int) p.mood);
        xml->setAttribute ("style", (int) p.style);
        xml->setAttribute ("line", (int) p.line);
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
        for (const auto& n : p.lineNotes)
        {
            auto* e = xml->createNewChildElement ("Note");
            e->setAttribute ("note", n.note);
            e->setAttribute ("start", n.start);
            e->setAttribute ("length", n.length);
            e->setAttribute ("velocity", n.velocity);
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
        // Projects from before styles and lines play as held chords with no line.
        read.style = (Style) juce::jlimit (1, (int) styleNames.size() - 1, xml.getIntAttribute ("style", (int) Style::block));
        read.line = (Line) juce::jlimit (0, (int) lineNames.size() - 1, xml.getIntAttribute ("line", 0));
        const double beats = totalBeats (read);
        for (auto* e : xml.getChildWithTagNameIterator ("Note"))
        {
            if ((int) read.lineNotes.size() >= maxLineNotes)
                break;
            Note n;
            n.note = juce::jlimit (0, 127, e->getIntAttribute ("note", 60));
            n.start = juce::jlimit (0.0, beats, e->getDoubleAttribute ("start"));
            n.length = juce::jlimit (0.01, beats - n.start + 0.01, e->getDoubleAttribute ("length", 1.0));
            n.velocity = juce::jlimit (1, 127, e->getIntAttribute ("velocity", 84));
            read.lineNotes.push_back (n);
        }
        if (read.lineNotes.empty())
            read.line = Line::none;
        p = read;
        return true;
    }
}
