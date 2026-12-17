#pragma once

#include <array>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PluginProcessor.h"
#include "LabeledKnob.h"
#include "Panel.h"
#include "PowerButton.h"
#include "Theme.h"

// The Effects tab: six effects after the synth, in two rows, in the order the sound passes through them.
//   Distortion -> Chorus -> Phaser
//   Delay -> Reverb -> Tape
// Each has an on/off switch in its corner; its knobs are dimmed while it is off. Along the bottom, the Half Time switch
// slows all of it down to half speed, in time with the song.
class EffectsPage : public juce::Component
{
public:
    using HelpRegistrar = std::function<void (juce::Component&, const juce::String&)>;

    EffectsPage (LapizAudioProcessor& processor, HelpRegistrar registerHelp);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    struct Slot
    {
        const char* title;
        const char* subtitle;
        PowerButton onButton { "On" };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> onAttachment;
        std::array<std::unique_ptr<LabeledKnob>, 4> knobs; // the fourth only on some (the Reverb's Shimmer)
        juce::Rectangle<float> panel;
    };

    void showOnState (Slot& slot);

    std::array<Slot, 6> slots;

    // The distortion's circuit: Soft or Overdrive, under its title.
    std::array<juce::TextButton, 2> distCircuitButtons;
    std::unique_ptr<juce::ParameterAttachment> distCircuitAttachment;

    // Half Time
    PowerButton halfTimeButton { "Half Time on or off" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> halfTimeAttachment;
    std::array<juce::TextButton, 3> lengthButtons;
    std::unique_ptr<juce::ParameterAttachment> lengthAttachment;
    juce::Rectangle<float> halfTimeStrip;
    juce::Rectangle<int> halfTimeTitle, lengthLabel, halfTimeBlurb;
};
