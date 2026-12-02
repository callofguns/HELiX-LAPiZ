#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

// Colours and fonts for the interface.
// Each step of the sound has its own colour (Sound, Tone, Shape), used by that step's
// knobs and display, so you can follow the signal from left to right.
// Motion (the LFO) has a colour of its own, because it can move any of them, and so do the effects.
// There are two looks, Dark and Daylight, chosen in the settings menu.
namespace Theme
{
    enum class Look { dark, daylight };

    // Stored on components as the "module" property so the drawing code knows which colour to use.
    enum class Module { none = 0, sound, tone, shape, motion, effects };

    struct Palette
    {
        juce::Colour ground, panel, well, edge, ink, soft;
        juce::Colour sound, tone, shape, motion, effects;
        juce::Colour onAccent; // text drawn on top of a module colour
    };

    inline const Palette darkPalette {
        juce::Colour (0xff222936), juce::Colour (0xff2b3342), juce::Colour (0xff1b212b),
        juce::Colour (0xff3a4456), juce::Colour (0xffeef1f6), juce::Colour (0xff9aa4b5),
        juce::Colour (0xff43c6c0), juce::Colour (0xffa193ff), juce::Colour (0xffff8fa3), juce::Colour (0xfff2b84b), juce::Colour (0xff6bb8ff),
        juce::Colour (0xff12161d)
    };

    inline const Palette daylightPalette {
        juce::Colour (0xffdfe5ec), juce::Colour (0xfff8fafc), juce::Colour (0xffeef2f6),
        juce::Colour (0xffc9d2dc), juce::Colour (0xff1c2330), juce::Colour (0xff56616f),
        juce::Colour (0xff066b67), juce::Colour (0xff5b47d6), juce::Colour (0xffc33a5c), juce::Colour (0xffa16207), juce::Colour (0xff1f6fd1),
        juce::Colour (0xffffffff)
    };

    inline Look& currentLook()
    {
        static Look look = Look::dark;
        return look;
    }

    inline const Palette& get()
    {
        return currentLook() == Look::daylight ? daylightPalette : darkPalette;
    }

    inline juce::Colour moduleColour (Module module)
    {
        const auto& p = get();
        switch (module)
        {
            case Module::sound: return p.sound;
            case Module::tone:  return p.tone;
            case Module::shape: return p.shape;
            case Module::motion: return p.motion;
            case Module::effects: return p.effects;
            default:            return p.ink;
        }
    }

    inline Module moduleOf (const juce::Component& c)
    {
        return (Module) (int) c.getProperties().getWithDefault ("module", 0);
    }

    inline void setModule (juce::Component& c, Module module)
    {
        c.getProperties().set ("module", (int) module);
    }

    // Inter, embedded in the plugin (SIL Open Font License, see Resources/Fonts/OFL.txt).
    // (Apple's SF Pro was wanted, but its license doesn't allow building it into a Windows plugin.)
    // Shared between all open LAPiZ windows and released when the last one closes.
    struct Fonts
    {
        juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (
            BinaryData::InterRegular_ttf, (size_t) BinaryData::InterRegular_ttfSize);
        juce::Typeface::Ptr bold = juce::Typeface::createSystemTypefaceFor (
            BinaryData::InterSemiBold_ttf, (size_t) BinaryData::InterSemiBold_ttfSize);
    };

    inline juce::Font regular (float size)
    {
        juce::SharedResourcePointer<Fonts> fonts;
        return juce::Font (juce::FontOptions().withTypeface (fonts->regular).withHeight (size));
    }

    inline juce::Font bold (float size)
    {
        juce::SharedResourcePointer<Fonts> fonts;
        return juce::Font (juce::FontOptions().withTypeface (fonts->bold).withHeight (size));
    }
    // A "quiet" button shows its chosen state in gray instead of a bright colour (category grids, small choices).
    inline void setQuiet (juce::Component& c)       { c.getProperties().set ("quiet", true); }
    inline bool isQuiet (const juce::Component& c)  { return (bool) c.getProperties().getWithDefault ("quiet", false); }

    // ---- Squircle corners ----
    // Every rounded shape in LAPiZ uses Apple-style "continuous" corners (a squircle): the curve eases in from the
    // straight edge instead of starting suddenly, as a plain rounded corner does. It's built the way Figma's
    // corner smoothing is (60 %): a short bezier from the edge, a smaller circular arc, and a bezier back out.
    // `radius` is the size of a plain rounded corner it replaces; the squircle uses a little more of the edge,
    // so it reads as just as round.
    inline juce::Path squircle (juce::Rectangle<float> r, float radius, float smoothing = 0.6f)
    {
        juce::Path path;
        if (r.isEmpty())
            return path;

        radius = juce::jmax (0.0f, radius * 1.15f);
        const float half = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        radius = juce::jmin (radius, half);
        if (radius <= 0.0f)
        {
            path.addRectangle (r);
            return path;
        }
        smoothing = juce::jlimit (0.0f, smoothing, half / radius - 1.0f); // the curve can't use more than half an edge

        const float p = (1.0f + smoothing) * radius;
        const float arcDegrees = 90.0f * (1.0f - smoothing);
        const float arcChord = std::sin (juce::degreesToRadians (arcDegrees * 0.5f)) * radius * juce::MathConstants<float>::sqrt2;
        const float alpha = (90.0f - arcDegrees) * 0.5f;
        const float p3ToP4 = radius * std::tan (juce::degreesToRadians (alpha * 0.5f));
        const float beta = 45.0f * smoothing;
        const float c = p3ToP4 * std::cos (juce::degreesToRadians (beta));
        const float d = c * std::tan (juce::degreesToRadians (beta));
        const float b = (p - arcChord - c - d) / 3.0f;
        const float a = 2.0f * b;
        const float arcK = 4.0f / 3.0f * std::tan (juce::degreesToRadians (arcDegrees) * 0.25f);

        using P = juce::Point<float>;
        // One corner at `corner`, arriving along direction u and leaving along v (clockwise on screen).
        auto addCorner = [&] (P corner, P u, P v, bool first)
        {
            auto at = [&] (float x, float y) { return corner + u * x + v * y; };
            const P start = at (-p, 0.0f);
            if (first) path.startNewSubPath (start); else path.lineTo (start);
            const P a1 = at (-p + a + b + c, d), a2 = at (-d, p - a - b - c);
            path.cubicTo (at (-p + a, 0.0f), at (-p + a + b, 0.0f), a1);
            const P centre = at (-radius, radius);
            auto tangent = [&] (P q) { const P r0 = (q - centre) / radius; return P (-r0.y, r0.x); };
            path.cubicTo (a1 + tangent (a1) * (arcK * radius), a2 - tangent (a2) * (arcK * radius), a2);
            path.cubicTo (at (0.0f, p - a - b), at (0.0f, p - a), at (0.0f, p));
        };
        addCorner (r.getTopRight(),    { 1, 0 },  { 0, 1 },  true);
        addCorner (r.getBottomRight(), { 0, 1 },  { -1, 0 }, false);
        addCorner (r.getBottomLeft(),  { -1, 0 }, { 0, -1 }, false);
        addCorner (r.getTopLeft(),     { 0, -1 }, { 1, 0 },  false);
        path.closeSubPath();
        return path;
    }

    inline void fillSquircle (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        g.fillPath (squircle (r, radius));
    }

    inline void strokeSquircle (juce::Graphics& g, juce::Rectangle<float> r, float radius, float thickness)
    {
        g.strokePath (squircle (r.reduced (thickness * 0.5f), radius), juce::PathStrokeType (thickness));
    }
}
