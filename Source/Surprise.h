#pragma once

#include <array>
#include <vector>
#include <juce_core/juce_core.h>
#include "Circuits.h"
#include "FactoryPresets.h"

// "Surprise me" (the die): makes a new sound at random, but always a musical one in LAPiZ's style. It picks a
// kind of sound first (pad, pluck, keys, bell, lead, bass, arp or texture), then a character for it (the
// wavetable, how it moves, its effects), then every setting within ranges that suit that kind, the same way the
// built-in presets are made. Settings it doesn't mention stay at their defaults, like a built-in preset.
namespace Surprise
{
    // What kind of sound to make. "anything" picks one at random, mostly pads and plucks.
    enum class Kind { anything = 0, pad, pluck, keys, bell, lead, bass, arp, texture };
    inline constexpr std::array<const char*, 9> kindNames { "Anything", "Pads", "Plucks", "Keys", "Bells", "Leads",
                                                            "Basses", "Arps", "Textures" };

    // Locks: parts of the sound the die keeps while it rolls the rest. A bit for each part.
    enum Lock { lockWave = 1, lockEnvelope = 2, lockFilter = 4, lockMovement = 8, lockThickness = 16, lockEffects = 32 };
    inline constexpr int numLocks = 6;
    inline constexpr std::array<const char*, numLocks> lockNames { "Wave", "Envelope", "Filter", "Movement", "Thickness", "Effects" };

    // The controls each lock keeps (the Wave lock also keeps the wavetable itself).
    inline const std::vector<const char*>& lockedControls (int lockIndex)
    {
        static const std::array<std::vector<const char*>, numLocks> controls { {
            { "position" },
            { "attack", "decay", "sustain", "release" },
            { "filterType", "cutoff", "resonance", "filterSlope", "circuit", "lowCut",
              "fenvAttack", "fenvDecay", "fenvSustain", "fenvRelease", "fenvAmount" },
            { "lfoShape", "lfoTarget", "lfoAmount", "lfoSync", "lfoRate", "lfoDivision", "lfoRetrigger", "glide", "mono" },
            { "analog", "sub", "unisonVoices", "unisonDetune", "unisonWidth" },
            { "distOn", "distDrive", "distTone", "distMix", "chorusOn", "chorusRate", "chorusDepth", "chorusMix",
              "delayOn", "delayDivision", "delayFeedback", "delayMix", "reverbOn", "reverbSize", "reverbDamping", "reverbMix",
              "tapeOn", "tapeWarmth", "tapeWobble", "tapeHiss", "halfTimeOn", "halfTimeLength", "distCircuit" },
        } };
        return controls[(size_t) juce::jlimit (0, numLocks - 1, lockIndex)];
    }

    // For make()'s lockedTable when the kept wavetable is a drawing or a file, not one of the built-in tables.
    inline constexpr int customTable = 1000;

    struct Sound
    {
        juce::String name;   // e.g. "Velvet Bloom"
        int table = 0;       // index into FactoryTables::list
        std::vector<std::pair<juce::String, float>> settings; // parameter id, real value
    };

    // lockedTable: the wavetable the Wave lock keeps (a built-in table's index, or customTable), or -1 to pick one.
    inline Sound make (juce::Random& random, Kind wanted = Kind::anything, int lockedTable = -1)
    {
        using namespace FactoryPresets;

        auto between = [&random] (float low, float high) { return low + random.nextFloat() * (high - low); };
        // For times and frequencies: even spread on a log scale, so 100 ms and 1 s are equally likely.
        auto logBetween = [&random] (float low, float high) { return low * std::pow (high / low, random.nextFloat()); };
        auto chance = [&random] (float probability) { return random.nextFloat() < probability; };
        auto pick = [&random] (std::initializer_list<int> options)
        {
            return *(options.begin() + random.nextInt ((int) options.size()));
        };
        auto pickFloat = [&random] (std::initializer_list<float> options)
        {
            return *(options.begin() + random.nextInt ((int) options.size()));
        };

        Sound sound;
        auto set = [&sound] (const char* id, float value) { sound.settings.emplace_back (id, value); };

        enum { pad = (int) Kind::pad, pluck, keys, bell, lead, bass, arp, texture };
        const float roll = random.nextFloat(); // drawn even when the kind is chosen, so a seed always makes the same "anything" sound
        const int kind = wanted != Kind::anything ? (int) wanted
                       : roll < 0.24f ? pad : roll < 0.42f ? pluck : roll < 0.53f ? keys : roll < 0.60f ? bell
                       : roll < 0.70f ? lead : roll < 0.79f ? bass : roll < 0.90f ? arp : texture;
        const bool slow = kind == pad || kind == texture; // notes that swell in and ring on

        // The wavetable. Bitcrush and Sync Saw are the edgiest, so they turn up least.
        switch (kind)
        {
            case pad:     sound.table = pick ({ softSaw, softSaw, wavefold, pulseWidth, basicShapes, syncSaw }); break;
            case pluck:   sound.table = pick ({ basicShapes, basicShapes, wavefold, fmMetal, pulseWidth, bitcrush }); break;
            case keys:    sound.table = pick ({ pulseWidth, softSaw, basicShapes, fmMetal }); break;
            case bell:    sound.table = pick ({ fmMetal, fmMetal, wavefold }); break;
            case lead:    sound.table = pick ({ softSaw, basicShapes, syncSaw, pulseWidth }); break;
            case bass:    sound.table = pick ({ basicShapes, basicShapes, pulseWidth, wavefold, softSaw }); break;
            case arp:     sound.table = pick ({ basicShapes, fmMetal, wavefold, pulseWidth, syncSaw }); break;
            case texture: sound.table = pick ({ softSaw, wavefold, fmMetal, bitcrush, syncSaw }); break;
        }
        if (lockedTable >= 0)
            sound.table = lockedTable; // the level below then suits the table you kept

        // On Basic Shapes, basses sit on the saw or square, the shapes with the most weight.
        if (kind == bass && sound.table == basicShapes)
            set ("position", pickFloat ({ saw, saw, square }));
        else
            set ("position", between (0.0f, 1.0f));
        set ("analog", between (0.15f, kind == bass ? 0.85f : 0.7f));

        // How each note starts and ends, and the filter.
        int voices = 1;
        float width = between (0.7f, 1.0f);
        switch (kind)
        {
            case pad:
                set ("attack", logBetween (0.4f, 1.5f));  set ("decay", logBetween (0.8f, 2.0f));
                set ("sustain", between (0.6f, 0.9f));     set ("release", logBetween (1.5f, 3.0f));
                set ("cutoff", logBetween (1200.0f, 5000.0f)); set ("resonance", between (0.0f, 0.2f));
                voices = 3 + random.nextInt (4);           // 3 to 6 copies
                if (chance (0.25f))
                {
                    // A slow bloom: the filter opens as the note swells.
                    set ("fenvAmount", between (0.2f, 0.45f)); set ("fenvAttack", logBetween (1.0f, 4.0f));
                    set ("fenvSustain", 1.0f); set ("fenvRelease", 2.5f);
                }
                break;
            case pluck:
                set ("attack", logBetween (0.001f, 0.005f)); set ("decay", logBetween (0.15f, 0.6f));
                set ("sustain", between (0.0f, 0.15f));       set ("release", logBetween (0.2f, 0.6f));
                set ("cutoff", logBetween (700.0f, 3500.0f)); set ("resonance", between (0.0f, 0.4f));
                set ("fenvAmount", between (0.2f, 0.5f)); set ("fenvAttack", 0.001f);
                set ("fenvDecay", logBetween (0.1f, 0.3f)); set ("fenvSustain", 0.0f);
                voices = 1 + random.nextInt (2);
                break;
            case keys:
                set ("attack", logBetween (0.002f, 0.02f)); set ("decay", logBetween (0.5f, 1.5f));
                set ("sustain", between (0.3f, 0.6f));      set ("release", logBetween (0.3f, 0.8f));
                set ("cutoff", logBetween (1500.0f, 5000.0f)); set ("resonance", between (0.0f, 0.2f));
                voices = 1 + random.nextInt (3);
                break;
            case bell:
                set ("attack", 0.001f);                      set ("decay", logBetween (1.0f, 2.5f));
                set ("sustain", 0.0f);                       set ("release", logBetween (1.0f, 2.0f));
                set ("cutoff", logBetween (4000.0f, 8000.0f));
                if (chance (0.4f))
                    set ("lowCut", logBetween (150.0f, 350.0f)); // airy, with the lows taken out
                break;
            case lead:
                set ("attack", logBetween (0.01f, 0.05f)); set ("decay", 0.3f);
                set ("sustain", between (0.6f, 0.8f));     set ("release", logBetween (0.2f, 0.4f));
                set ("cutoff", logBetween (1500.0f, 4000.0f)); set ("resonance", between (0.0f, 0.3f));
                voices = 1 + random.nextInt (2);
                if (chance (0.4f))
                {
                    set ("mono", 1.0f); set ("glide", logBetween (0.04f, 0.15f)); // one note at a time, sliding between them
                }
                break;
            case bass:
                // Thick and solid: one note at a time, a sub underneath, and copies kept close to the middle.
                set ("attack", logBetween (0.003f, 0.01f)); set ("decay", logBetween (0.2f, 0.6f));
                set ("sustain", between (0.6f, 1.0f));      set ("release", logBetween (0.1f, 0.25f));
                set ("cutoff", logBetween (500.0f, 1400.0f)); set ("resonance", between (0.0f, 0.4f));
                set ("mono", 1.0f); set ("sub", between (0.2f, 0.5f));
                if (chance (0.6f))
                    set ("glide", logBetween (0.03f, 0.1f));
                if (chance (0.35f))
                {
                    set ("fenvAmount", between (0.2f, 0.45f)); set ("fenvAttack", 0.001f); // a little bite at the start
                    set ("fenvDecay", logBetween (0.1f, 0.3f)); set ("fenvSustain", 0.1f);
                }
                if (chance (0.25f))
                    set ("filterSlope", 1.0f);
                voices = 1 + random.nextInt (3);
                width = between (0.1f, 0.25f);
                break;
            case arp:
                // Short notes with a tempo-synced echo, so a few notes become a pattern.
                set ("attack", logBetween (0.001f, 0.004f)); set ("decay", logBetween (0.15f, 0.5f));
                set ("sustain", between (0.0f, 0.1f));       set ("release", logBetween (0.2f, 0.5f));
                set ("cutoff", logBetween (1500.0f, 5000.0f)); set ("resonance", between (0.0f, 0.3f));
                set ("fenvAmount", between (0.15f, 0.4f)); set ("fenvAttack", 0.001f);
                set ("fenvDecay", logBetween (0.08f, 0.25f)); set ("fenvSustain", 0.0f);
                voices = 1 + random.nextInt (2);
                break;
            case texture:
                // Slow, wide and moving: a drone or atmosphere.
                set ("attack", logBetween (1.0f, 3.5f)); set ("sustain", between (0.8f, 1.0f));
                set ("release", logBetween (2.0f, 4.0f));
                set ("cutoff", logBetween (900.0f, 3000.0f)); set ("resonance", between (0.1f, 0.35f));
                voices = 4 + random.nextInt (5);           // 4 to 8 copies
                set ("unisonDetune", between (0.4f, 0.8f));
                width = 1.0f;
                break;
            default: break;
        }

        // The filter circuit: the Ladder, fat and round, suits basses and leads most. They get the full four stages (steep);
        // pads and textures keep the gentler two, so their many copies stay soft and open.
        const float ladderChance = kind == bass ? 0.55f : kind == lead ? 0.45f : kind == pluck || kind == arp ? 0.35f
                                 : kind == bell ? 0.0f : 0.25f;
        const bool ladderCircuit = chance (ladderChance);
        if (ladderCircuit)
        {
            // Some of those get the Diode instead: squelchy, made for basses and acid lines.
            const bool diode = chance (kind == bass ? 0.4f : kind == lead || kind == arp ? 0.3f : 0.15f);
            set ("circuit", (float) (diode ? Circuits::diode : Circuits::ladder));
            if (! slow)
            {
                set ("filterSlope", 1.0f);
                // Four stages cut harder above the cutoff, so it opens a little further to keep the same brightness.
                for (auto& [id, value] : sound.settings)
                    if (id == "cutoff")
                        value = std::min (value * 1.5f, 12000.0f);
            }
        }

        if (voices > 1)
        {
            set ("unisonVoices", (float) voices);
            if (kind != texture)
                set ("unisonDetune", kind == bass ? between (0.15f, 0.3f) : between (0.15f, 0.35f));
            set ("unisonWidth", width);
        }

        // Movement: what the LFO moves, and how.
        if (kind == lead)
        {
            set ("lfoTarget", toPitch); set ("lfoAmount", between (0.004f, 0.012f)); // a gentle vibrato
            set ("lfoSync", 0.0f); set ("lfoRate", between (4.5f, 6.0f));
        }
        else if (slow || (kind == keys && chance (0.3f)))
        {
            const float target = kind == keys ? toVolume : pickFloat ({ toWaveShape, toWaveShape, toBrightness });
            set ("lfoTarget", target);
            set ("lfoShape", pickFloat ({ lfoSine, lfoSine, lfoTriangle, lfoRandom }));
            set ("lfoAmount", target == toBrightness ? between (0.05f, 0.15f) : target == toVolume ? between (0.08f, 0.15f) : between (0.1f, 0.4f));
            set ("lfoSync", 0.0f);
            set ("lfoRate", target == toVolume ? between (4.0f, 6.5f) : logBetween (0.05f, 0.4f)); // a tremolo, or a slow drift
        }
        else if (kind == bass && chance (0.3f))
        {
            // A wobble, in time with the song.
            set ("lfoTarget", toBrightness); set ("lfoShape", pickFloat ({ lfoSine, lfoTriangle }));
            set ("lfoAmount", between (0.3f, 0.55f)); set ("lfoDivision", pickFloat ({ div1_4, div1_8, div1_8D }));
        }
        else if ((kind == pluck || kind == arp) && chance (0.25f))
        {
            set ("lfoTarget", toWaveShape); set ("lfoAmount", between (0.1f, 0.3f));
            set ("lfoSync", 0.0f); set ("lfoRate", logBetween (0.1f, 0.8f));
        }

        // Effects: mostly space and shimmer, some warmth and grit now and then.
        if (kind != bass && chance (kind == pad || kind == keys || kind == texture ? 0.6f : 0.25f))
        {
            set ("chorusOn", 1.0f); set ("chorusDepth", between (0.3f, 0.7f)); set ("chorusMix", between (0.3f, 0.6f));
            if (chance (0.3f))
                set ("chorusRate", between (0.2f, 0.9f));
        }
        if (kind == arp || (kind != bass && chance (kind == pluck || kind == lead ? 0.6f : 0.25f)))
        {
            set ("delayOn", 1.0f);
            set ("delayDivision", (float) pick ({ (int) div1_8, (int) div1_8D, (int) div1_16, (int) div1_4, (int) div1_4D, (int) div1_16D }));
            set ("delayFeedback", between (0.25f, kind == arp ? 0.55f : 0.5f)); set ("delayMix", between (0.15f, kind == arp ? 0.35f : 0.3f));
        }
        if (kind != bass && chance (slow || kind == bell ? 1.0f : 0.8f))
        {
            set ("reverbOn", 1.0f); set ("reverbSize", between (0.5f, kind == texture ? 1.0f : 0.9f));
            set ("reverbDamping", between (0.3f, 0.6f)); set ("reverbMix", between (0.2f, slow ? 0.55f : 0.35f));
        }
        if (chance (kind == bass ? 0.5f : 0.1f))
        {
            set ("distOn", 1.0f); set ("distDrive", between (0.15f, 0.4f)); set ("distMix", between (0.3f, 0.6f));
            if (chance (0.45f))
                set ("distCircuit", (float) 1); // Overdrive (Effects.h): the lows stay clean under it
        }
        if (chance (kind == bass || slow || kind == keys ? 0.3f : 0.12f))
        {
            set ("tapeOn", 1.0f); set ("tapeWarmth", between (0.4f, 0.8f));
            set ("tapeWobble", kind == bass ? between (0.0f, 0.1f) : between (0.05f, 0.5f));
            set ("tapeHiss", slow ? between (0.0f, 0.3f) : 0.0f);
        }
        if (kind == texture && chance (0.2f))
        {
            set ("halfTimeOn", 1.0f); set ("halfTimeLength", 1.0f); // the whole sound slowed to half speed, an octave down
        }

        // Volume: about where the built-in presets on this wavetable sit, a little lower to be safe.
        // (The tests play hundreds of these and check none is too loud or too quiet.)
        float volume = 0.6f;
        switch (sound.table)
        {
            case wavefold: case fmMetal: volume = 0.42f; break;
            case pulseWidth:             volume = 0.52f; break;
            case bitcrush:               volume = 0.6f;  break;
            default:                     volume = 0.6f;  break;
        }
        if (kind == pad)
            volume *= 0.7f; // many copies plus chorus stack up (and Analog makes every note a little different), so they need more room
        if (kind == texture)
            volume *= 0.9f; // like pads, but they swell in more slowly
        if (kind == arp)
            volume *= 1.05f; // short notes, a touch fuller (more would let their sharp starts peak too high)
        if (kind == keys)
            volume *= 0.88f; // a hard key strike with a few copies can peak high
        if (kind == lead)
            volume *= 0.9f;  // the same for a lead's start, with copies and an echo
        if (ladderCircuit && slow)
            volume *= 1.2f; // the Ladder's saturation rounds off a stack of copies, so it needs a little more level
        if (kind == bass)
            volume = 1.0f;  // basses are filtered dark, so they need more level to sit with the rest
        set ("volume", volume);

        // A name in the spirit of the built-in ones.
        static const char* const adjectives[] { "Velvet", "Crystal", "Silver", "Moonlit", "Hazy", "Golden", "Drifting",
                                                "Glass", "Starlit", "Quiet", "Lunar", "Amber", "Misty", "Twilight", "Feather",
                                                "Dreamy", "Gentle", "Hidden", "Sleepy", "Shimmering", "Neon", "Cedar", "Ocean",
                                                "Frozen", "Midnight", "Copper", "Paper", "Wild", "Distant", "Silk", "Rusty",
                                                "Electric", "Sunken", "Faded", "Violet", "Cobalt", "Ember", "Hollow", "Cloudy", "Coral" };
        static const char* const padNouns[]     { "Bloom", "Cloud", "Tide", "Haze", "Glow", "Horizon", "Aurora", "Garden",
                                                  "Sky", "Choir", "Meadow", "Veil", "Dawn" };
        static const char* const pluckNouns[]   { "Drops", "Sparks", "Steps", "Ripple", "Fireflies", "Pebbles", "Dew",
                                                  "Harp", "Strings", "Koto", "Rain" };
        static const char* const keysNouns[]    { "Keys", "Tines", "Organ", "Piano", "Lullaby", "Rhodes", "Celeste" };
        static const char* const bellNouns[]    { "Bells", "Chimes", "Bowl", "Lantern", "Gamelan", "Glockenspiel" };
        static const char* const leadNouns[]    { "Song", "Whistle", "Flute", "Voice", "Comet", "Siren", "Lead" };
        static const char* const bassNouns[]    { "Bass", "Rumble", "Reese", "Sub", "Growl", "Thump", "Low End" };
        static const char* const arpNouns[]     { "Arp", "Run", "Cascade", "Sequence", "Clockwork", "Steps", "Spiral" };
        static const char* const textureNouns[] { "Drift", "Static", "Atmosphere", "Nebula", "Dust", "Echoes", "Waves", "Drone" };

        auto from = [&random] (const auto& words) { return juce::String (words[random.nextInt ((int) std::size (words))]); };
        auto nounFor = [&] () -> juce::String
        {
            switch (kind)
            {
                case pad:   return from (padNouns);
                case pluck: return from (pluckNouns);
                case keys:  return from (keysNouns);
                case bell:  return from (bellNouns);
                case lead:  return from (leadNouns);
                case bass:  return from (bassNouns);
                case arp:   return from (arpNouns);
                default:    return from (textureNouns);
            }
        };
        const juce::String noun = nounFor();
        sound.name = from (adjectives) + " " + noun;

        // Never reuse a built-in preset's name (like "Velvet Glow"), or LAPiZ would mistake it for that preset.
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            bool taken = false;
            for (auto& preset : list())
                taken = taken || sound.name == preset.name;
            if (! taken)
                break;
            sound.name = from (adjectives) + " " + noun;
        }
        return sound;
    }
}
