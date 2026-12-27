#include "PlayPage.h"
#include "LabeledKnob.h"
#include "../Effects.h"
#include "../FactoryPresets.h"
#include "../FactoryTables.h"
#include "../Lfo.h"

namespace
{
    // The cards along the bottom, left to right, and how wide each one is (stretched a little to fill the row).
    constexpr std::array<int, 6> cardWidths { 84, 96, 128, 154, 128, 120 };
    constexpr int cardGap = 6, cardHeight = 192, cardRadius = 12;
    constexpr int heroHeight = 326;
}

//==============================================================================
void PlayPage::Switch::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto& p = Theme::get();
    const auto bounds = getLocalBounds().toFloat().withSizeKeepingCentre (34.0f, 18.0f);
    const auto on = getToggleState();
    g.setColour (on ? Theme::moduleColour (Theme::moduleOf (*this)) : p.edge);
    Theme::fillSquircle (g, bounds, 9.0f);
    g.setColour (highlighted ? p.ink.brighter() : p.ink);
    g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? bounds.getRight() - 9.0f : bounds.getX() + 9.0f, bounds.getCentreY() }));
}

//==============================================================================
PlayPage::PlayPage (LapizAudioProcessor& p, HelpRegistrar registerHelp)
    : processor (p), state (p.getState()), rollBar (p), wave (p)
{
    // ---- Roll: the die, big ----
    addAndMakeVisible (rollBar);
    registerHelp (rollBar.getRollButton(), "Roll a new sound: the die makes a brand-new sound from scratch, always a musical one. "
                                           "Every roll is different: many grow a wavetable of their own that no other sound has, and the die stays "
                                           "away from your last few rolls. Pick what kind of sound to roll from the menu beside it.");
    registerHelp (rollBar.getSmartButton(), "Smart die on or off: when it's on, rolls lean toward the sounds you starred (every roll is still new, "
                                            "and some ignore your stars to surprise you). Take a star off and the die forgets that sound.");
    registerHelp (rollBar.getSmartMenuButton(), "Smart die options: how close rolls stay to the sounds you starred, and how many it's learning from.");
    registerHelp (rollBar.getBackButton(), "Back: returns to your previous roll, with any changes you made to it. "
                                           "After loading a preset, it takes you back to your last roll.");
    registerHelp (rollBar.getForwardButton(), "Forward: goes to your next roll again, after you've gone back.");
    registerHelp (rollBar.getLockButton(), "Keep parts: lock the parts of this sound you like (the wave, envelope, filter, movement, "
                                           "thickness or effects), and the die keeps them while it rolls everything else.");
    registerHelp (rollBar.getKindButton(), "Roll type: what kind of sound the die makes. Anything, or just pads, plucks, keys, bells, leads, basses, arps or textures.");
    registerHelp (rollBar.getKeepButton(), "Keep: stars this sound. A roll is saved into your presets (Documents\\LAPiZ\\Presets) under its name, "
                                           "so you'll find it in Favorites and Mine. Click again to take the star off.");
    registerHelp (rollBar.getMixButton(), "Mix: blends this sound with another (a favorite, one of your last rolls, a built-in sound "
                                          "or one of your presets) into a new sound between the two. Mix again for another blend of the "
                                          "same two, or Vary to change this sound a little.");
    registerHelp (rollBar.getShareButton(), "Share: copies this sound as a short code you can paste anywhere. Anyone with LAPiZ pastes "
                                            "it back here to get the exact same sound.");

    wave.setDrawBackground (false);
    addAndMakeVisible (wave);
    registerHelp (wave, "The waves of this sound's wavetable, stacked from front to back. The bright one is the wave you hear now; "
                        "Wave Shape (below) moves through them.");

    // ---- Attack and Release ----
    addSlider (attack, "attack", Theme::Module::shape, true);
    addSlider (release, "release", Theme::Module::shape, true);
    registerHelp (attack, "Attack: how long each note takes to fade in. Short for a punchy start, long for a slow swell.");
    registerHelp (release, "Release: how long each note takes to fade out after you let go. Short stops cleanly, long rings on.");

    // ---- Wave Shape ----
    addSlider (waveShape, "position", Theme::Module::sound, true);
    waveShape.onValueChange = [this] { repaint (waveShapeValue); };
    registerHelp (waveShape, "Wave Shape (Wavetable Position): moves through the waves of the wavetable, changing the tone itself.");

    // ---- Half Time ----
    Theme::setModule (halfTimeOn, Theme::Module::effects);
    addAndMakeVisible (halfTimeOn);
    buttonAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "halfTimeOn", halfTimeOn));
    halfTimeOn.onStateChange = [this] { showOnState(); };
    registerHelp (halfTimeOn, "Half Time on or off: plays everything at half speed (an octave lower, twice as slow), in time with the song.");

    lengthAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("halfTimeLength"),
        [this] (float v) { for (int i = 0; i < 3; ++i) halfTimeLengths[(size_t) i].setToggleState (i == juce::roundToInt (v), juce::dontSendNotification); });
    for (int i = 0; i < 3; ++i)
    {
        auto& b = halfTimeLengths[(size_t) i];
        b.setButtonText (Effects::halfTimeLengthNames[(size_t) i]);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (5001);
        Theme::setQuiet (b);
        b.onClick = [this, i] { lengthAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
        registerHelp (b, "Half Time's Length: how long each slowed-down stretch is. 1/2 suits most sounds.");
    }
    lengthAttachment->sendInitialUpdate();

    // ---- Movement (the LFO) ----
    addSlider (depth, "lfoAmount", Theme::Module::motion, true);
    addSlider (speed, "lfoRate", Theme::Module::motion, false);
    addSlider (speedSync, "lfoDivision", Theme::Module::motion, false);
    addSlider (lfoShape, "lfoShape", Theme::Module::motion, false);
    lfoShape.onValueChange = [this] { repaint (lfoDisplay.toNearestInt().expanded (2)); };
    syncAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("lfoSync"),
        [this] (float v) { speed.setVisible (v <= 0.5f); speedSync.setVisible (v > 0.5f); });
    syncAttachment->sendInitialUpdate();
    registerHelp (depth, "Movement depth (LFO Amount): how strongly the movement moves the sound. 0 is still. "
                         "What it moves is chosen on the Movement tab, in Advanced (Brightness by default).");
    registerHelp (speed, "Movement speed (LFO Rate), in cycles per second.");
    registerHelp (speedSync, "Movement speed (LFO Sync Rate), in note lengths locked to the song's tempo.");
    registerHelp (lfoShape, "Movement shape: sine, triangle, saw down, saw up, square or random.");

    // ---- Filter ----
    addSlider (lowCut, "lowCut", Theme::Module::tone, true);
    addSlider (cutoff, "cutoff", Theme::Module::tone, true);
    lowCut.onValueChange = cutoff.onValueChange = [this] { repaint (filterDisplay.toNearestInt().expanded (2)); };
    Theme::setModule (slope, Theme::Module::tone);
    addAndMakeVisible (slope);
    buttonAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "filterSlope", slope));
    slope.onStateChange = [this] { repaint (filterDisplay.toNearestInt().expanded (2)); };
    registerHelp (lowCut, "High Pass (low cut): takes the lows out of the sound. All the way down, it's off.");
    registerHelp (cutoff, "Low Pass (Brightness, the filter cutoff): turn down for a darker, softer sound.");
    registerHelp (slope, "Slope: off is a gentle filter; on is steep (24 dB per octave), for a darker, more dramatic cut.");

    // ---- Reverb (Space) ----
    Theme::setModule (reverbOn, Theme::Module::effects);
    addAndMakeVisible (reverbOn);
    buttonAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "reverbOn", reverbOn));
    reverbOn.onStateChange = [this] { showOnState(); };
    addSlider (reverbMix, "reverbMix", Theme::Module::effects, true);
    addSlider (reverbLength, "reverbSize", Theme::Module::effects, false);
    reverbLength.onValueChange = [this] { repaint (roomDisplay.toNearestInt().expanded (2)); };

    // Tone is Darkness turned around: up is brighter.
    Theme::setModule (reverbTone, Theme::Module::effects);
    reverbTone.setTitle ("Reverb Tone");
    reverbTone.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    reverbTone.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    reverbTone.setRange (0.0, 1.0);
    reverbTone.setDoubleClickReturnValue (true, 1.0 - (double) state.getParameter ("reverbDamping")->getDefaultValue());
    addAndMakeVisible (reverbTone);
    toneAttachment = std::make_unique<juce::ParameterAttachment> (
        *state.getParameter ("reverbDamping"),
        [this] (float damping) { reverbTone.setValue (1.0 - (double) damping, juce::dontSendNotification); });
    reverbTone.onDragStart = [this] { toneAttachment->beginGesture(); };
    reverbTone.onValueChange = [this] { toneAttachment->setValueAsPartOfGesture (1.0f - (float) reverbTone.getValue()); };
    reverbTone.onDragEnd = [this] { toneAttachment->endGesture(); };
    toneAttachment->sendInitialUpdate();

    registerHelp (reverbOn, "Reverb on or off: puts the sound in a room or hall.");
    registerHelp (reverbMix, "Reverb Mix: how loud the reverb is. The clean sound stays at full level.");
    registerHelp (reverbLength, "Reverb Length (Room Size): a small room or a long, washy hall.");
    registerHelp (reverbTone, "Reverb Tone: how bright the reverb is. Down is darker and softer (this is Darkness on the Effects tab in Advanced, turned around).");

    // ---- Tape ----
    Theme::setModule (tapeOn, Theme::Module::effects);
    addAndMakeVisible (tapeOn);
    buttonAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "tapeOn", tapeOn));
    tapeOn.onStateChange = [this] { showOnState(); };
    addSlider (tapeWarmth, "tapeWarmth", Theme::Module::effects, true);
    addSlider (tapeWobble, "tapeWobble", Theme::Module::effects, false);
    addSlider (tapeHiss, "tapeHiss", Theme::Module::effects, false);
    registerHelp (tapeOn, "Tape on or off: as if the whole sound were recorded to tape.");
    registerHelp (tapeWarmth, "Tape Warmth: rounds off the sound, adds weight to the low end and softens the highs.");
    registerHelp (tapeWobble, "Tape Wobble: the pitch drifts slowly, like an old tape machine.");
    registerHelp (tapeHiss, "Tape Hiss: the faint, steady hiss of tape.");

    showOnState();
    tags = tagLine();
    tagSwap.setText (tags);
    startTimerHz (4);
}

PlayPage::~PlayPage() = default;

void PlayPage::addSlider (juce::Slider& slider, const char* paramID, Theme::Module module, bool vertical)
{
    Theme::setModule (slider, module);
    slider.setSliderStyle (vertical ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setTitle (state.getParameter (paramID)->getName (64));
    addAndMakeVisible (slider);
    sliderAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramID, slider));
    if (auto* param = state.getParameter (paramID))
        slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
}

// A switched-off effect's controls are dimmed, and its card's border turns gray.
void PlayPage::showOnState()
{
    for (auto* c : { (juce::Component*) &halfTimeLengths[0], (juce::Component*) &halfTimeLengths[1], (juce::Component*) &halfTimeLengths[2] })
        c->setAlpha (halfTimeOn.getToggleState() ? 1.0f : 0.5f);
    for (auto* c : { &reverbMix, &reverbLength, &reverbTone })
        c->setAlpha (reverbOn.getToggleState() ? 1.0f : 0.45f);
    for (auto* c : { &tapeWarmth, &tapeWobble, &tapeHiss })
        c->setAlpha (tapeOn.getToggleState() ? 1.0f : 0.45f);
    repaint();
}

// What kind of sound this is, in a few words above the waves: "Bass · Mono · Glide 80 ms · Sub 40 % · Basic Shapes".
juce::String PlayPage::tagLine() const
{
    juce::StringArray parts;
    const auto name = processor.getPresetName();
    juce::String category = processor.getPresetFile() != juce::File() ? juce::String ("Your preset") : juce::String();
    for (auto& preset : FactoryPresets::list())
        if (category.isEmpty() && name == preset.name)
            category = juce::String (preset.category).isEmpty() ? juce::String ("Init") : juce::String (preset.category);
    if (category.isEmpty())
        category = processor.isOnRoll() ? "Roll " + juce::String (processor.getRollNumber()) + " of " + juce::String (processor.getRollCount())
                                        : juce::String ("New sound");
    parts.add (category);

    auto value = [this] (const char* id) { return state.getRawParameterValue (id)->load(); };
    if (value ("mono") > 0.5f)    parts.add ("Mono");
    if (value ("glide") > 0.0005f) parts.add ("Glide " + Format::seconds (value ("glide")));
    if (value ("sub") > 0.005f)   parts.add ("Sub " + Format::percent (value ("sub")));
    if (value ("unisonVoices") > 1.5f) parts.add (juce::String (juce::roundToInt (value ("unisonVoices"))) + " copies");
    parts.add (processor.getTableChoice().name);
    if (const auto leaning = processor.getRollLeaning(); leaning.isNotEmpty())
        parts.add ("Leaning toward " + leaning);
    if (processor.getRollLocks() != 0)
        parts.add ("Keeping the " + RollBar::lockedParts (processor.getRollLocks()));
    return parts.joinIntoString ("  \xc2\xb7  ");
}

void PlayPage::timerCallback()
{
    const auto now = tagLine();
    if (now != tags)
    {
        tags = now;
        tagSwap.setText (tags);
    }
}

void PlayPage::paint (juce::Graphics& g)
{
    const auto& p = Theme::get();

    // The sound's panel, with its border in the Sound colour.
    g.setColour (p.panel);
    Theme::fillSquircle (g, hero, Panel::panelRadius);
    g.setColour (p.sound);
    Theme::strokeSquircle (g, hero, Panel::panelRadius, 1.5f);

    // The tags: the first (the category) in white, the rest soft.
    tagSwap.paint (g, tagsArea.toFloat(), [] (juce::Graphics& gg, const juce::String& line, juce::Rectangle<float> area)
    {
        const auto& pp = Theme::get();
        const auto first = line.upToFirstOccurrenceOf ("  \xc2\xb7  ", false, false);
        const auto rest = line.fromFirstOccurrenceOf (first, false, false);
        const auto boldFont = Theme::bold (12.5f), plainFont = Theme::regular (12.5f);
        const float firstWidth = juce::GlyphArrangement::getStringWidth (boldFont, first);
        const float restWidth = juce::GlyphArrangement::getStringWidth (plainFont, rest);
        const float x = juce::jmax (area.getX() + 14.0f, area.getCentreX() - (firstWidth + restWidth) * 0.5f); // a long line ends in "..."
        gg.setFont (boldFont);
        gg.setColour (pp.ink);
        gg.drawText (first, juce::Rectangle<float> (x, area.getY(), firstWidth + 2.0f, area.getHeight()), juce::Justification::centredLeft);
        gg.setFont (plainFont);
        gg.setColour (pp.soft);
        gg.drawText (rest, juce::Rectangle<float> (x + firstWidth, area.getY(), juce::jmin (restWidth + 4.0f, area.getRight() - 14.0f - x - firstWidth), area.getHeight()), juce::Justification::centredLeft);
    });

    g.setColour (p.ink);
    g.setFont (Theme::bold (13.0f));
    g.drawText ("Attack", attackLabel, juce::Justification::centred);
    g.drawText ("Release", releaseLabel, juce::Justification::centred);

    // The cards: a squircle with a border in its colour (gray while its effect is off), and a title.
    const std::array<const char*, numCards> titles { "Wave Shape", "Half Time", "Movement", "Filter", "Reverb", "Tape" };
    const std::array<Theme::Module, numCards> modules { Theme::Module::sound, Theme::Module::effects, Theme::Module::motion,
                                                        Theme::Module::tone, Theme::Module::effects, Theme::Module::effects };
    const std::array<bool, numCards> on { true, halfTimeOn.getToggleState(), true, true, reverbOn.getToggleState(), tapeOn.getToggleState() };
    const std::array<bool, numCards> hasPower { false, true, false, false, true, true };
    for (int i = 0; i < numCards; ++i)
    {
        const auto card = cards[(size_t) i];
        g.setColour (p.panel);
        Theme::fillSquircle (g, card, (float) cardRadius);
        g.setColour (on[(size_t) i] ? Theme::moduleColour (modules[(size_t) i]) : p.edge);
        Theme::strokeSquircle (g, card, (float) cardRadius, 1.5f);

        g.setColour (p.ink);
        g.setFont (Theme::bold (12.5f));
        g.drawText (titles[(size_t) i], card.reduced (9.0f, 0.0f).withTrimmedLeft (hasPower[(size_t) i] ? 18.0f : 0.0f)
                                            .withTrimmedTop (8.0f).withHeight (18.0f).toNearestInt(), juce::Justification::centredLeft);
    }

    // Small labels under the controls.
    g.setFont (Theme::regular (10.5f));
    g.setColour (p.soft);
    for (auto& label : labels)
        g.drawText (label.text, label.area, juce::Justification::centred);

    g.setColour (p.ink);
    g.setFont (Theme::regular (11.5f));
    g.drawText (Format::percent (waveShape.getValue()), waveShapeValue, juce::Justification::centred);

    // Movement: the LFO's shape, once through.
    {
        const int shape = juce::roundToInt (lfoShape.getValue());
        juce::Path path;
        for (int k = 0; k <= 60; ++k)
        {
            const float t = (float) k / 60.0f;
            const float y = lfoDisplay.getCentreY() - Lfo::valueAt (shape, t, 3u) * lfoDisplay.getHeight() * 0.42f;
            const float x = lfoDisplay.getX() + t * lfoDisplay.getWidth();
            if (k == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
        }
        g.setColour (p.motion);
        g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Filter: the pass band, from the High Pass to the Low Pass (on a log scale from 20 Hz to 20 kHz). Steeper with Slope.
    {
        auto xFor = [this] (double hz) { return filterDisplay.getX() + (float) (std::log (hz / 20.0) / std::log (1000.0)) * filterDisplay.getWidth(); };
        const float low = xFor (lowCut.getValue()), high = xFor (cutoff.getValue());
        const float edge = slope.getToggleState() ? 4.0f : 9.0f;
        const float top = filterDisplay.getY() + 4.0f, bottom = filterDisplay.getBottom();
        juce::Path path;
        path.startNewSubPath (juce::jmax (filterDisplay.getX(), low - edge), bottom);
        path.cubicTo (low - edge * 0.3f, bottom, low - edge * 0.2f, top, low + edge, top);
        path.lineTo (juce::jmax (low + edge, high - edge), top);
        path.cubicTo (high + edge * 0.2f, top, high + edge * 0.3f, bottom, juce::jmin (filterDisplay.getRight(), high + edge), bottom);
        g.setColour (p.tone);
        g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Reverb: rings, more of them for a bigger room.
    {
        const auto c = roomDisplay.getCentre();
        const int rings = 3 + juce::roundToInt (reverbLength.getValue() * 5.0);
        g.setColour (p.effects.withMultipliedAlpha (reverbOn.getToggleState() ? 1.0f : 0.45f));
        for (int i = 1; i <= rings; ++i)
        {
            const float r = (float) i * roomDisplay.getHeight() * 0.5f / (float) rings;
            g.setOpacity (reverbOn.getToggleState() ? 1.0f - (float) i / ((float) rings + 1.5f) : 0.3f);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), 1.1f);
        }
        g.setOpacity (1.0f);
    }

    // Tape: two reels.
    {
        g.setColour (p.effects.withMultipliedAlpha (tapeOn.getToggleState() ? 1.0f : 0.45f));
        const float r = reelsDisplay.getHeight() * 0.36f;
        for (float cx : { reelsDisplay.getX() + reelsDisplay.getWidth() * 0.27f, reelsDisplay.getX() + reelsDisplay.getWidth() * 0.73f })
        {
            const juce::Point<float> c (cx, reelsDisplay.getY() + r + 1.0f);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), 1.6f);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c));
        }
        g.drawLine (reelsDisplay.getX() + 3.0f, reelsDisplay.getBottom() - 1.0f, reelsDisplay.getRight() - 3.0f, reelsDisplay.getBottom() - 1.0f, 1.2f);
    }
}

void PlayPage::resized()
{
    auto area = getLocalBounds();
    hero = area.removeFromTop (heroHeight).toFloat();
    area.removeFromTop (8);

    // ---- The waves, Attack and Release ----
    {
        auto h = hero.toNearestInt();
        // The Roll button itself is centered, unless that would push the row's end off the panel.
        const int rowX = juce::jmax (h.getX() + 14, juce::jmin (h.getCentreX() - RollBar::rollCentre, h.getRight() - 14 - RollBar::rowWidth));
        rollBar.setBounds (rowX, h.getY() + 14, RollBar::rowWidth, 38);
        tagsArea = h.withTrimmedTop (60).withHeight (20);
        auto sides = h.withTrimmedTop (90).withTrimmedBottom (20);
        auto left = sides.removeFromLeft (84).withTrimmedLeft (20);
        auto right = sides.removeFromRight (84).withTrimmedRight (20);
        attackLabel = left.removeFromBottom (22);
        releaseLabel = right.removeFromBottom (22);
        left.removeFromBottom (8);
        right.removeFromBottom (8);
        attack.setBounds (left);
        release.setBounds (right);
        wave.setBounds (sides.reduced (10, 0));
    }

    // ---- The cards ----
    labels.clear();
    const int total = (int) std::accumulate (cardWidths.begin(), cardWidths.end(), 0) + cardGap * (numCards - 1);
    const float stretch = (float) area.getWidth() / (float) total;
    int x = area.getX();
    for (int i = 0; i < numCards; ++i)
    {
        const int w = i == numCards - 1 ? area.getRight() - x : juce::roundToInt ((float) cardWidths[(size_t) i] * stretch);
        cards[(size_t) i] = juce::Rectangle<int> (x, area.getY(), w, juce::jmin (cardHeight, area.getHeight())).toFloat();
        x += w + cardGap;
    }

    auto content = [this] (int i) { return cards[(size_t) i].toNearestInt().reduced (8, 0).withTrimmedTop (36).withTrimmedBottom (10); };
    auto label = [this] (juce::Rectangle<int> under, const juce::String& text, int width = 64)
    {
        labels.push_back ({ juce::Rectangle<int> (width, 14).withCentre ({ under.getCentreX(), under.getBottom() + 10 }), text });
    };
    auto powerAt = [this] (PowerButton& b, int i) { b.setBounds (cards[(size_t) i].toNearestInt().getX() + 6, cards[(size_t) i].toNearestInt().getY() + 6, 22, 22); };
    constexpr int sliderHeight = 104, knob = 32;

    // Wave Shape: one slider, its value under it.
    {
        auto c = content (waveShapeCard);
        waveShape.setBounds (c.withSizeKeepingCentre (34, sliderHeight).withY (c.getY() + 4));
        waveShapeValue = juce::Rectangle<int> (c.getWidth(), 16).withCentre ({ c.getCentreX(), waveShape.getBottom() + 12 });
    }

    // Half Time: the switch beside the title, the three lengths below.
    {
        powerAt (halfTimeOn, halfTimeCard);
        auto c = content (halfTimeCard);
        c.removeFromTop (4);
        for (auto& b : halfTimeLengths)
        {
            b.setBounds (c.removeFromTop (30));
            c.removeFromTop (7);
        }
    }

    // Movement: Depth on the left; the shape, then Speed and Shape knobs, on the right.
    {
        auto c = content (movementCard);
        auto sliderColumn = c.removeFromLeft (34);
        depth.setBounds (sliderColumn.withHeight (sliderHeight).withY (c.getY() + 4));
        label (depth.getBounds(), "Depth");
        c.removeFromLeft (6);
        lfoDisplay = c.withHeight (28).withY (c.getY() + 4).reduced (2, 0).toFloat();
        auto knobs = c.withTrimmedTop (44).withHeight (knob);
        const int half = knobs.getWidth() / 2;
        speed.setBounds (knobs.removeFromLeft (half).withSizeKeepingCentre (knob, knob));
        speedSync.setBounds (speed.getBounds());
        lfoShape.setBounds (knobs.withSizeKeepingCentre (knob, knob));
        label (speed.getBounds(), "Speed", 40);
        label (lfoShape.getBounds(), "Shape", 40);
    }

    // Filter: High Pass on the left, Low Pass on the right, the curve and Slope between.
    {
        auto c = content (filterCard);
        auto leftColumn = c.removeFromLeft (34), rightColumn = c.removeFromRight (34);
        lowCut.setBounds (leftColumn.withHeight (sliderHeight).withY (c.getY() + 4));
        cutoff.setBounds (rightColumn.withHeight (sliderHeight).withY (c.getY() + 4));
        label (lowCut.getBounds(), "High Pass", 56);
        label (cutoff.getBounds(), "Low Pass", 56);
        c.reduce (4, 0);
        filterDisplay = c.withHeight (40).withY (c.getY() + 6).toFloat();
        slope.setBounds (c.withY (c.getY() + 62).withHeight (22));
        label (slope.getBounds(), "Slope", 40);
    }

    // Reverb: Mix on the left; the room, then Length and Tone, on the right.
    {
        powerAt (reverbOn, reverbCard);
        auto c = content (reverbCard);
        auto sliderColumn = c.removeFromLeft (34);
        reverbMix.setBounds (sliderColumn.withHeight (sliderHeight).withY (c.getY() + 4));
        label (reverbMix.getBounds(), "Mix");
        c.removeFromLeft (6);
        roomDisplay = c.withHeight (38).withY (c.getY() + 2).toFloat();
        auto knobs = c.withTrimmedTop (48).withHeight (knob);
        const int half = knobs.getWidth() / 2;
        reverbLength.setBounds (knobs.removeFromLeft (half).withSizeKeepingCentre (knob, knob));
        reverbTone.setBounds (knobs.withSizeKeepingCentre (knob, knob));
        label (reverbLength.getBounds(), "Length", 40);
        label (reverbTone.getBounds(), "Tone", 40);
    }

    // Tape: Warmth on the left; the reels, then Wobble and Hiss, on the right.
    {
        powerAt (tapeOn, tapeCard);
        auto c = content (tapeCard);
        auto sliderColumn = c.removeFromLeft (34);
        tapeWarmth.setBounds (sliderColumn.withHeight (sliderHeight).withY (c.getY() + 4));
        label (tapeWarmth.getBounds(), "Warmth");
        c.removeFromLeft (4);
        reelsDisplay = c.withHeight (34).withY (c.getY() + 4).toFloat();
        auto knobs = c.withTrimmedTop (48).withHeight (knob);
        const int half = knobs.getWidth() / 2;
        tapeWobble.setBounds (knobs.removeFromLeft (half).withSizeKeepingCentre (knob, knob));
        tapeHiss.setBounds (knobs.withSizeKeepingCentre (knob, knob));
        label (tapeWobble.getBounds(), "Wobble", 40);
        label (tapeHiss.getBounds(), "Hiss", 36);
    }
}
