#include "EffectsPage.h"

namespace
{
    constexpr int knobRowHeight = 112;
    constexpr int panelGap = 26;   // wide enough for the arrow between panels
    constexpr int pagePadding = 16;

    juce::String divisionText (double index)
    {
        const int i = juce::jlimit (0, (int) Lfo::divisions.size() - 1, juce::roundToInt (index));
        return Lfo::divisions[(size_t) i].name;
    }

    juce::String rateText (double hz) { return juce::String (hz, 2) + " Hz"; }

    juce::String driveText (double v) { return "+" + juce::String (juce::roundToInt (v * Effects::maxDriveDb)) + " dB"; }

    juce::String toneText (double v) { return Format::hertz (Effects::toneToHz ((float) v)); }

    struct KnobInfo
    {
        const char* paramID;
        const char* title;
        const char* technicalName;
        std::function<juce::String (double)> format;
        const char* help;
    };

    struct EffectInfo
    {
        const char* onParamID;
        const char* title;
        const char* subtitle;
        const char* onHelp;
        KnobInfo knobs[4]; // the fourth is left empty (no paramID) on most
    };

    const EffectInfo effectInfo[6] = {
        { "distOn", "Distortion", "Crunch and warmth",
          "Distortion on or off: adds crunch and warmth by pushing the sound until it breaks up. Great on basses and leads.",
          { { "distDrive", "Drive", "Input Gain", driveText,
              "Drive: how hard the sound is pushed. A little adds warmth; a lot gives a fuzzy, aggressive sound. Double-click to reset." },
            { "distTone", "Tone", "Low-pass", toneText,
              "Tone: smooths off the harsh top of the distortion. Turn it down for a darker, rounder crunch. Double-click to reset." },
            { "distMix", "Mix", "Dry/Wet", Format::percent,
              "Mix: how much of the distorted sound you hear. Below 100 % blends in the clean sound, which keeps the punch. Double-click to reset." } } },

        { "chorusOn", "Chorus", "Wider and shimmery",
          "Chorus on or off: makes one sound feel like several playing together, so it gets wider and shimmery. Great on pads and keys.",
          { { "chorusRate", "Speed", "Chorus Rate", rateText,
              "Speed (Chorus Rate): how fast the shimmer moves. Slow is lush; fast gets wobbly. Double-click to reset." },
            { "chorusDepth", "Depth", "Chorus Depth", Format::percent,
              "Depth: how far the shimmer moves the pitch. More depth is more obvious and seasick. Double-click to reset." },
            { "chorusMix", "Mix", "Dry/Wet", Format::percent,
              "Mix: how much of the chorus you hear, blended with the clean sound. Double-click to reset." } } },

        { "phaserOn", "Phaser", "Sweeping and swirling",
          "Phaser on or off: a slow, sweeping swirl, like a jet passing overhead. Great on pads, chords and electric pianos.",
          { { "phaserRate", "Speed", "Phaser Rate", rateText,
              "Speed (Phaser Rate): how fast the swirl sweeps up and down. Double-click to reset." },
            { "phaserDepth", "Depth", "Phaser Depth", Format::percent,
              "Depth: how far the sweep goes, and how strong the swirl is. Double-click to reset." },
            { "phaserMix", "Mix", "Dry/Wet", Format::percent,
              "Mix: how much of the phaser you hear. 50 % gives the deepest swirl. Double-click to reset." } } },

        { "delayOn", "Delay", "Echoes in time",
          "Delay on or off: repeats each note in time with the song, bouncing between your left and right speakers.",
          { { "delayDivision", "Time", "Delay Time", divisionText,
              "Time (Delay Time): the gap between echoes, in note lengths, locked to FL Studio's tempo. 1/4 is one beat. "
              "D = dotted (1.5x longer), T = triplet (shorter). Double-click to reset." },
            { "delayFeedback", "Repeats", "Feedback", Format::percent,
              "Repeats (Feedback): how long the echoes keep going. Low gives one or two echoes; high gives a long trail. Double-click to reset." },
            { "delayMix", "Amount", "Delay Mix", Format::percent,
              "Amount (Delay Mix): how loud the echoes are. The clean sound always stays at full level. Double-click to reset." } } },

        { "reverbOn", "Reverb", "A room or a hall",
          "Reverb on or off: puts the sound in a room or hall, so it rings on after each note. Great on pads, leads and plucks.",
          { { "reverbSize", "Size", "Room Size", Format::percent,
              "Size (Room Size): how big the room is. Small is a tight room; large is a long, washy hall. Double-click to reset." },
            { "reverbDamping", "Darkness", "Damping", Format::percent,
              "Darkness (Damping): how quickly the bright part of the reverb fades. Higher sounds warmer and softer. Double-click to reset." },
            { "reverbMix", "Amount", "Reverb Mix", Format::percent,
              "Amount (Reverb Mix): how loud the reverb is. The clean sound always stays at full level. Double-click to reset." },
            { "reverbShimmer", "Shimmer", "Octave Up", Format::percent,
              "Shimmer (Octave Up): the reverb's tail rises an octave as it rings, again and again, for glowing, heavenly pads. "
              "0 % is a plain reverb. Double-click to reset." } } },

        { "tapeOn", "Tape", "Warm and worn",
          "Tape on or off: as if everything were recorded to tape, warm and softly squashed, with a slow wobble and a little hiss.",
          { { "tapeWarmth", "Warmth", "Saturation", Format::percent,
              "Warmth (Saturation): how hard the tape is pushed. More rounds off the sharp edges, adds a little weight to the low end "
              "and softens the top. Double-click to reset." },
            { "tapeWobble", "Wobble", "Wow & Flutter", Format::percent,
              "Wobble (Wow & Flutter): the tape speed drifting a little, which makes the pitch sway slowly, like an old tape machine. "
              "A little is charming; a lot sounds warped. Double-click to reset." },
            { "tapeHiss", "Hiss", "Tape Noise", Format::percent,
              "Hiss (Tape Noise): the soft, steady hiss of tape. It plays all the time while Tape is on, even between notes. "
              "Double-click to reset." } } }
    };
}

EffectsPage::EffectsPage (LapizAudioProcessor& processor, HelpRegistrar registerHelp)
{
    auto& state = processor.getState();

    for (size_t s = 0; s < slots.size(); ++s)
    {
        const auto& info = effectInfo[s];
        auto& slot = slots[s];
        slot.title = info.title;
        slot.subtitle = info.subtitle;

        for (size_t k = 0; k < 4; ++k)
        {
            const auto& knobInfo = info.knobs[k];
            if (knobInfo.paramID == nullptr)
                continue;
            slot.knobs[k] = std::make_unique<LabeledKnob> (state, knobInfo.paramID, knobInfo.title, knobInfo.technicalName,
                                                           Theme::Module::effects, knobInfo.format);
            addAndMakeVisible (*slot.knobs[k]);
            registerHelp (*slot.knobs[k], knobInfo.help);
            registerHelp (slot.knobs[k]->getSlider(), knobInfo.help);
        }

        slot.onButton.setTitle (juce::String (info.title) + " on or off");
        Theme::setModule (slot.onButton, Theme::Module::effects);
        slot.onButton.onStateChange = [this, &slot] { showOnState (slot); };
        addAndMakeVisible (slot.onButton);
        registerHelp (slot.onButton, info.onHelp);
        slot.onAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, info.onParamID, slot.onButton);
        showOnState (slot);
    }

    // ---- The distortion's circuit ----
    distCircuitAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("distCircuit"),
        [this] (float v) { for (int i = 0; i < 2; ++i) distCircuitButtons[(size_t) i].setToggleState (i == juce::roundToInt (v), juce::dontSendNotification); });
    const char* distCircuitHelp[2] = {
        "Soft: rounds the whole sound off evenly, from warm to fuzzy as you turn up Drive.",
        "Overdrive: like the classic green overdrive pedals. The lows pass through clean while the mids are pushed into a pair "
        "of diodes, so it growls in the middle and keeps its weight. Great on leads and basses."
    };
    for (int i = 0; i < 2; ++i)
    {
        auto& button = distCircuitButtons[(size_t) i];
        button.setButtonText (Effects::distortionCircuitNames[i]);
        button.setClickingTogglesState (true);
        button.setRadioGroupId (3002);
        Theme::setModule (button, Theme::Module::effects);
        button.onClick = [this, i] { distCircuitAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (button);
        registerHelp (button, distCircuitHelp[i]);
    }
    distCircuitAttachment->sendInitialUpdate();

    // ---- Half Time ----
    Theme::setModule (halfTimeButton, Theme::Module::effects);
    halfTimeButton.onStateChange = [this]
    {
        for (auto& b : lengthButtons)
            b.setAlpha (halfTimeButton.getToggleState() ? 1.0f : 0.5f);
        repaint();
    };
    addAndMakeVisible (halfTimeButton);
    halfTimeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "halfTimeOn", halfTimeButton);
    halfTimeButton.onStateChange();
    registerHelp (halfTimeButton, "Half Time: plays everything at half speed, so it sounds an octave lower and twice as slow, "
                                  "while staying in time with the song. Automate it in FL Studio for half-time drops.");

    lengthAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("halfTimeLength"),
        [this] (float v) { for (int i = 0; i < 3; ++i) lengthButtons[(size_t) i].setToggleState (i == juce::roundToInt (v), juce::dontSendNotification); });

    for (int i = 0; i < 3; ++i)
    {
        auto& button = lengthButtons[(size_t) i];
        button.setButtonText (Effects::halfTimeLengthNames[(size_t) i]);
        button.setClickingTogglesState (true);
        button.setRadioGroupId (3001);
        Theme::setModule (button, Theme::Module::effects);
        button.onClick = [this, i] { lengthAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (button);
        registerHelp (button, "Length: how long each slowed-down stretch is (1/4 is one beat, 1 bar is four). Each stretch plays "
                              "the first half of what you played in it, so longer stretches skip more. 1/2 suits most sounds.");
    }
    lengthAttachment->sendInitialUpdate();
}

void EffectsPage::showOnState (Slot& slot)
{
    const bool on = slot.onButton.getToggleState();
    for (auto& knob : slot.knobs)
        if (knob != nullptr)
            knob->setAlpha (on ? 1.0f : 0.4f);
    if (&slot == &slots[0])
        for (auto& button : distCircuitButtons)
            button.setAlpha (on ? 1.0f : 0.5f);
    repaint(); // the panel's border shows whether it's on
}

void EffectsPage::paint (juce::Graphics& g)
{
    const auto& p = Theme::get();

    // Half Time strip
    g.setColour (p.panel);
    Theme::fillSquircle (g, halfTimeStrip, Panel::panelRadius);
    g.setColour (halfTimeButton.getToggleState() ? Theme::moduleColour (Theme::Module::effects) : p.edge);
    Theme::strokeSquircle (g, halfTimeStrip, Panel::panelRadius, 1.5f);
    g.setColour (p.ink);
    g.setFont (Theme::bold (16.0f));
    g.drawText ("Half Time", halfTimeTitle, juce::Justification::centredLeft);
    g.setColour (p.soft);
    g.setFont (Theme::regular (13.0f));
    g.drawText ("Length", lengthLabel, juce::Justification::centredRight);
    g.drawFittedText ("Everything at half speed: an octave lower and twice as slow, in time with the song.",
                      halfTimeBlurb, juce::Justification::centredLeft, 2);

    for (size_t s = 0; s < slots.size(); ++s)
    {
        const auto& slot = slots[s];
        Panel::draw (g, slot.panel, Theme::Module::effects, {}, slot.title, slot.subtitle, slot.onButton.getToggleState());

        // Arrow to the next effect in the row: this is where the sound goes next.
        if (s % 3 != 2)
        {
            const float x = slot.panel.getRight() + (float) panelGap * 0.5f;
            const float y = slot.panel.getY() + 26.0f;
            juce::Path arrow;
            arrow.startNewSubPath (x - 7.0f, y);
            arrow.lineTo (x + 6.0f, y);
            arrow.startNewSubPath (x + 1.0f, y - 5.0f);
            arrow.lineTo (x + 6.0f, y);
            arrow.lineTo (x + 1.0f, y + 5.0f);
            g.setColour (p.soft);
            g.strokePath (arrow, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
}

void EffectsPage::resized()
{
    auto area = getLocalBounds().reduced (pagePadding, 8);

    // Half Time along the bottom: title, switch, Length, then what it does.
    {
        auto strip = area.removeFromBottom (46);
        area.removeFromBottom (10);
        halfTimeStrip = strip.toFloat();
        auto row = strip.reduced (8, 8);
        halfTimeButton.setBounds (row.removeFromLeft (30));
        row.removeFromLeft (4);
        halfTimeTitle = row.removeFromLeft (92);
        lengthLabel = row.removeFromLeft (56);
        row.removeFromLeft (8);
        for (auto& button : lengthButtons)
        {
            button.setBounds (row.removeFromLeft (58));
            row.removeFromLeft (6);
        }
        row.removeFromLeft (14);
        halfTimeBlurb = row;
    }

    // Two rows of three. Each effect's knobs sit in a row along its bottom.
    const int rowGap = 12;
    const int rowHeight = (area.getHeight() - rowGap) / 2;
    const int panelWidth = (area.getWidth() - 2 * panelGap) / 3;

    for (size_t s = 0; s < slots.size(); ++s)
    {
        auto& slot = slots[s];
        auto row = area.withHeight (rowHeight).translated (0, s < 3 ? 0 : rowHeight + rowGap);
        auto panel = row.withX (area.getX() + (int) (s % 3) * (panelWidth + panelGap)).withWidth (panelWidth);
        slot.panel = panel.toFloat();

        // The on/off switch in the top-right corner, beside the title.
        slot.onButton.setBounds (panel.getRight() - 40, panel.getY() + 8, 32, 32);

        std::vector<LabeledKnob*> knobs;
        for (auto& knob : slot.knobs)
            if (knob != nullptr)
                knobs.push_back (knob.get());

        auto inner = panel.reduced (12, 0);
        inner.removeFromBottom (6);
        auto knobRow = inner.removeFromBottom (knobRowHeight);
        const int slotWidth = knobRow.getWidth() / (int) knobs.size();
        for (auto* knob : knobs)
            knob->setBounds (knobRow.removeFromLeft (slotWidth));
    }

    // The distortion's circuit buttons sit under its title, above the knobs.
    {
        auto row = slots[0].panel.toNearestInt().reduced (14, 0).withTrimmedTop (Panel::titleHeight + 2).withHeight (26);
        const int width = juce::jmin (100, (row.getWidth() - 6) / 2);
        distCircuitButtons[0].setBounds (row.removeFromLeft (width));
        row.removeFromLeft (6);
        distCircuitButtons[1].setBounds (row.removeFromLeft (width));
    }
}
