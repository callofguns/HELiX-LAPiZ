#pragma once

#include <array>
#include <functional>
#include <numeric>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PluginProcessor.h"
#include "Panel.h"
#include "RollBar.h"
#include "Theme.h"
#include "WaveformView.h"

// The Play page: the sound you've picked, big, with the few controls you reach for most.
//   Top: the big Roll button (the die: a brand-new sound every click), then the wavetable you hear, with
//   Attack on the left and Release on the right.
//   Bottom, a row of cards: Wave Shape, Half Time, Movement (the LFO), Filter, Reverb and Tape.
// Everything here is the same control as in Edit (moving one moves the other). The preset library sits to the
// left of it, in the editor.
class PlayPage : public juce::Component, private juce::Timer
{
public:
    using HelpRegistrar = std::function<void (juce::Component&, const juce::String&)>;

    PlayPage (LapizAudioProcessor& processor, HelpRegistrar registerHelp);
    ~PlayPage() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    RollBar& getRollBar() { return rollBar; }

    // An on/off switch drawn as a power symbol, in its card's colour when on.
    class PowerButton : public juce::Button
    {
    public:
        explicit PowerButton (const juce::String& name) : juce::Button (name) { setClickingTogglesState (true); }
        void paintButton (juce::Graphics& g, bool highlighted, bool) override;
    };

    // A small sliding switch (the Filter's Slope).
    class Switch : public juce::Button
    {
    public:
        explicit Switch (const juce::String& name) : juce::Button (name) { setClickingTogglesState (true); }
        void paintButton (juce::Graphics& g, bool highlighted, bool) override;
    };

private:
    enum Card { waveShapeCard = 0, halfTimeCard, movementCard, filterCard, reverbCard, tapeCard, numCards };

    void timerCallback() override; // keeps the line of tags above the waves up to date
    juce::String tagLine() const;
    void showOnState();
    void addSlider (juce::Slider& slider, const char* paramID, Theme::Module module, bool vertical);

    LapizAudioProcessor& processor;
    juce::AudioProcessorValueTreeState& state;
    RollBar rollBar;
    WaveformView wave;
    juce::Slider attack, release;

    juce::Slider waveShape;
    PowerButton halfTimeOn { "Half Time" };
    std::array<juce::TextButton, 3> halfTimeLengths;
    juce::Slider depth, speed, speedSync, lfoShape;
    juce::Slider lowCut, cutoff;
    Switch slope { "Slope" };
    PowerButton reverbOn { "Reverb" };
    juce::Slider reverbMix, reverbLength, reverbTone;
    PowerButton tapeOn { "Tape" };
    juce::Slider tapeWarmth, tapeWobble, tapeHiss;

    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;
    std::unique_ptr<juce::ParameterAttachment> lengthAttachment, syncAttachment, toneAttachment;

    juce::Rectangle<float> hero;
    std::array<juce::Rectangle<float>, numCards> cards;
    struct Label { juce::Rectangle<int> area; juce::String text; };
    std::vector<Label> labels;
    juce::Rectangle<int> tagsArea, attackLabel, releaseLabel, waveShapeValue;
    juce::Rectangle<float> lfoDisplay, filterDisplay, roomDisplay, reelsDisplay;
    juce::String tags;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlayPage)
};
