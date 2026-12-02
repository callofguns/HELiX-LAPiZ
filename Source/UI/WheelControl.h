#pragma once

#include <atomic>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

// A wheel like the ones on a MIDI keyboard, for the on-screen piano: drag it up and down.
// The pitch wheel springs back to the middle when you let go; the mod wheel stays where you leave it.
// It shows the real value, so a wheel on your MIDI keyboard moves it too. Double-click, or press Home, to reset it.
// With the keyboard: Tab to it, then Up and Down.
class WheelControl : public juce::Component, private juce::Timer
{
public:
    // "value" is the processor's wheel value: -1 to 1 if springBack, otherwise 0 to 1.
    WheelControl (std::atomic<float>& value, bool springBack, const juce::String& name, const juce::String& description)
        : wheel (value), springs (springBack)
    {
        setTitle (name);
        setDescription (description);
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        shown = wheel.load();
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = Theme::get();
        const auto track = getLocalBounds().toFloat().reduced (1.0f);

        g.setColour (p.well);
        Theme::fillSquircle (g, track, 5.0f);
        g.setColour (p.edge);
        Theme::strokeSquircle (g, track, 5.0f, 1.0f);

        // The part of the track between rest and the handle lights up, in the Sound color.
        const float restY = yFor (0.0f);
        const float handleY = yFor (shown);
        if (std::abs (handleY - restY) > 1.0f)
        {
            g.setColour (p.sound.withAlpha (0.45f));
            g.fillRect (juce::Rectangle<float> (track.getX() + 2.0f, juce::jmin (restY, handleY),
                                                track.getWidth() - 4.0f, std::abs (restY - handleY)));
        }

        // The pitch wheel's middle, where it rests.
        if (springs)
        {
            g.setColour (p.soft);
            g.drawHorizontalLine (juce::roundToInt (restY), track.getX() + 3.0f, track.getRight() - 3.0f);
        }

        // The handle, with grip lines.
        const auto handle = juce::Rectangle<float> (track.getX() + 2.0f, handleY - handleHeight * 0.5f,
                                                    track.getWidth() - 4.0f, handleHeight);
        g.setColour (isMouseButtonDown() ? p.sound : p.ink);
        Theme::fillSquircle (g, handle, 3.0f);
        g.setColour (p.onAccent.withAlpha (0.55f));
        for (int i = -1; i <= 1; ++i)
            g.drawHorizontalLine (juce::roundToInt (handle.getCentreY()) + 3 * i, handle.getX() + 4.0f, handle.getRight() - 4.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override { dragging = true; setFromMouse (e); }
    void mouseDrag (const juce::MouseEvent& e) override { setFromMouse (e); }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
        if (springs)
            set (0.0f);
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent&) override { set (0.0f); }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const float step = springs ? 0.1f : 0.05f;
        if (key == juce::KeyPress::upKey)   { set (juce::jlimit (low(), 1.0f, wheel.load() + step)); return true; }
        if (key == juce::KeyPress::downKey) { set (juce::jlimit (low(), 1.0f, wheel.load() - step)); return true; }
        if (key == juce::KeyPress::homeKey) { set (0.0f); return true; }
        return false;
    }

private:
    static constexpr float handleHeight = 14.0f;

    float low() const { return springs ? -1.0f : 0.0f; }

    // The handle's height for a wheel value: the bottom of the track for the lowest value, the top for 1.
    float yFor (float value) const
    {
        const float travel = (float) getHeight() - 2.0f - handleHeight;
        const float t = (juce::jlimit (low(), 1.0f, value) - low()) / (1.0f - low());
        return 1.0f + handleHeight * 0.5f + (1.0f - t) * travel;
    }

    void setFromMouse (const juce::MouseEvent& e)
    {
        const float travel = (float) getHeight() - 2.0f - handleHeight;
        const float t = 1.0f - juce::jlimit (0.0f, 1.0f, ((float) e.y - 1.0f - handleHeight * 0.5f) / travel);
        float value = low() + t * (1.0f - low());
        if (springs && std::abs (value) < 0.04f)
            value = 0.0f; // a little grip at the middle, so it's easy to hold the note unbent
        set (value);
    }

    void set (float value)
    {
        wheel.store (value);
        shown = value;
        repaint();
    }

    // Follows the real value, so a wheel on a MIDI keyboard moves this one too.
    void timerCallback() override
    {
        if (dragging)
            return;

        const float now = wheel.load();
        if (now != shown)
        {
            shown = now;
            repaint();
        }
    }

    std::atomic<float>& wheel;
    const bool springs;
    float shown = 0.0f;
    bool dragging = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WheelControl)
};
