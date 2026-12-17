#include "ChordsPage.h"
#include "Settings.h"

namespace
{
    constexpr int pad = 20;
    constexpr int cardHeight = 124, cardGap = 10;
    constexpr float cardRadius = 12.0f;

    // The roll row: [<] [Roll] [>]  [Key] [Mood] [Length] [Style]
    constexpr int arrow = 34, rollWidth = 220, menuWidth = 118, lengthWidth = 104, gap = 6, groupGap = 16;
    constexpr int rowWidth = arrow + gap + rollWidth + gap + arrow + groupGap + menuWidth + gap + menuWidth + gap + lengthWidth + gap + menuWidth;

    juce::String keyChoiceName (int key)  { return key == Chords::anyKey ? juce::String ("Any key") : juce::String ("Key of ") + Chords::keyNames[(size_t) key]; }
    juce::String lengthName (int length)  { return juce::String (length) + " chords"; }
    juce::String lineWord (int kind)      { return kind == (int) Chords::Line::bassline ? "bassline" : "melody"; }
}

//==============================================================================
ChordsPage::ChordsPage (LapizAudioProcessor& p, HelpRegistrar registerHelp)
    : processor (p), drag (p, false), lineDrag (p, true)
{
    mood = Settings::loadChordMood();
    key = Settings::loadChordKey();
    length = Settings::loadChordLength();
    style = Settings::loadChordStyle();
    lineKind = Settings::loadLineKind();

    for (juce::Component* c : { (juce::Component*) &back, (juce::Component*) &roll, (juce::Component*) &forward,
                                (juce::Component*) &keyMenu, (juce::Component*) &moodMenu, (juce::Component*) &lengthMenu,
                                (juce::Component*) &styleMenu, (juce::Component*) &play, (juce::Component*) &drag,
                                (juce::Component*) &save, (juce::Component*) &lineRoll, (juce::Component*) &lineMenu,
                                (juce::Component*) &lineDrag })
        addAndMakeVisible (c);

    roll.onClick = [this] { processor.rollProgression ((Chords::Mood) mood, key, length, (Chords::Style) style); };
    lineRoll.onClick = [this] { processor.rollLine ((Chords::Line) lineKind); };
    styleMenu.onClick = [this] { showMenu (3); };
    lineMenu.onClick = [this] { showMenu (4); };
    back.onClick = [this] { processor.backToProgression(); };
    forward.onClick = [this] { processor.forwardToProgression(); };
    keyMenu.onClick = [this] { showMenu (0); };
    moodMenu.onClick = [this] { showMenu (1); };
    lengthMenu.onClick = [this] { showMenu (2); };
    play.onClick = [this]
    {
        auto& player = processor.getChordPlayer();
        if (player.getPlayingChord() >= 0)
            player.stop();
        else
            player.playAll();
    };
    save.onClick = [this] { saveMidi(); };
    Theme::setModule (play, Theme::Module::sound);

    registerHelp (roll, "Roll a progression: makes a new chord progression in the key and mood you picked. Every roll is different. "
                        "Click a chord to hear it, or Play to hear them all on LAPiZ's current sound.");
    registerHelp (back, "Back: returns to the progression you rolled before this one.");
    registerHelp (forward, "Forward: goes to your next progression again, after you've gone back.");
    registerHelp (keyMenu, "Key: the key the chords are in. Any key picks one at random.");
    registerHelp (moodMenu, "Mood: the feel of the chords. Happy and Epic are bright and big, Sad and Dark are minor, Dreamy and Chill use "
                            "richer jazzy chords. Any mood picks one at random.");
    registerHelp (lengthMenu, "Length: 4 or 8 chords, a bar each.");
    registerHelp (styleMenu, "Style: how the chords are played. Block holds them for the bar, Pulse repeats them in eighths, Strum rolls "
                             "through them like a guitar and Arp plays them one note at a time. Picking one changes the progression "
                             "you have; Any style picks one for each new roll.");
    registerHelp (lineRoll, "Roll a melody (or a bassline): makes a new line that fits these chords. Roll again for another one. "
                            "New progressions get a new line too, until you remove it.");
    registerHelp (lineMenu, "Melody or Bassline: what the die next to it rolls. A melody sits above the chords; a bassline takes "
                            "over the low end from them. Remove the line to go back to chords alone.");
    registerHelp (lineDrag, "Drag the line: drag the melody or bassline into FL Studio on its own, to put it on another instrument.");
    registerHelp (play, "Play: hear the progression on LAPiZ's current sound, a bar per chord at your song's tempo. Click again to stop. "
                        "Change the sound while it plays to hear the chords on another one.");
    registerHelp (drag, "Drag the chords: drag this into FL Studio's playlist or piano roll to drop in the chords, in their style, "
                        "as notes you can edit. They work on any instrument, not just LAPiZ.");
    registerHelp (save, "Save MIDI: saves the chords as a MIDI file in Documents\\LAPiZ\\Chords, and the melody or bassline as "
                        "another file next to it.");

    processor.addChangeListener (this);
    refresh();
}

ChordsPage::~ChordsPage()
{
    processor.removeChangeListener (this);
}

void ChordsPage::visibilityChanged()
{
    if (isVisible())
        startTimerHz (30);
    else
        stopTimer();
}

juce::File ChordsPage::chordsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("LAPiZ").getChildFile ("Chords");
}

juce::File ChordsPage::writeDragFile (LapizAudioProcessor& p, bool line)
{
    if (! p.hasProgression() || (line && p.getProgression().lineNotes.empty()))
        return {};
    const auto& progression = p.getProgression();
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LAPiZ Chords")
                          .getChildFile (Chords::fileName (progression, line));
    const auto midi = line ? Chords::lineToMidi (progression, p.getSongTempo()) : Chords::toMidi (progression, p.getSongTempo());
    return Chords::writeMidi (midi, file) ? file : juce::File();
}

void ChordsPage::saveMidi()
{
    if (! processor.hasProgression())
        return;
    const auto& progression = processor.getProgression();
    const auto file = chordsFolder().getChildFile (Chords::fileName (progression)).getNonexistentSibling (false);
    bool ok = Chords::writeMidi (progression, processor.getSongTempo(), file);
    juce::String saved = file.getFileName();
    if (ok && ! progression.lineNotes.empty())
    {
        const auto lineFile = chordsFolder().getChildFile (Chords::fileName (progression, true)).getNonexistentSibling (false);
        ok = Chords::writeMidi (Chords::lineToMidi (progression, processor.getSongTempo()), lineFile);
        saved << " and " << lineFile.getFileName();
    }
    status = ok ? "Saved " + saved + " in Documents\\LAPiZ\\Chords" : juce::String ("Couldn't save the MIDI file.");
    statusTicks = 30 * 6;
    updateTitle();
}

juce::String ChordsPage::titleLine() const
{
    if (! processor.hasProgression())
        return {};
    const auto& progression = processor.getProgression();
    const juce::String dot (juce::CharPointer_UTF8 ("  \xc2\xb7  "));
    return Chords::title (progression) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + Chords::styleNames[(size_t) progression.style]
         + (progression.lineNotes.empty() ? juce::String() : " + " + lineWord ((int) progression.line))
         + dot + "Progression " + juce::String (processor.getProgressionNumber()) + " of " + juce::String (processor.getProgressionCount());
}

void ChordsPage::updateTitle()
{
    titleSwap.setText (status.isNotEmpty() ? status : titleLine());
}

float ChordsPage::popAt (double start, float delay) const
{
    return start < 0.0 ? 1.0f : Motion::springIn ((float) (Motion::now() - start) - delay, Motion::quick);
}

void ChordsPage::refresh()
{
    const bool has = processor.hasProgression();
    const bool hasLine = has && ! processor.getProgression().lineNotes.empty();
    back.setEnabled (processor.canGoBackToProgression());
    forward.setEnabled (processor.canGoForwardToProgression());
    play.setEnabled (has);
    save.setEnabled (has);
    drag.setEnabled (has);
    lineRoll.setEnabled (has);
    lineDrag.setEnabled (hasLine);
    keyMenu.setButtonText (keyChoiceName (key));
    moodMenu.setButtonText (Chords::moodNames[(size_t) mood]);
    lengthMenu.setButtonText (lengthName (length));
    // The style menu shows the progression's style, or Any style when that's what new rolls get.
    styleMenu.setButtonText (style == 0 || ! has ? juce::String (Chords::styleNames[(size_t) style])
                                                 : juce::String (Chords::styleNames[(size_t) processor.getProgression().style]));
    if (hasLine)
        lineKind = (int) processor.getProgression().line;
    lineMenu.setButtonText (Chords::lineNames[(size_t) lineKind]);
    lineRoll.setText ("Roll a " + lineWord (lineKind));
    lineDrag.repaint();
    status = {};
    statusTicks = 0;

    // What's new pops in: the whole progression, or just its line.
    juce::String chordsKey ("none"), lineKey;
    if (has)
    {
        const auto& p = processor.getProgression();
        chordsKey = juce::String (processor.getProgressionNumber()) + "/" + juce::String (processor.getProgressionCount())
                  + "/" + juce::String ((int) p.style) + "/" + juce::String ((int) p.chords.size());
        for (const auto& n : p.lineNotes)
            lineKey << n.note << ":" << n.start << " ";
    }
    if (primed && Motion::canAnimate (*this) && (chordsKey != shownChords || lineKey != shownLine) && has)
    {
        const double t = Motion::now();
        if (chordsKey != shownChords)
            popStart = t;
        else
            linePopStart = t;
        popEnd = t + 1.4;
        popDriver.start();
    }
    shownChords = chordsKey;
    shownLine = lineKey;
    primed = true;

    updateTitle();
    resized();
    repaint();
}

void ChordsPage::showMenu (int which)
{
    juce::PopupMenu menu;
    MenuButton* target = &keyMenu;
    if (which == 0)
    {
        menu.addSectionHeader ("Key");
        menu.addItem (100, "Any key", true, key == Chords::anyKey);
        for (int k = 0; k < 12; ++k)
            menu.addItem (101 + k, Chords::keyNames[(size_t) k], true, key == k);
    }
    else if (which == 1)
    {
        target = &moodMenu;
        menu.addSectionHeader ("Mood");
        for (int m = 0; m < (int) Chords::moodNames.size(); ++m)
            menu.addItem (200 + m, Chords::moodNames[(size_t) m], true, mood == m);
    }
    else if (which == 2)
    {
        target = &lengthMenu;
        menu.addSectionHeader ("Length");
        for (int l : Chords::lengths)
            menu.addItem (300 + l, lengthName (l), true, length == l);
    }
    else if (which == 3)
    {
        target = &styleMenu;
        const int current = processor.hasProgression() ? (int) processor.getProgression().style : -1;
        menu.addSectionHeader ("Style");
        menu.addItem (400, "Any style (each roll picks one)", true, style == 0);
        menu.addSeparator();
        for (int st = 1; st < (int) Chords::styleNames.size(); ++st)
            menu.addItem (400 + st, Chords::styleNames[(size_t) st], true, style != 0 ? style == st : current == st);
    }
    else
    {
        target = &lineMenu;
        const bool hasLine = processor.hasProgression() && ! processor.getProgression().lineNotes.empty();
        menu.addSectionHeader ("Line");
        menu.addItem (501, "Melody", true, lineKind == 1);
        menu.addItem (502, "Bassline", true, lineKind == 2);
        menu.addSeparator();
        menu.addItem (500, "Remove the line", hasLine);
    }

    juce::Component::SafePointer<ChordsPage> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [safeThis] (int result)
    {
        if (safeThis == nullptr || result <= 0)
            return;
        auto& self = *safeThis;
        if (result >= 500)
        {
            // A new kind rolls a new line straight away if you have one; Remove takes it away.
            const bool hasLine = self.processor.hasProgression() && ! self.processor.getProgression().lineNotes.empty();
            if (result == 500)
                self.processor.rollLine (Chords::Line::none);
            else
            {
                self.lineKind = result - 500;
                if (hasLine && (int) self.processor.getProgression().line != self.lineKind)
                    self.processor.rollLine ((Chords::Line) self.lineKind);
            }
            Settings::saveChordStyleAndLine (self.style, self.lineKind);
            self.refresh();
            return;
        }
        if (result >= 400)
        {
            // A style plays the progression you have that way, and new rolls too; Any style is for new rolls.
            self.style = result - 400;
            if (self.style != 0)
                self.processor.setProgressionStyle ((Chords::Style) self.style);
            Settings::saveChordStyleAndLine (self.style, self.lineKind);
            self.refresh();
            return;
        }
        if (result >= 300)      safeThis->length = result - 300;
        else if (result >= 200) safeThis->mood = result - 200;
        else if (result >= 101) safeThis->key = result - 101;
        else                    safeThis->key = Chords::anyKey;
        Settings::saveChordChoices (safeThis->mood, safeThis->key, safeThis->length);
        safeThis->refresh();
    });
}

void ChordsPage::timerCallback()
{
    const int playing = processor.getChordPlayer().getPlayingChord();
    const bool all = processor.getChordPlayer().isPlayingAll();
    const int shown = all ? playing + 100 : playing;
    if (statusTicks > 0 && --statusTicks == 0)
    {
        status = {};
        updateTitle();
    }
    if (shown != shownPlaying)
    {
        shownPlaying = shown;
        play.setButtonText (playing >= 0 ? "Stop" : "Play");
        repaint();
    }
}

int ChordsPage::cardAt (juce::Point<int> position) const
{
    for (size_t i = 0; i < cards.size(); ++i)
        if (cards[i].contains (position.toFloat()))
            return (int) i;
    return -1;
}

void ChordsPage::mouseUp (const juce::MouseEvent& e)
{
    const int card = e.mouseWasClicked() ? cardAt (e.getPosition()) : -1;
    if (card >= 0)
        processor.getChordPlayer().playOne (card);
}

void ChordsPage::resized()
{
    auto area = getLocalBounds().reduced (pad, 0);
    area.removeFromTop (12);

    auto row = area.removeFromTop (40).withSizeKeepingCentre (rowWidth, 40);
    back.setBounds (row.removeFromLeft (arrow));
    row.removeFromLeft (gap);
    roll.setBounds (row.removeFromLeft (rollWidth));
    row.removeFromLeft (gap);
    forward.setBounds (row.removeFromLeft (arrow));
    row.removeFromLeft (groupGap);
    keyMenu.setBounds (row.removeFromLeft (menuWidth).reduced (0, 3));
    row.removeFromLeft (gap);
    moodMenu.setBounds (row.removeFromLeft (menuWidth).reduced (0, 3));
    row.removeFromLeft (gap);
    lengthMenu.setBounds (row.removeFromLeft (lengthWidth).reduced (0, 3));
    row.removeFromLeft (gap);
    styleMenu.setBounds (row.removeFromLeft (menuWidth).reduced (0, 3));

    area.removeFromTop (6);
    titleArea = area.removeFromTop (24);
    area.removeFromTop (8);

    // Bottom row: Play, the chords' drag handle and Save MIDI on the left; the line's die, menu and drag handle on the right.
    auto bottom = area.removeFromBottom (40);
    area.removeFromBottom (12);
    play.setBounds (bottom.removeFromLeft (96));
    bottom.removeFromLeft (8);
    drag.setBounds (bottom.removeFromLeft (218));
    bottom.removeFromLeft (8);
    save.setBounds (bottom.removeFromLeft (100));
    lineDrag.setBounds (bottom.removeFromRight (176));
    bottom.removeFromRight (8);
    lineMenu.setBounds (bottom.removeFromRight (112).reduced (0, 3));
    bottom.removeFromRight (6);
    lineRoll.setBounds (bottom.removeFromRight (juce::jmin (190, bottom.getWidth() - 16)));

    cardsArea = area.removeFromTop (cardHeight);
    area.removeFromTop (12);
    rollArea = area;

    cards.clear();
    if (processor.hasProgression())
    {
        const int n = (int) processor.getProgression().chords.size();
        const float width = ((float) cardsArea.getWidth() - (float) (cardGap * (n - 1))) / (float) n;
        for (int i = 0; i < n; ++i)
            cards.push_back (juce::Rectangle<float> ((float) cardsArea.getX() + (float) i * (width + (float) cardGap), (float) cardsArea.getY(),
                                                     width, (float) cardsArea.getHeight()));
    }
}

void ChordsPage::paint (juce::Graphics& g)
{
    const auto& p = Theme::get();

    if (! processor.hasProgression())
    {
        // Before the first roll: say what this page does.
        auto box = cardsArea.getUnion (rollArea).toFloat();
        g.setColour (p.panel);
        Theme::fillSquircle (g, box, cardRadius);
        g.setColour (p.edge);
        Theme::strokeSquircle (g, box, cardRadius, 1.0f);
        g.setColour (p.ink);
        g.setFont (Theme::bold (22.0f));
        g.drawText ("Endless chord progressions", box.withTrimmedBottom (box.getHeight() * 0.5f + 6.0f).withTrimmedTop (box.getHeight() * 0.5f - 40.0f),
                    juce::Justification::centredBottom);
        g.setColour (p.soft);
        g.setFont (Theme::regular (15.0f));
        g.drawFittedText ("Pick a key and a mood, or leave them on Any, and roll. Hear the chords on LAPiZ's sound,\n"
                          "then drag them into FL Studio as MIDI.",
                          box.withTrimmedTop (box.getHeight() * 0.5f + 6.0f).withHeight (48.0f).toNearestInt(), juce::Justification::centredTop, 2);
        return;
    }

    const auto& progression = processor.getProgression();
    const int playing = processor.getChordPlayer().getPlayingChord();

    // The title: key, mood, length and style, and which roll this is. Just after Save MIDI, where the files went.
    titleSwap.paint (g, titleArea.toFloat(), [this] (juce::Graphics& gg, const juce::String& text, juce::Rectangle<float> area)
    {
        gg.setFont (Theme::regular (13.5f));
        if (text == status && status.isNotEmpty())
        {
            gg.setColour (Theme::get().sound);
            gg.drawFittedText (text, area.toNearestInt(), juce::Justification::centred, 1, 0.8f);
        }
        else
        {
            gg.setColour (Theme::get().soft);
            gg.drawText (text, area, juce::Justification::centred);
        }
    });

    // While popping in, each card grows from a little smaller and fades in, a moment after the one before.
    struct PopLayer
    {
        PopLayer (juce::Graphics& graphics, juce::Point<float> centre, float popped) : g (graphics)
        {
            g.saveState();
            const float s = 0.82f + 0.18f * popped;
            if (s != 1.0f)
                g.addTransform (juce::AffineTransform::scale (s, s, centre.x, centre.y));
            const float alpha = juce::jlimit (0.0f, 1.0f, popped * 1.6f);
            layer = alpha < 0.999f;
            if (layer)
                g.beginTransparencyLayer (alpha);
        }
        ~PopLayer()
        {
            if (layer)
                g.endTransparencyLayer();
            g.restoreState();
        }
        juce::Graphics& g;
        bool layer = false;
    };

    // The chord cards.
    const bool wide = progression.chords.size() <= 4;
    for (size_t i = 0; i < cards.size() && i < progression.chords.size(); ++i)
    {
        const auto& chord = progression.chords[i];
        const auto card = cards[i];
        const PopLayer pop (g, card.getCentre(), popAt (popStart, 0.05f * (float) i));
        const bool on = (int) i == playing;
        g.setColour (on ? p.sound.withAlpha (0.18f) : p.panel);
        Theme::fillSquircle (g, card, cardRadius);
        g.setColour (on ? p.sound : p.edge);
        Theme::strokeSquircle (g, card, cardRadius, on ? 2.0f : 1.0f);

        auto inner = card.reduced (10.0f, 12.0f);
        g.setColour (p.ink);
        g.setFont (Theme::bold (wide ? 30.0f : 21.0f));
        g.drawFittedText (Chords::chordName (chord, progression), inner.removeFromTop (wide ? 38.0f : 30.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        g.setColour (on ? p.sound : p.soft);
        g.setFont (Theme::regular (13.5f));
        g.drawText (Chords::numeral (chord, progression), inner.removeFromTop (20.0f), juce::Justification::centred);

        // One octave of keys, with the chord's notes lit (the bass note's key brighter).
        auto keys = inner.removeFromBottom (30.0f).withSizeKeepingCentre (juce::jmin (inner.getWidth(), 150.0f), 30.0f);
        const float keyWidth = keys.getWidth() / 7.0f;
        static constexpr int whitePcs[] { 0, 2, 4, 5, 7, 9, 11 };
        static constexpr int blackPcs[] { 1, 3, -1, 6, 8, 10 };
        // Real piano colors in both looks, like the piano along the bottom.
        const auto whiteKey = juce::Colour (0xffeef1f6), blackKey = juce::Colour (0xff1b212b);
        auto lit = [&chord] (int pc) { for (size_t n = 1; n < chord.notes.size(); ++n) if (chord.notes[n] % 12 == pc) return true; return false; };
        const int bassPc = chord.notes.empty() ? -1 : chord.notes.front() % 12;
        for (int w = 0; w < 7; ++w)
        {
            const auto r = juce::Rectangle<float> (keys.getX() + (float) w * keyWidth, keys.getY(), keyWidth - 1.5f, keys.getHeight());
            const int pc = whitePcs[w];
            g.setColour (pc == bassPc ? p.sound : lit (pc) ? whiteKey.interpolatedWith (p.sound, 0.6f) : whiteKey);
            g.fillRoundedRectangle (r, 2.0f);
            g.setColour (blackKey.withAlpha (0.35f));
            g.drawRoundedRectangle (r.reduced (0.25f), 2.0f, 0.75f);
        }
        for (int b = 0; b < 6; ++b)
        {
            if (blackPcs[b] < 0)
                continue;
            const int pc = blackPcs[b];
            const auto r = juce::Rectangle<float> (keys.getX() + ((float) b + 1.0f) * keyWidth - keyWidth * 0.32f, keys.getY(),
                                                   keyWidth * 0.62f, keys.getHeight() * 0.6f);
            g.setColour (pc == bassPc ? p.sound : lit (pc) ? blackKey.interpolatedWith (p.sound, 0.75f) : blackKey);
            g.fillRoundedRectangle (r, 1.5f);
        }
    }

    // The notes over time, like a piano roll: a column per chord, a bar per note, drawn where and as long as it
    // plays, so the style shows. The low notes (the chords' bass, or the bassline) get their own lane at the bottom,
    // so the chords above have room to show how each note moves to the next. A melody is drawn in its own color.
    const auto roll = rollArea.toFloat();
    g.setColour (p.well);
    Theme::fillSquircle (g, roll, cardRadius);

    const auto chordNotes = Chords::chordNotes (progression);
    const auto& line = progression.lineNotes;
    const bool bassline = progression.line == Chords::Line::bassline && ! line.empty();
    constexpr int split = 48; // below this, a note goes in the bass lane
    int lowest = 127, highest = 0;
    auto widen = [&] (const std::vector<Chords::Note>& notes) { for (const auto& n : notes) if (n.note >= split) { lowest = juce::jmin (lowest, n.note); highest = juce::jmax (highest, n.note); } };
    widen (chordNotes);
    widen (line);
    if (lowest > highest)
    {
        lowest = 60;
        highest = 72;
    }
    const int bassLowest = 27, bassHighest = bassline ? Chords::bassHigh : 39;

    auto inner = roll.reduced (14.0f, 12.0f);
    auto bassLane = inner.removeFromBottom (inner.getHeight() * (bassline ? 0.3f : 0.2f));
    inner.removeFromBottom (8.0f);
    const float rowHeight = inner.getHeight() / (float) (highest - lowest + 1);
    const float bassRow = bassLane.getHeight() / (float) (bassHighest - bassLowest + 1);
    const double beats = Chords::totalBeats (progression);
    const float beatWidth = (float) (inner.getWidth() / beats);
    const float column = beatWidth * (float) Chords::beatsPerChord;

    g.setColour (p.edge);
    g.drawHorizontalLine ((int) (bassLane.getY() - 4.0f), inner.getX(), inner.getRight());
    for (size_t i = 0; i < progression.chords.size(); ++i)
    {
        const float x = inner.getX() + (float) i * column;
        if ((int) i == playing)
        {
            g.setColour (p.sound.withAlpha (0.1f));
            g.fillRect (juce::Rectangle<float> (x, roll.getY() + 4.0f, column, roll.getHeight() - 8.0f));
        }
        if (i > 0)
        {
            g.setColour (p.edge);
            g.drawVerticalLine ((int) x, roll.getY() + 8.0f, roll.getBottom() - 8.0f);
        }
    }

    // Each note pops in a moment after the ones before it, left to right, growing from its start.
    auto drawNote = [&] (const Chords::Note& n, juce::Colour colour, double start)
    {
        const float popped = popAt (start, 0.15f + 0.5f * (float) (n.start / beats));
        if (popped <= 0.0f)
            return;
        colour = colour.withMultipliedAlpha (juce::jlimit (0.0f, 1.0f, popped * 2.0f));
        const float x = inner.getX() + (float) n.start * beatWidth;
        const float w = juce::jmax (3.0f, ((float) n.length * beatWidth - 2.0f) * juce::jmin (1.12f, popped));
        juce::Rectangle<float> bar;
        if (n.note < split)
        {
            const float y = bassLane.getBottom() - (float) (n.note - bassLowest + 1) * bassRow;
            bar = juce::Rectangle<float> (x + 1.0f, y + bassRow * 0.5f - juce::jmax (6.0f, bassRow - 1.0f) * 0.5f, w, juce::jmax (6.0f, bassRow - 1.0f));
        }
        else
        {
            const float y = inner.getBottom() - (float) (n.note - lowest + 1) * rowHeight;
            const float h = juce::jmax (5.0f, juce::jmin (12.0f, rowHeight - 1.0f));
            bar = juce::Rectangle<float> (x + 1.0f, y + rowHeight * 0.5f - h * 0.5f, w, h);
        }
        g.setColour (colour);
        g.fillRoundedRectangle (bar, juce::jmin (3.0f, bar.getHeight() * 0.4f));
    };
    for (const auto& n : chordNotes)
        drawNote (n, n.note < split ? p.sound.darker (0.3f) : p.sound, popStart);
    const auto lineColour = bassline ? p.sound.darker (0.3f).interpolatedWith (p.ink, 0.35f) : p.motion;
    for (const auto& n : line)
        drawNote (n, lineColour, popStart >= 0.0 ? popStart : linePopStart);
}

//==============================================================================
void ChordsPage::DragHandle::paint (juce::Graphics& g)
{
    const auto& p = Theme::get();
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    const bool hot = isMouseOverOrDragging() && isEnabled();

    g.setColour (p.sound.withAlpha ((hot ? 0.22f : 0.1f) * alpha));
    Theme::fillSquircle (g, r, 8.0f);
    juce::Path outline = Theme::squircle (r, 8.0f);
    juce::Path dashed;
    const float dashes[] { 5.0f, 4.0f };
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
    g.setColour (p.sound.withAlpha (alpha));
    g.fillPath (dashed);

    // A little MIDI file: a page with three notes on it.
    const auto icon = juce::Rectangle<float> (r.getX() + 14.0f, r.getCentreY() - 11.0f, 17.0f, 22.0f);
    g.drawRoundedRectangle (icon, 2.5f, 1.5f);
    for (int i = 0; i < 3; ++i)
        g.fillRoundedRectangle (juce::Rectangle<float> (icon.getX() + 3.5f + (float) i * 1.5f, icon.getY() + 5.0f + (float) i * 4.5f, 7.0f, 2.5f), 1.0f);

    g.setColour (p.ink.withAlpha (alpha));
    g.setFont (Theme::bold (13.5f));
    const auto* kind = processor.hasProgression() && ! processor.getProgression().lineNotes.empty()
                           ? Chords::lineNames[(size_t) processor.getProgression().line] : "Line";
    g.drawFittedText (line ? juce::String ("Drag ") + juce::String (kind).toLowerCase() + " into FL" : juce::String ("Drag chords into FL Studio"),
                      r.withTrimmedLeft (40.0f).withTrimmedRight (8.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
}

void ChordsPage::DragHandle::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! isEnabled() || e.getDistanceFromDragStart() < 4)
        return;
    const auto file = writeDragFile (processor, line);
    if (file == juce::File())
        return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this, [this] { dragging = false; });
}
