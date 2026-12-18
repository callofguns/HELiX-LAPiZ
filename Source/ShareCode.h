#pragma once

#include <juce_core/juce_core.h>
#include "Snapshot.h"
#include "TableRecipes.h"

// Share codes: a whole sound as one line of text, like
//   LAPiZ-1-eNpjYGBgYmBkYGBg...
// Copy it into a message, a comment or a video description; anyone with LAPiZ pastes it and gets the exact same
// sound. Only the controls that aren't at their defaults go in, as numbers, and the wavetable as its recipe, so a
// code for a roll or a built-in table is short. A drawn or loaded wavetable goes in too, as the harmonics of up to
// 16 of its waves, which makes that code longer.
namespace ShareCode
{
    inline constexpr const char* prefix = "LAPiZ-1-";

    // The controls, in the order the codes number them. Codes stay readable forever, so this list only grows:
    // new controls go on the end, and none is ever removed or moved.
    inline const juce::StringArray& order()
    {
        static const juce::StringArray ids {
            "position", "attack", "decay", "sustain", "release", "filterType", "cutoff", "resonance", "filterSlope", "circuit",
            "lowCut", "analog", "volume", "fenvAttack", "fenvDecay", "fenvSustain", "fenvRelease", "fenvAmount", "lfoShape",
            "lfoTarget", "lfoAmount", "lfoSync", "lfoRate", "lfoDivision", "lfoRetrigger", "glide", "mono", "sub",
            "unisonVoices", "unisonDetune", "unisonWidth", "distOn", "distDrive", "distTone", "distMix", "distCircuit",
            "chorusOn", "chorusRate", "chorusDepth", "chorusMix", "delayOn", "delayDivision", "delayFeedback", "delayMix",
            "reverbOn", "reverbSize", "reverbDamping", "reverbMix", "tapeOn", "tapeWarmth", "tapeWobble", "tapeHiss",
            "halfTimeOn", "halfTimeLength",
            // 1.12
            "osc2Level", "osc2Table", "osc2Position", "osc2Pitch", "osc2Fine", "pitchEnvAmount", "pitchEnvTime",
            "noiseLevel", "noiseColor", "noiseFade", "velBright", "lfo2Shape", "lfo2Target", "lfo2Amount", "lfo2Sync",
            "lfo2Rate", "lfo2Division", "phaserOn", "phaserRate", "phaserDepth", "phaserMix", "reverbShimmer" };
        return ids;
    }

    namespace detail
    {
        constexpr int maxFrames = 16, harmonics = 128;
        constexpr float harmonicScale = 16000.0f; // a wave peaking at 1 has no harmonic above 2
        constexpr size_t maxPayload = 64 * 1024;

        inline void writeText (juce::MemoryOutputStream& out, const juce::String& text)
        {
            // At most 64 bytes, cut between characters.
            auto t = text;
            while (t.getNumBytesAsUTF8() > 64)
                t = t.dropLastCharacters (1);
            out.writeByte ((char) t.getNumBytesAsUTF8());
            out.write (t.toRawUTF8(), t.getNumBytesAsUTF8());
        }

        // Reads what the code holds, failing (false) at the first thing out of place.
        struct Reader
        {
            const juce::uint8* data;
            size_t size, at = 0;
            bool ok = true;

            int byte()
            {
                if (at >= size) { ok = false; return 0; }
                return data[at++];
            }
            int u16() { const int high = byte(); return (high << 8) | byte(); }
            int s16() { const int v = u16(); return v >= 32768 ? v - 65536 : v; }
            juce::String text()
            {
                const int length = byte();
                if (! ok || at + (size_t) length > size) { ok = false; return {}; }
                const auto t = juce::String::fromUTF8 (reinterpret_cast<const char*> (data + at), length);
                at += (size_t) length;
                return t;
            }
        };
    }

    // The code for a sound. `defaults`: every control's default (0 to 1), which the code leaves out.
    inline juce::String encode (const Snapshot& sound, const std::map<juce::String, float>& defaults)
    {
        using namespace detail;
        juce::MemoryOutputStream payload;
        payload.writeByte (1); // the payload's own version
        writeText (payload, sound.name);

        std::vector<std::pair<int, int>> changed;
        for (int i = 0; i < order().size(); ++i)
        {
            const auto found = defaults.find (order()[i]);
            const float fallback = found != defaults.end() ? found->second : 0.0f;
            const float value = sound.get (order()[i], fallback);
            if (std::abs (value - fallback) > 1.0e-5f)
                changed.emplace_back (i, juce::roundToInt (juce::jlimit (0.0f, 1.0f, value) * 65535.0f));
        }
        payload.writeByte ((char) changed.size());
        for (auto [index, value] : changed)
        {
            payload.writeByte ((char) index);
            payload.writeByte ((char) (value >> 8));
            payload.writeByte ((char) (value & 0xff));
        }

        if (sound.recipe.isNotEmpty())
        {
            payload.writeByte (0);
            writeText (payload, sound.recipe);
        }
        else
        {
            // The waves, as harmonics: enough to rebuild each one as LAPiZ plays it.
            payload.writeByte (1);
            writeText (payload, sound.tableName);
            const int count = std::min ((int) sound.frames.size(), maxFrames);
            payload.writeByte ((char) count);
            payload.writeByte ((char) harmonics);
            const int n = Wavetable::tableSize;
            for (int f = 0; f < count; ++f)
            {
                const int source = count > 1 ? juce::roundToInt ((float) f * (float) (sound.frames.size() - 1) / (float) (count - 1)) : 0;
                const auto& frame = sound.frames[(size_t) source];
                for (int k = 1; k <= harmonics; ++k)
                {
                    double re = 0.0, im = 0.0;
                    for (int i = 0; i < n && i < (int) frame.size(); ++i)
                    {
                        const double angle = juce::MathConstants<double>::twoPi * k * i / n;
                        re += frame[(size_t) i] * std::cos (angle);
                        im += frame[(size_t) i] * std::sin (angle);
                    }
                    for (double part : { re, im })
                    {
                        const int v = juce::jlimit (-32767, 32767, juce::roundToInt (part * 2.0 / n * harmonicScale));
                        payload.writeByte ((char) ((v >> 8) & 0xff));
                        payload.writeByte ((char) (v & 0xff));
                    }
                }
            }
        }

        juce::MemoryOutputStream compressed;
        {
            juce::GZIPCompressorOutputStream zip (compressed, 9);
            zip.write (payload.getData(), payload.getDataSize());
        }
        auto text = juce::Base64::toBase64 (compressed.getData(), compressed.getDataSize());
        text = text.replaceCharacter ('+', '-').replaceCharacter ('/', '_').trimCharactersAtEnd ("=");
        return juce::String (prefix) + text;
    }

    // Finds a code in `text` (it can have other words around it) and reads it into `sound`. false if there's no
    // code, or it's damaged or cut short.
    inline bool decode (const juce::String& text, const std::map<juce::String, float>& defaults, Snapshot& sound)
    {
        using namespace detail;
        const int start = text.indexOfIgnoreCase (prefix);
        if (start < 0)
            return false;
        juce::String body;
        for (auto c : text.substring (start + juce::String (prefix).length()))
        {
            if (! (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_'))
                break; // the end of the code (words after it are fine)
            body << juce::String::charToString (c);
        }
        body = body.replaceCharacter ('-', '+').replaceCharacter ('_', '/');
        while (body.length() % 4 != 0)
            body << "=";

        juce::MemoryOutputStream compressed;
        if (body.length() < 8 || ! juce::Base64::convertFromBase64 (compressed, body))
            return false;

        juce::MemoryBlock payload;
        {
            juce::MemoryInputStream source (compressed.getData(), compressed.getDataSize(), false);
            juce::GZIPDecompressorInputStream unzip (&source, false, juce::GZIPDecompressorInputStream::zlibFormat);
            char buffer[4096];
            for (;;)
            {
                const int got = unzip.read (buffer, (int) sizeof (buffer));
                if (got <= 0)
                    break;
                payload.append (buffer, (size_t) got);
                if (payload.getSize() > maxPayload)
                    return false;
            }
            if (! unzip.isExhausted())
                return false;
        }

        Reader in { static_cast<const juce::uint8*> (payload.getData()), payload.getSize() };
        if (in.byte() != 1)
            return false;
        Snapshot result;
        result.name = in.text();
        result.values = defaults;
        const int count = in.byte();
        for (int i = 0; i < count && in.ok; ++i)
        {
            const int index = in.byte();
            const float value = (float) in.u16() / 65535.0f;
            if (index >= order().size())
                return false; // from a newer LAPiZ: a control this one doesn't have
            result.values[order()[index]] = value;
        }

        const int tableKind = in.byte();
        if (tableKind == 0)
        {
            result.recipe = in.text();
            if (! TableRecipes::isValid (result.recipe))
                return false;
        }
        else if (tableKind == 1)
        {
            result.tableName = in.text();
            const int frames = in.byte(), h = in.byte();
            if (frames < 1 || frames > maxFrames || h < 1 || h > harmonics)
                return false;
            const int n = Wavetable::tableSize;
            for (int f = 0; f < frames && in.ok; ++f)
            {
                std::vector<std::pair<float, float>> parts;
                for (int k = 1; k <= h; ++k)
                {
                    const float re = (float) in.s16() / harmonicScale;
                    const float im = (float) in.s16() / harmonicScale;
                    parts.emplace_back (re, im);
                }
                Wavetable::Frame frame ((size_t) n, 0.0f);
                for (int k = 1; k <= h; ++k)
                {
                    const auto [re, im] = parts[(size_t) k - 1];
                    if (std::abs (re) + std::abs (im) < 1.0e-6f)
                        continue;
                    for (int i = 0; i < n; ++i)
                    {
                        const float angle = juce::MathConstants<float>::twoPi * (float) ((k * i) % n) / (float) n;
                        frame[(size_t) i] += re * std::cos (angle) + im * std::sin (angle);
                    }
                }
                result.frames.push_back (std::move (frame));
            }
        }
        else
        {
            return false;
        }

        if (! in.ok || in.at != in.size || result.name.trim().isEmpty())
            return false;
        sound = std::move (result);
        return true;
    }
}
