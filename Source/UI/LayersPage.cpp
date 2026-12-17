#include "LayersPage.h"
#include "../FactoryTables.h"

namespace
{
    constexpr int knobRowHeight = 112;
    constexpr int buttonRowHeight = 30;
    constexpr int rowLabelWidth = 58;
    constexpr int panelGap = 16;
    constexpr int pagePadding = 16;

    juce::String signedWhole (double v)
    {
        const int rounded = juce::roundToInt (v);
        return (rounded > 0 ? "+" : "") + juce::String (rounded);
    }

    juce::String rateText (double hz) { return hz < 10.0 ? juce::String (hz, 2) + " Hz" : juce::String (hz, 1) + " Hz"; }

    juce::String divisionText (double index)
    {
        const int i = juce::jlimit (0, (int) Lfo::divisions.size() - 1, juce::roundToInt (index));
        return Lfo::divisions[(size_t) i].name;
    }

    juce::String fadeText (double seconds) { return seconds < 0.0005 ? juce::String ("Never") : Format::seconds (seconds); }
}

LayersPage::LayersPage (LapizAudioProcessor& processor, HelpRegistrar registerHelp)
    : layerLevel (processor.getState(), "osc2Level", "Level", "Wave 2 Mix", Theme::Module::shape, Format::percent),
      layerPosition (processor.getState(), "osc2Position", "Wave Shape", "Wave 2 Position", Theme::Module::shape, Format::percent),
      layerPitch (processor.getState(), "osc2Pitch", "Pitch", "Semitones", Theme::Module::shape, signedWhole),
      layerFine (processor.getState(), "osc2Fine", "Fine", "Cents", Theme::Module::shape, signedWhole),
      dropAmount (processor.getState(), "pitchEnvAmount", "Amount", "Semitones", Theme::Module::sound, signedWhole),
      dropTime (processor.getState(), "pitchEnvTime", "Time", "Pitch Env", Theme::Module::sound, Format::seconds),
      touch (processor.getState(), "velBright", "Brightness", "Velocity", Theme::Module::tone, Format::percent),
      noiseLevel (processor.getState(), "noiseLevel", "Level", "Noise", Theme::Module::sound, Format::percent),
      noiseColor (processor.getState(), "noiseColor", "Color", "Noise Tone", Theme::Module::sound, Format::percent),
      noiseFade (processor.getState(), "noiseFade", "Fade", "Decay", Theme::Module::sound, fadeText),
      lfoView (processor.getState(), processor.getLive().lfo2Cycles, "lfo2"),
      rate (processor.getState(), "lfo2Rate", "Speed", "LFO 2 Rate", Theme::Module::motion, rateText),
      division (processor.getState(), "lfo2Division", "Speed", "LFO 2 Sync Rate", Theme::Module::motion, divisionText),
      amount (processor.getState(), "lfo2Amount", "Depth", "LFO 2 Amount", Theme::Module::motion, Format::percent)
{
    auto& state = processor.getState();

    for (juce::Component* c : { (juce::Component*) &layerLevel, (juce::Component*) &layerPosition, (juce::Component*) &layerPitch,
                                (juce::Component*) &layerFine, (juce::Component*) &dropAmount, (juce::Component*) &dropTime,
                                (juce::Component*) &touch, (juce::Component*) &noiseLevel, (juce::Component*) &noiseColor,
                                (juce::Component*) &noiseFade, (juce::Component*) &lfoView, (juce::Component*) &rate,
                                (juce::Component*) &division, (juce::Component*) &amount })
        addAndMakeVisible (c);

    auto helpForKnob = [&] (LabeledKnob& knob, const juce::String& text)
    {
        registerHelp (knob, text);
        registerHelp (knob.getSlider(), text);
    };

    // ---- Wave 2 ----
    tableAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("osc2Table"),
        [this] (float v)
        {
            for (int i = 0; i < (int) tableButtons.size(); ++i)
                tableButtons[(size_t) i].setToggleState (i == juce::roundToInt (v), juce::dontSendNotification);
        });

    for (int i = 0; i < (int) tableButtons.size(); ++i)
    {
        auto& button = tableButtons[(size_t) i];
        button.setButtonText (i == 0 ? juce::String ("Same as Wave 1") : juce::String (FactoryTables::list[(size_t) i - 1].name));
        button.setClickingTogglesState (true);
        button.setRadioGroupId (4001);
        Theme::setModule (button, Theme::Module::shape);
        button.onClick = [this, i] { tableAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (button);
        registerHelp (button, i == 0 ? juce::String ("Wave 2 plays the same wavetable as Wave 1 (the one on the Waves tab). "
                                                     "Tune it apart or pick another Wave Shape to make the two differ.")
                                     : "Wave 2 plays the built-in " + juce::String (FactoryTables::list[(size_t) i - 1].name)
                                           + " table, layered over Wave 1.");
    }
    tableAttachment->sendInitialUpdate();

    helpForKnob (layerLevel, "Level (Wave 2 Mix): how loud Wave 2 is next to Wave 1. At 0 it's off; at 100 % the two are equal. "
                             "Together they stay about as loud as Wave 1 alone. Double-click to reset.");
    helpForKnob (layerPosition, "Wave Shape (Wave 2 Position): which wave in Wave 2's table plays, like Wave Shape on the Main tab. "
                                "The LFOs and the mod wheel move it along with Wave 1's. Double-click to reset.");
    helpForKnob (layerPitch, "Pitch: Wave 2's tuning in semitones. +12 is an octave up, +7 a fifth, -12 an octave down, "
                             "for big stacked leads and organ-like layers. Double-click to reset.");
    helpForKnob (layerFine, "Fine: nudges Wave 2 slightly out of tune (in cents, hundredths of a semitone), so the two waves "
                            "beat against each other and sound wide and alive. Double-click to reset.");

    // ---- Pitch Drop, Touch, Noise ----
    helpForKnob (dropAmount, "Amount (Pitch Envelope): each note starts this many semitones above its key (or below, when "
                             "negative) and swoops in. +24 with a short Time makes kicks and zaps; +12 slowly makes 808 slides. "
                             "0 turns it off. Double-click to reset.");
    helpForKnob (dropTime, "Time: how long the swoop takes to land on the key. Double-click to reset.");
    helpForKnob (touch, "Brightness (Velocity): how much harder playing opens the filter. Soft notes get darker, hard ones "
                        "brighter, like a real instrument. 0 turns it off. Double-click to reset.");
    helpForKnob (noiseLevel, "Level (Noise): mixes in noise, like breath on a flute or the air in a pad. It goes through the filter "
                             "with the waves. 0 turns it off. Double-click to reset.");
    helpForKnob (noiseColor, "Color (Noise Tone): dark, rumbly noise to the left; bright, hissy noise to the right. Double-click to reset.");
    helpForKnob (noiseFade, "Fade (Decay): how long the noise lasts after each key press. Short gives a breathy click at the "
                            "start of each note; Never keeps it for the whole note. Double-click to reset.");

    // ---- LFO 2 ----
    shapeAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("lfo2Shape"),
        [this] (float v) { for (int i = 0; i < 6; ++i) shapeButtons[i].setToggleState (i == (int) v, juce::dontSendNotification); });

    for (int i = 0; i < 6; ++i)
    {
        shapeButtons[i].setClickingTogglesState (true);
        shapeButtons[i].setRadioGroupId (4002);
        shapeButtons[i].onClick = [this, i] { shapeAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (shapeButtons[i]);
        registerHelp (shapeButtons[i], juce::String ("LFO 2's shape: ") + Lfo::shapeNames[(size_t) i] + ".");
    }
    shapeAttachment->sendInitialUpdate();

    targetAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("lfo2Target"),
        [this] (float v) { for (int i = 0; i < 4; ++i) targetButtons[i].setToggleState (i == (int) v, juce::dontSendNotification); });

    for (int i = 0; i < 4; ++i)
    {
        auto& button = targetButtons[i];
        button.setButtonText (Lfo::targetNames[(size_t) i]);
        button.setClickingTogglesState (true);
        button.setRadioGroupId (4003);
        Theme::setModule (button, Theme::Module::motion);
        button.onClick = [this, i] { targetAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (button);
        registerHelp (button, juce::String ("LFO 2 moves ") + Lfo::targetNames[(size_t) i]
                                  + ". Pick something the Movement tab's LFO isn't moving, and the two together make "
                                    "sounds that keep changing.");
    }
    targetAttachment->sendInitialUpdate();

    syncAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("lfo2Sync"),
        [this] (float v)
        {
            tempoButton.setToggleState (v > 0.5f, juce::dontSendNotification);
            freeButton.setToggleState (v <= 0.5f, juce::dontSendNotification);
            showSpeedKnob (v > 0.5f);
        });

    for (auto* button : { &freeButton, &tempoButton })
    {
        button->setClickingTogglesState (true);
        button->setRadioGroupId (4004);
        Theme::setModule (*button, Theme::Module::motion);
        addAndMakeVisible (button);
    }
    freeButton.onClick  = [this] { syncAttachment->setValueAsCompleteGesture (0.0f); };
    tempoButton.onClick = [this] { syncAttachment->setValueAsCompleteGesture (1.0f); };
    syncAttachment->sendInitialUpdate();

    registerHelp (freeButton, "Free: LFO 2's Speed is set in cycles per second (Hz) and ignores the song's tempo.");
    registerHelp (tempoButton, "Tempo: LFO 2's Speed is locked to FL Studio's tempo, in note lengths. While the song plays, "
                               "it lines up with the beat. D = dotted, T = triplet.");
    registerHelp (lfoView, "LFO 2's shape. The dot shows where it is right now. It runs on its own clock and never restarts "
                           "on a note, so it drifts across your notes.");
    helpForKnob (rate, "Speed (LFO 2 Rate): how many times per second LFO 2 repeats. Double-click to reset.");
    helpForKnob (division, "Speed (LFO 2 Sync Rate): how long one LFO 2 cycle lasts, in note lengths. 1/1 is a whole bar. "
                           "Double-click to reset.");
    helpForKnob (amount, "Depth (LFO 2 Amount): how strongly LFO 2 moves the control picked under 'Moves'. 0 % turns it off. "
                         "Double-click to reset.");
}

void LayersPage::showSpeedKnob (bool tempoSync)
{
    rate.setVisible (! tempoSync);
    division.setVisible (tempoSync);
}

void LayersPage::paint (juce::Graphics& g)
{
    const auto& p = Theme::get();

    Panel::draw (g, layerPanel, Theme::Module::shape, {}, "Wave 2", "A second wave layered on the first");
    Panel::draw (g, dropPanel, Theme::Module::sound, {}, "Pitch Drop", "Notes swoop in");
    Panel::draw (g, touchPanel, Theme::Module::tone, {}, "Touch", "Harder is brighter");
    Panel::draw (g, noisePanel, Theme::Module::sound, {}, "Noise", "Breath and air");
    Panel::draw (g, lfoPanel, Theme::Module::motion, {}, "LFO 2", "A second movement, for another control");

    g.setColour (p.soft);
    g.setFont (Theme::regular (13.0f));
    g.drawText ("Shape", shapeLabel, juce::Justification::centredLeft);
    g.drawText ("Moves", targetLabel, juce::Justification::centredLeft);
    g.drawText ("Timing", timingLabel, juce::Justification::centredLeft);
}

void LayersPage::resized()
{
    auto area = getLocalBounds().reduced (pagePadding, 8);
    auto left = area.removeFromLeft ((area.getWidth() - panelGap) * 57 / 100);
    area.removeFromLeft (panelGap);
    auto right = area;

    auto knobRow = [] (juce::Rectangle<int> row, std::initializer_list<juce::Component*> knobs)
    {
        const int slot = row.getWidth() / (int) knobs.size();
        for (auto* knob : knobs)
            knob->setBounds (row.removeFromLeft (slot));
    };

    // Left, along the bottom: Pitch Drop, Touch and Noise. Wave 2 above them.
    {
        auto bottom = left.removeFromBottom (Panel::titleHeight + knobRowHeight + 14);
        left.removeFromBottom (panelGap);
        const int unit = (bottom.getWidth() - 2 * panelGap) / 6; // a knob's share
        auto drop = bottom.removeFromLeft (2 * unit);
        bottom.removeFromLeft (panelGap);
        auto touchArea = bottom.removeFromLeft (unit + 54); // wide enough for its subtitle
        bottom.removeFromLeft (panelGap);
        auto noise = bottom;

        dropPanel = drop.toFloat();
        touchPanel = touchArea.toFloat();
        noisePanel = noise.toFloat();

        auto knobsOf = [] (juce::Rectangle<int> panel)
        {
            auto inner = panel.reduced (10, 0);
            inner.removeFromBottom (6);
            return inner.removeFromBottom (knobRowHeight);
        };
        knobRow (knobsOf (drop), { &dropAmount, &dropTime });
        knobRow (knobsOf (touchArea), { &touch });
        knobRow (knobsOf (noise), { &noiseLevel, &noiseColor, &noiseFade });
    }

    {
        layerPanel = left.toFloat();
        auto inner = left.reduced (14, 0);
        inner.removeFromTop (Panel::titleHeight);
        inner.removeFromBottom (10);
        knobRow (inner.removeFromBottom (knobRowHeight), { &layerLevel, &layerPosition, &layerPitch, &layerFine });

        // The tables: two rows of four, in the middle of the space left above the knobs.
        auto buttons = inner.withSizeKeepingCentre (inner.getWidth(), 2 * buttonRowHeight + 8);
        for (int row = 0; row < 2; ++row)
        {
            auto line = buttons.removeFromTop (buttonRowHeight);
            buttons.removeFromTop (8);
            const int width = (line.getWidth() - 3 * 6) / 4;
            for (int i = 0; i < 4; ++i)
            {
                tableButtons[(size_t) (row * 4 + i)].setBounds (line.removeFromLeft (width));
                line.removeFromLeft (6);
            }
        }
    }

    // LFO 2, down the right.
    {
        lfoPanel = right.toFloat();
        auto inner = right.reduced (14, 0);
        inner.removeFromTop (Panel::titleHeight);
        inner.removeFromBottom (10);

        auto knobs = inner.removeFromBottom (knobRowHeight);
        auto speedSlot = knobs.removeFromLeft (knobs.getWidth() / 2);
        rate.setBounds (speedSlot);
        division.setBounds (speedSlot);
        amount.setBounds (knobs);

        auto buttonRow = [&inner] (juce::Rectangle<int>& label)
        {
            inner.removeFromBottom (10);
            auto row = inner.removeFromBottom (buttonRowHeight);
            label = row.removeFromLeft (rowLabelWidth);
            return row;
        };

        auto timingRow = buttonRow (timingLabel);
        freeButton.setBounds (timingRow.removeFromLeft (80));
        timingRow.removeFromLeft (6);
        tempoButton.setBounds (timingRow.removeFromLeft (80));

        auto targetRow = buttonRow (targetLabel);
        const int targetWidth = (targetRow.getWidth() - 3 * 4) / 4;
        for (auto& button : targetButtons)
        {
            button.setBounds (targetRow.removeFromLeft (targetWidth));
            targetRow.removeFromLeft (4);
        }

        auto shapeRow = buttonRow (shapeLabel);
        const int shapeWidth = (shapeRow.getWidth() - 5 * 4) / 6;
        for (auto& button : shapeButtons)
        {
            button.setBounds (shapeRow.removeFromLeft (shapeWidth));
            shapeRow.removeFromLeft (4);
        }

        inner.removeFromBottom (10);
        lfoView.setBounds (inner);
    }
}
