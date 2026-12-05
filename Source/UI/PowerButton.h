#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

// An on/off switch drawn as a power symbol, in its module's colour when on and gray when off.
// Used for the effects, on the Play cards and on the Effects tab.
class PowerButton : public juce::Button
{
public:
    explicit PowerButton (const juce::String& name) : juce::Button (name)
    {
        setClickingTogglesState (true);
        setTitle (name); // what a screen reader says
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const auto& p = Theme::get();
        auto colour = getToggleState() ? Theme::moduleColour (Theme::moduleOf (*this)) : p.soft;
        if (highlighted)
            colour = colour.brighter (0.2f);

        const auto bounds = getLocalBounds().toFloat();
        const auto c = bounds.getCentre();
        const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.23f; // 5 px on a 22 px button
        const float stroke = juce::jmax (1.6f, r * 0.3f);
        juce::Path ring;
        ring.addCentredArc (c.x, c.y, r, r, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
        g.setColour (colour);
        g.strokePath (ring, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine (c.x, c.y - r - 1.0f, c.x, c.y - 0.5f, stroke);
    }
};
