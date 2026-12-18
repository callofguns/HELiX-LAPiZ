#pragma once

#include <array>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PluginProcessor.h"
#include "LabeledKnob.h"
#include "LfoView.h"
#include "Panel.h"
#include "Theme.h"

// The Layers tab: more sound on top of the main wave, and more ways for it to move.
//   Wave 2     - a second oscillator layered on the first, with its own table, shape and tuning
//   Pitch Drop - each note starts above (or below) its key and swoops in: kicks, zaps, 808s
//   Touch      - harder playing opens the filter
//   Noise      - breath and air, mixed in before the filter
//   LFO 2      - a second movement, for a second control
class LayersPage : public juce::Component
{
public:
    using HelpRegistrar = std::function<void (juce::Component&, const juce::String&)>;

    LayersPage (LapizAudioProcessor& processor, HelpRegistrar registerHelp);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void showSpeedKnob (bool tempoSync);

    // Wave 2
    std::array<juce::TextButton, 8> tableButtons;
    std::unique_ptr<juce::ParameterAttachment> tableAttachment;
    LabeledKnob layerLevel, layerPosition, layerPitch, layerFine;

    // Pitch Drop, Touch and Noise
    LabeledKnob dropAmount, dropTime, touch, noiseLevel, noiseColor, noiseFade;

    // LFO 2
    LfoView lfoView;
    LfoShapeButton shapeButtons[6] { LfoShapeButton (0), LfoShapeButton (1), LfoShapeButton (2),
                                     LfoShapeButton (3), LfoShapeButton (4), LfoShapeButton (5) };
    juce::TextButton targetButtons[4];
    juce::TextButton freeButton { "Free" }, tempoButton { "Tempo" };
    LabeledKnob rate, division, amount;
    std::unique_ptr<juce::ParameterAttachment> shapeAttachment, targetAttachment, syncAttachment;

    juce::Rectangle<float> layerPanel, dropPanel, touchPanel, noisePanel, lfoPanel;
    juce::Rectangle<int> shapeLabel, targetLabel, timingLabel;
};
