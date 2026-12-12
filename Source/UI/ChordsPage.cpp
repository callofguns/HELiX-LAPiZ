#include "ChordsPage.h"
#include "Settings.h"

namespace
{
    constexpr int pad = 20;
    constexpr int cardHeight = 124, cardGap = 10;
    constexpr float cardRadius = 12.0f;

    // The roll row: [<] [Roll] [>]  [Key] [Mood] [Length]
    constexpr int arrow = 34, rollWidth = 230, menuWidth = 124, lengthWidth = 112, gap = 6, groupGap = 16;
    constexpr int rowWidth = arrow + gap + rollWidth + gap + arrow + groupGap + menuWidth + gap + menuWidth + gap + lengthWidth;

    juce::String keyChoiceName (int key)  { return key == Chords::anyKey ? juce::String ("Any key") : juce::String ("Key of ") + Chords::keyNames[(size_t) key]; }
    juce::String lengthName (int length)  { return juce::String (length) + " chords"; }
}

//==============================================================================
ChordsPage::ChordsPage (LapizAudioProcessor& p, HelpRegistrar registerHelp)
    : processor (p), drag (p)
{
    mood = Settings::loadChordMood();
    key = Settings::loadChordKey();
    length = Settings::loadChordLength();

    for (juce::Component* c : { (juce::Component*) &back, (juce::Component*) &roll, (juce::Component*) &forward,
                                (juce::Component*) &keyMenu, (juce::Component*) &moodMenu, (juce::Component*) &lengthMenu,
                                (juce::Component*) &play, (juce::Component*) &drag, (juce::Component*) &save })
        addAndMakeVisible (c);

    roll.onClick = [this] { processor.rollProgression ((Chords::Mood) mood, key, length); };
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
    registerHelp (play, "Play: hear the progression on LAPiZ's current sound, a bar per chord at your song's tempo. Click again to stop. "
                        "Change the sound while it plays to hear the chords on another one.");
    registerHelp (drag, "Drag MIDI: drag this into FL Studio's playlist or piano roll to drop in the chords as notes you can edit. "
                        "They work on any instrument, not just LAPiZ.");
    registerHelp (save, "Save MIDI: saves the progression as a MIDI file in Documents\\LAPiZ\\Chords.");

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

juce::File ChordsPage::writeDragFile (LapizAudioProcessor& p)
{
    if (! p.hasProgression())
        return {};
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LAPiZ Chords")
                          .getChildFile (Chords::fileName (p.getProgression()));
    return Chords::writeMidi (p.getProgression(), p.getSongTempo(), file) ? file : juce::File();
}

void ChordsPage::saveMidi()
{
    if (! processor.hasProgression())
        return;
    const auto file = chordsFolder().getChildFile (Chords::fileName (processor.getProgression())).getNonexistentSibling (false);
    status = Chords::writeMidi (processor.getProgression(), processor.getSongTempo(), file)
                 ? "Saved to Documents\\LAPiZ\\Chords\\" + file.getFileName()
                 : juce::String ("Couldn't save the MIDI file.");
    repaint (statusArea);
}

void ChordsPage::refresh()
{
    const bool has = processor.hasProgression();
    back.setEnabled (processor.canGoBackToProgression());
    forward.setEnabled (processor.canGoForwardToProgression());
    play.setEnabled (has);
    save.setEnabled (has);
    drag.setEnabled (has);
    keyMenu.setButtonText (keyChoiceName (key));
    moodMenu.setButtonText (Chords::moodNames[(size_t) mood]);
    lengthMenu.setButtonText (lengthName (length));
    status = {};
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
    else
    {
        target = &lengthMenu;
        menu.addSectionHeader ("Length");
        for (int l : Chords::lengths)
            menu.addItem (300 + l, lengthName (l), true, length == l);
    }

    juce::Component::SafePointer<ChordsPage> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [safeThis] (int result)
    {
        if (safeThis == nullptr || result <= 0)
            return;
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

    area.removeFromTop (6);
    titleArea = area.removeFromTop (24);
    area.removeFromTop (8);

    // Bottom row: Play, the drag handle, Save MIDI and where it saved.
    auto bottom = area.removeFromBottom (40);
    area.removeFromBottom (12);
    play.setBounds (bottom.removeFromLeft (110));
    bottom.removeFromLeft (10);
    drag.setBounds (bottom.removeFromLeft (250));
    bottom.removeFromLeft (10);
    save.setBounds (bottom.removeFromLeft (110));
    bottom.removeFromLeft (14);
    statusArea = bottom;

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

    // The title: key, mood and length, and which roll this is.
    g.setColour (p.soft);
    g.setFont (Theme::regular (13.5f));
    g.drawText (Chords::title (progression) + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  "))
                    + "Progression " + juce::String (processor.getProgressionNumber()) + " of " + juce::String (processor.getProgressionCount()),
                titleArea, juce::Justification::centred);

    // The chord cards.
    const bool wide = progression.chords.size() <= 4;
    for (size_t i = 0; i < cards.size() && i < progression.chords.size(); ++i)
    {
        const auto& chord = progression.chords[i];
        const auto card = cards[i];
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

    // The notes over time, like a piano roll: a column per chord, a bar per note. The bass gets its own lane at the
    // bottom, so the chords above have room to show how each note moves to the next.
    const auto roll = rollArea.toFloat();
    g.setColour (p.well);
    Theme::fillSquircle (g, roll, cardRadius);
    int lowest = 127, highest = 0;
    for (const auto& c : progression.chords)
        for (size_t n = 1; n < c.notes.size(); ++n)
        {
            lowest = juce::jmin (lowest, c.notes[n]);
            highest = juce::jmax (highest, c.notes[n]);
        }
    auto inner = roll.reduced (14.0f, 12.0f);
    auto bassLane = inner.removeFromBottom (inner.getHeight() * 0.2f);
    inner.removeFromBottom (8.0f);
    const float rowHeight = inner.getHeight() / (float) (highest - lowest + 1);
    const float bassRow = bassLane.getHeight() / 12.0f;
    const float column = inner.getWidth() / (float) progression.chords.size();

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
        const auto& c = progression.chords[i];
        for (size_t n = 0; n < c.notes.size(); ++n)
        {
            juce::Rectangle<float> bar;
            if (n == 0)
            {
                const float y = bassLane.getBottom() - (float) (c.notes[n] - 27) * bassRow;
                bar = juce::Rectangle<float> (x + 4.0f, 0.0f, column - 8.0f, juce::jmax (7.0f, bassRow - 1.0f)).withCentre ({ x + column * 0.5f, y + bassRow * 0.5f });
            }
            else
            {
                const float y = inner.getBottom() - (float) (c.notes[n] - lowest + 1) * rowHeight;
                bar = juce::Rectangle<float> (x + 4.0f, 0.0f, column - 8.0f, juce::jmax (7.0f, rowHeight - 1.0f)).withCentre ({ x + column * 0.5f, y + rowHeight * 0.5f });
            }
            g.setColour (n == 0 ? p.sound.darker (0.3f) : p.sound);
            g.fillRoundedRectangle (bar, 3.0f);
        }
    }

    // Where Save MIDI put the file.
    if (status.isNotEmpty())
    {
        g.setColour (p.soft);
        g.setFont (Theme::regular (12.5f));
        g.drawFittedText (status, statusArea, juce::Justification::centredLeft, 2);
    }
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
    g.drawText ("Drag MIDI into FL Studio", r.withTrimmedLeft (40.0f), juce::Justification::centredLeft);
}

void ChordsPage::DragHandle::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! isEnabled() || e.getDistanceFromDragStart() < 4)
        return;
    const auto file = writeDragFile (processor);
    if (file == juce::File())
        return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this, [this] { dragging = false; });
}
