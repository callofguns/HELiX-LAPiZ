#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Icons.h"
#include "Theme.h"

// The big Roll button: filled in the Sound color, with a die and the words. Used for rolling a new sound
// (RollBar) and a new chord progression (ChordsPage).
class DieButton : public juce::Button
{
public:
    // A quiet one is tinted and outlined in the Sound color instead of filled, for a second roll button next to
    // the main one.
    explicit DieButton (const juce::String& text, bool quietLook = false) : juce::Button (text), quiet (quietLook) { setTitle (text); }

    void setText (const juce::String& text) { setName (text); setTitle (text); repaint(); }

    void clicked() override { spinner.spin (true); }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto& p = Theme::get();
        const auto r = getLocalBounds().toFloat();
        if (! isEnabled())
            g.setOpacity (0.4f);
        if (quiet)
        {
            g.setColour (p.sound.withAlpha (down ? 0.26f : highlighted ? 0.2f : 0.12f));
            Theme::fillSquircle (g, r.reduced (0.5f), 9.0f);
            g.setColour (p.sound);
            Theme::strokeSquircle (g, r.reduced (0.75f), 9.0f, 1.5f);
        }
        else
        {
            auto fill = p.sound;
            if (down)             fill = fill.darker (0.15f);
            else if (highlighted) fill = fill.brighter (0.12f);
            g.setColour (fill);
            Theme::fillSquircle (g, r, 9.0f);
        }

        // The die, showing five, then the words, centered together.
        const auto font = Theme::bold (15.0f);
        const auto text = getName();
        const float dieSize = 20.0f, gap = 10.0f;
        const float textWidth = juce::GlyphArrangement::getStringWidth (font, text);
        const float x = r.getCentreX() - (dieSize + gap + textWidth) * 0.5f;
        const auto face = juce::Rectangle<float> (x, r.getCentreY() - dieSize * 0.5f, dieSize, dieSize);
        g.setColour (quiet ? p.ink : p.onAccent);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.addTransform (spinner.transform (face.getCentre(), 1.0f));
            Theme::strokeSquircle (g, face.reduced (0.9f), 4.5f, 1.8f);
            Spinner::drawPips (g, face.getCentre(), dieSize * 0.25f, 3.4f, spinner.shownFace());
        }

        g.setFont (font);
        g.drawText (text, juce::Rectangle<float> (face.getRight() + gap, r.getY(), textWidth + 4.0f, r.getHeight()), juce::Justification::centredLeft);
    }

private:
    const bool quiet;
    Spinner spinner { *this };
};

// A button that opens a menu: shows the current choice, with a small arrow to say it's a menu.
class MenuButton : public juce::Button
{
public:
    explicit MenuButton (const juce::String& title) : juce::Button (title) { setTitle (title); }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto& p = Theme::get();
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (highlighted || down)
        {
            g.setColour (p.well);
            Theme::fillSquircle (g, r, 6.0f);
        }
        g.setColour (p.edge);
        Theme::strokeSquircle (g, r, 6.0f, 1.0f);

        g.setColour (p.ink);
        g.setFont (Theme::regular (13.5f));
        g.drawText (getButtonText(), r.withTrimmedLeft (12.0f).withTrimmedRight (24.0f), juce::Justification::centredLeft);

        juce::Path chevron;
        const juce::Point<float> c (r.getRight() - 15.0f, r.getCentreY());
        chevron.startNewSubPath (c.x - 4.0f, c.y - 2.0f);
        chevron.lineTo (c.x, c.y + 2.0f);
        chevron.lineTo (c.x + 4.0f, c.y - 2.0f);
        g.setColour (p.soft);
        g.strokePath (chevron, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};
