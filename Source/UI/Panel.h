#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

// The rounded panels the pages are built from: a squircle with a border in the module's colour,
// a title (with an optional step number) and a short line saying what the panel is for.
namespace Panel
{
    inline constexpr int titleHeight = 50;
    inline constexpr float panelRadius = 12.0f;

    inline void draw (juce::Graphics& g, juce::Rectangle<float> rect, Theme::Module module,
                      const juce::String& number, const juce::String& title, const juce::String& subtitle,
                      bool active = true) // an effect that's switched off gets a gray border
    {
        const auto& p = Theme::get();
        const auto colour = active ? Theme::moduleColour (module) : p.edge;

        g.setColour (p.panel);
        Theme::fillSquircle (g, rect, panelRadius);
        g.setColour (colour);
        Theme::strokeSquircle (g, rect, panelRadius, 1.5f);

        auto header = rect.reduced (14.0f, 0.0f).withTrimmedTop (12.0f).removeFromTop ((float) titleHeight - 12.0f);
        auto titleRow = header.removeFromTop (22.0f);

        g.setFont (Theme::bold (17.0f));
        if (number.isNotEmpty())
        {
            g.setColour (colour);
            g.drawText (number, titleRow.removeFromLeft (16.0f), juce::Justification::centredLeft);
        }

        g.setColour (p.ink);
        g.drawText (title, titleRow, juce::Justification::centredLeft);

        g.setColour (p.soft);
        g.setFont (Theme::regular (12.5f));
        g.drawText (subtitle, header.removeFromTop (16.0f), juce::Justification::centredLeft);
    }
}
