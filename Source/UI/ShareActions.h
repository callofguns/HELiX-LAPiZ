#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "../PluginProcessor.h"
#include "../ShareCode.h"

// Copying the sound as a share code and pasting one in, from the Share button by the die and the preset list.
// Each says how it went in a small bubble by the button, which fades away by itself.
namespace ShareActions
{
    inline void say (juce::Component& near, const juce::String& text)
    {
        auto* top = near.getTopLevelComponent();
        if (top == nullptr)
            return;
        const auto& p = Theme::get();
        auto* bubble = new juce::BubbleMessageComponent (250);
        bubble->setColour (juce::BubbleComponent::backgroundColourId, p.panel);
        bubble->setColour (juce::BubbleComponent::outlineColourId, p.sound);
        top->addChildComponent (bubble);
        juce::AttributedString message;
        message.append (text, Theme::regular (13.0f), p.ink);
        message.setWordWrap (juce::AttributedString::byWord);
        bubble->showAt (&near, message, 3500, true, true);
    }

    inline void copy (LapizAudioProcessor& processor, juce::Component& near)
    {
        juce::SystemClipboard::copyTextToClipboard (processor.getShareCode());
        say (near, "Sound code copied. Paste it anywhere: anyone with LAPiZ can load this exact sound.");
    }

    inline void paste (LapizAudioProcessor& processor, juce::Component& near)
    {
        const auto text = juce::SystemClipboard::getTextFromClipboard();
        if (! text.containsIgnoreCase (ShareCode::prefix))
            say (near, juce::String ("Copy a LAPiZ sound code first (it starts with ") + ShareCode::prefix + "), then paste it here.");
        else if (! processor.loadShareCode (text))
            say (near, "That code is damaged or cut short. Copy the whole code and try again.");
        else
            say (near, "Loaded " + processor.getPresetName() + ". Star it to keep it.");
    }
}
