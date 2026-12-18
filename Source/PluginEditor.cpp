#include "PluginEditor.h"
#include "UI/Settings.h"
#include "UpdateLogic.h"
#include "Version.h"

namespace
{
    const juce::String defaultHelp = "Hover over any knob or button to see what it does.";
}

LapizView::LapizView (LapizAudioProcessor& p)
    : processor (p),
      helpText (defaultHelp),
      presetBar (p),
      simplePage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      wavesPage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      layersPage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      advancedPage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      effectsPage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      library (p),
      playPage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      chordsPage (p, [this] (juce::Component& c, const juce::String& text) { registerHelp (c, text); }),
      bendWheel (p.getWheels().bend, true, "Pitch bend wheel", "Bends the notes up and down. Springs back to the middle when you let go."),
      modWheel (p.getWheels().modWheel, false, "Mod wheel", "Adds vibrato, opens the filter or moves the wave, as chosen in the settings menu."),
      keyboard (p.getKeyboardState())
{
    Theme::currentLook() = Settings::loadLook();
    lookAndFeel.refreshColours();
    setLookAndFeel (&lookAndFeel);
    Motion::setOn (Settings::loadAnimations (Motion::systemAllowsAnimation()));

    for (auto* highlight : { &viewHighlight, &tabHighlight })
    {
        highlight->colour = [] { return Theme::get().ink; };
        highlight->squirclePath = [] (juce::Rectangle<float> r, float radius) { return Theme::squircle (r, radius); };
        addAndMakeVisible (highlight);
    }
    viewHighlight.setButtons ({ &playButton, &chordsButton, &editButton });
    tabHighlight.setButtons ({ &simpleTab, &wavesTab, &layersTab, &advancedTab, &effectsTab });

    for (auto* tab : { &simpleTab, &wavesTab, &layersTab, &advancedTab, &effectsTab })
    {
        tab->setClickingTogglesState (true);
        tab->setRadioGroupId (1001);
        addAndMakeVisible (tab);
    }
    // Play / Chords / Advanced
    for (auto* b : { &playButton, &chordsButton, &editButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1002);
        addAndMakeVisible (b);
    }
    playButton.onClick = [this] { showView (View::play); };
    chordsButton.onClick = [this] { showView (View::chords); };
    editButton.onClick = [this] { showView (View::advanced); };
    registerHelp (playButton, "Play: pick a sound from the library and shape it with the main controls.");
    registerHelp (chordsButton, "Chords: roll chord progressions in any key and mood, hear them on LAPiZ, and drag them into FL Studio as MIDI.");
    registerHelp (editButton, "Advanced: the full synth, every control on five tabs (Main, Waves, Layers, Movement, Effects).");

    simpleTab.onClick   = [this] { showPage (Page::simple); };
    wavesTab.onClick    = [this] { showPage (Page::waves); };
    layersTab.onClick   = [this] { showPage (Page::layers); };
    advancedTab.onClick = [this] { showPage (Page::advanced); };
    effectsTab.onClick  = [this] { showPage (Page::effects); };

    addAndMakeVisible (presetBar);
    registerHelp (presetBar.getNameButton(), "Preset: a whole sound, ready to play. Click for the full list of built-in sounds and the ones you saved.");
    registerHelp (presetBar.getPreviousButton(), "Previous preset.");
    registerHelp (presetBar.getNextButton(), "Next preset.");
    registerHelp (presetBar.getSaveButton(), "Save: keeps the current sound as a preset in Documents\\LAPiZ\\Presets, so you can load it in any project.");
    registerHelp (presetBar.getFavoriteButton(), "Favorite: star the current sound to put it at the top of the preset list. "
                                                 "Click again to take it off. Starring a roll of the die saves it into your presets first.");
    registerHelp (presetBar.getSurpriseButton(), "Roll a new sound: the die makes a brand-new sound at random, always a musical one. "
                                                 "Keep rolling until you hear one you like, then star it to keep it.");

    settingsButton.onClick = [this] { showSettingsMenu(); };
    addAndMakeVisible (settingsButton);
    registerHelp (settingsButton, "Settings: switch between the Dark and Daylight look, pick a window size, turn animations on or off, and choose whether LAPiZ updates itself. "
                                  "Your choices are remembered for every LAPiZ you open.");

    addChildComponent (simplePage);
    addChildComponent (wavesPage);
    addChildComponent (layersPage);
    addChildComponent (advancedPage);
    addChildComponent (effectsPage);
    addChildComponent (library);
    addChildComponent (playPage);
    addChildComponent (chordsPage);
    registerHelp (library.getSearch(), "Search: type part of a sound's name to find it.");
    for (int i = 0; i < PresetLibrary::numCategories; ++i)
        registerHelp (library.getCategoryButton (i), i == PresetLibrary::favorites ? "Favorites: the sounds you starred."
                                                     : i == PresetLibrary::recent ? "Recent: the sounds you loaded last, newest first."
                                                     : i == PresetLibrary::mine ? "Mine: the presets you saved (Documents\\LAPiZ\\Presets)."
                                                     : "Show only this kind of sound. All shows every one.");
    registerHelp (library.getList(), "Click a sound to load it and hear it: it plays the low root note of your key. Click its star to add it to your favorites, or take it off.");
    library.onFavoritesChanged = [this] { presetBar.refreshStar(); playPage.getRollBar().refresh(); };
    presetBar.onFavoritesChanged = [this] { library.refreshFavorites(); playPage.getRollBar().refresh(); };
    playPage.getRollBar().onFavoritesChanged = [this] { library.refreshFavorites(); presetBar.refreshStar(); };

    addAndMakeVisible (bendWheel);
    addAndMakeVisible (modWheel);
    addAndMakeVisible (keyboard);
    addChildComponent (focusRing);
    transition.background = [] { return Theme::get().ground; };
    addChildComponent (transition);
    registerHelp (bendWheel, "Pitch wheel: drag up or down to bend the notes, like the wheel on a MIDI keyboard. It springs back to the middle "
                             "when you let go. How far it bends is in the settings menu. Double-click to reset.");
    registerHelp (modWheel, "Mod wheel: drag up to add vibrato, open the filter or move the wave. Pick which in the settings menu. "
                            "It stays where you leave it. Double-click to reset.");
    registerHelp (keyboard, "Piano: click a key to play a note, or drag across the keys. Click higher up a key to play it louder. "
                            "Notes from FL Studio light up here too. Middle C is C5, as in FL Studio.");

    const auto lastPage = Settings::loadPage();
    showPage (lastPage == "waves" ? Page::waves : lastPage == "layers" ? Page::layers : lastPage == "advanced" ? Page::advanced
            : lastPage == "effects" ? Page::effects : Page::simple);
    const auto lastView = Settings::loadView();
    showView (lastView == "chords" ? View::chords : lastView == "edit" ? View::advanced : View::play);

    setSize (designWidth, designHeight);

    // Every knob and slider glides to new values; every button and knob answers a press.
    sliderGlide.attachTo (*this);
    addMouseListener (&presses, true);
    helpSwap.setText (helpText);
    newsSwap.setText (versionTag);
    ready = true;

    updater->addChangeListener (this);
    updater->checkAutomatically();
}

LapizView::~LapizView()
{
    updater->removeChangeListener (this);
    removeMouseListener (&presses);
    setLookAndFeel (nullptr);
}

void LapizView::showSettingsMenu()
{
    const bool dark = Theme::currentLook() == Theme::Look::dark;
    const bool updates = Updater::isSupported();
    const auto status = updater->getStatus();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Look");
    menu.addItem (1, "Dark", true, dark);
    menu.addItem (2, "Daylight", true, ! dark);

    // Window size. You can also drag the bottom-right corner.
    static constexpr int sizes[] = { 75, 100, 125, 150, 200 };
    menu.addSectionHeader ("Size");
    for (int i = 0; i < (int) std::size (sizes); ++i)
        menu.addItem (10 + i, juce::String (sizes[i]) + " %", true,
                      std::abs (currentScale * 100.0f - (float) sizes[i]) < 1.0f);

    // The pitch wheel and the mod wheel (on the piano, and on a MIDI keyboard).
    auto& wheels = processor.getWheels();
    juce::PopupMenu bendMenu, modMenu;
    for (int i = 0; i < (int) Wheels::bendRanges.size(); ++i)
    {
        const int semitones = Wheels::bendRanges[(size_t) i];
        bendMenu.addItem (20 + i, juce::String (semitones) + (semitones == 1 ? " semitone" : " semitones") + (semitones == 12 ? " (an octave)" : ""),
                          true, semitones == juce::roundToInt (wheels.bendRange.load()));
    }
    for (int i = 0; i < (int) Wheels::modTargetNames.size(); ++i)
        modMenu.addItem (30 + i, Wheels::modTargetNames[(size_t) i], true, i == (int) wheels.modTarget.load());
    menu.addSectionHeader ("Wheels");
    menu.addSubMenu ("Pitch wheel bends", bendMenu);
    menu.addSubMenu ("Mod wheel moves", modMenu);

    menu.addSectionHeader ("Motion");
    menu.addItem (6, "Animations", true, Motion::isOn());

    menu.addSectionHeader (updates ? "Updates" : "Updates (off in this build)");
    menu.addItem (3, "Update automatically", updates, updates && Settings::loadAutoUpdate());
    menu.addItem (4, status.state == Updater::State::checking ? "Checking for updates..." : "Check for updates now",
                  updates && status.state != Updater::State::checking);
    if (status.state == Updater::State::manual)
        menu.addItem (5, "Download LAPiZ " + status.version + " from GitHub");

    juce::Component::SafePointer<LapizView> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&settingsButton),
                        [safeThis] (int result)
                        {
                            if (safeThis == nullptr || result == 0)
                                return;

                            if (result == 1 || result == 2)
                                safeThis->setLook (result == 2 ? Theme::Look::daylight : Theme::Look::dark);
                            else if (result == 6)
                            {
                                Motion::setOn (! Motion::isOn());
                                Settings::saveAnimations (Motion::isOn());
                            }
                            else if (result == 3)
                                Settings::saveAutoUpdate (! Settings::loadAutoUpdate());
                            else if (result == 4)
                                safeThis->updater->checkNow();
                            else if (result == 5)
                                juce::URL (UpdateLogic::releasesPage).launchInDefaultBrowser();
                            else if (result >= 20 && result < 20 + (int) Wheels::bendRanges.size())
                            {
                                const int semitones = Wheels::bendRanges[(size_t) (result - 20)];
                                safeThis->processor.getWheels().bendRange.store ((float) semitones);
                                Settings::saveBendRange (semitones);
                            }
                            else if (result >= 30 && result < 30 + (int) Wheels::modTargetNames.size())
                            {
                                safeThis->processor.getWheels().modTarget.store ((float) (result - 30));
                                Settings::saveModTarget (result - 30);
                            }
                            else if (result >= 10 && result < 10 + (int) std::size (sizes) && safeThis->onScaleChosen)
                                safeThis->onScaleChosen ((float) sizes[result - 10] / 100.0f);
                        });
}

void LapizView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const auto news = updateText();
    newsSwap.setText (news.isNotEmpty() ? news : juce::String (versionTag));
    repaint (footerArea());
}

juce::Rectangle<int> LapizView::footerArea() const
{
    return { 0, getHeight() - footerHeight, getWidth(), footerHeight };
}

juce::String LapizView::updateText() const
{
    const auto s = updater->getStatus();
    switch (s.state)
    {
        case Updater::State::installed:
            return "Updated to v" + s.version + (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone
                                                     ? ". Restart LAPiZ to use it." : ". Restart FL Studio to use it.");
        case Updater::State::manual:    return "LAPiZ v" + s.version + " is out: get it from the settings menu.";
        case Updater::State::checking:  return s.userAsked ? "Checking for updates..." : juce::String();
        case Updater::State::upToDate:  return s.userAsked ? "LAPiZ " + juce::String (versionTag) + " is up to date." : juce::String();
        case Updater::State::failed:    return s.userAsked ? "Update failed: " + s.message + "." : juce::String();
        case Updater::State::idle:
        default:                        return {};
    }
}

void LapizView::setLook (Theme::Look look)
{
    Theme::currentLook() = look;
    Settings::saveLook (look);
    lookAndFeel.refreshColours();
    library.refreshLook();
    repaint();
}

void LapizView::registerHelp (juce::Component& component, const juce::String& text)
{
    helpTexts[&component] = text;
    component.addMouseListener (this, false);

    // The same words for screen readers, on the control itself (a knob's slider, not its labels).
    component.setHelpText (text);
    if (auto* knob = dynamic_cast<LabeledKnob*> (&component))
        knob->getSlider().setHelpText (text);
}

void LapizView::showView (View newView)
{
    if (ready && newView != view)
        transition.run (*this, contentBounds, (int) newView > (int) view ? 1 : -1, [this, newView] { applyView (newView); });
    else
        applyView (newView);
    viewHighlight.moveTo (newView == View::play ? &playButton : newView == View::chords ? &chordsButton : &editButton, ready);
    tabHighlight.setVisible (newView == View::advanced);
}

void LapizView::applyView (View newView)
{
    view = newView;
    const bool play = view == View::play, edit = view == View::advanced;
    playButton.setToggleState (play, juce::dontSendNotification);
    chordsButton.setToggleState (view == View::chords, juce::dontSendNotification);
    editButton.setToggleState (edit, juce::dontSendNotification);
    library.setVisible (play);
    playPage.setVisible (play);
    chordsPage.setVisible (view == View::chords);
    for (auto* tab : { &simpleTab, &wavesTab, &layersTab, &advancedTab, &effectsTab })
        tab->setVisible (edit);

    const bool simple = simpleTab.getToggleState(), waves = wavesTab.getToggleState(), advanced = advancedTab.getToggleState(),
               layers = layersTab.getToggleState();
    simplePage.setVisible (edit && simple);
    wavesPage.setVisible (edit && waves);
    layersPage.setVisible (edit && layers);
    advancedPage.setVisible (edit && advanced);
    effectsPage.setVisible (edit && ! simple && ! waves && ! advanced && ! layers);
    Settings::saveView (play ? "play" : edit ? "edit" : "chords");
}

void LapizView::showPage (Page page)
{
    const Page current = wavesPage.isVisible() ? Page::waves : layersPage.isVisible() ? Page::layers
                       : advancedPage.isVisible() ? Page::advanced
                       : effectsPage.isVisible() ? Page::effects : Page::simple;
    if (ready && view == View::advanced && page != current)
        transition.run (*this, pageBounds, (int) page > (int) current ? 1 : -1, [this, page] { applyPage (page); });
    else
        applyPage (page);
    tabHighlight.moveTo (page == Page::simple ? &simpleTab : page == Page::waves ? &wavesTab
                       : page == Page::layers ? &layersTab : page == Page::advanced ? &advancedTab : &effectsTab, ready);
}

void LapizView::applyPage (Page page)
{
    const bool edit = view == View::advanced;
    simplePage.setVisible (edit && page == Page::simple);
    wavesPage.setVisible (edit && page == Page::waves);
    layersPage.setVisible (edit && page == Page::layers);
    advancedPage.setVisible (edit && page == Page::advanced);
    effectsPage.setVisible (edit && page == Page::effects);

    simpleTab.setToggleState (page == Page::simple, juce::dontSendNotification);
    wavesTab.setToggleState (page == Page::waves, juce::dontSendNotification);
    layersTab.setToggleState (page == Page::layers, juce::dontSendNotification);
    advancedTab.setToggleState (page == Page::advanced, juce::dontSendNotification);
    effectsTab.setToggleState (page == Page::effects, juce::dontSendNotification);

    Settings::savePage (page == Page::waves ? "waves" : page == Page::layers ? "layers" : page == Page::advanced ? "advanced"
                      : page == Page::effects ? "effects" : "simple");
}

void LapizView::setHelpText (const juce::String& text)
{
    if (helpText != text)
    {
        helpText = text;
        helpSwap.setText (text);
    }
}

void LapizView::mouseEnter (const juce::MouseEvent& e)
{
    auto found = helpTexts.find (e.eventComponent);
    if (found != helpTexts.end())
    {
        helpOwner = found->first;
        setHelpText (found->second);
    }
}

void LapizView::mouseExit (const juce::MouseEvent& e)
{
    // Only clear the text if it belongs to the control the mouse just left.
    if (e.eventComponent == helpOwner)
    {
        helpOwner = nullptr;
        setHelpText (defaultHelp);
    }
}

void LapizView::paint (juce::Graphics& g)
{
    const auto& p = Theme::get();
    g.fillAll (p.ground);

    // Header
    auto header = getLocalBounds().removeFromTop (headerHeight).reduced (20, 0);
    g.setColour (p.ink);
    g.setFont (Theme::bold (26.0f));
    g.drawText (processor.getName(), header.removeFromLeft (110), juce::Justification::centredLeft);

    // Footer: help text on the left, version on the right
    auto footer = getLocalBounds().removeFromBottom (footerHeight).reduced (20, 0);

    // News about updates replaces the version number while there is some. Both change with a blur.
    const bool news = newsSwap.getText() != versionTag;
    newsSwap.paint (g, footer.withLeft (footer.getRight() - 330).toFloat(), [] (juce::Graphics& gg, const juce::String& text, juce::Rectangle<float> r)
    {
        const auto& pp = Theme::get();
        if (text == versionTag)
        {
            gg.setColour (pp.soft);
            gg.setFont (Theme::regular (12.0f));
            gg.drawText (text, r, juce::Justification::centredRight);
        }
        else
        {
            gg.setColour (pp.sound);
            gg.setFont (Theme::bold (12.5f));
            gg.drawFittedText (text, r.toNearestInt(), juce::Justification::centredRight, 2);
        }
    });
    footer.removeFromRight (news ? 346 : 90);

    helpSwap.paint (g, footer.toFloat(), [] (juce::Graphics& gg, const juce::String& text, juce::Rectangle<float> r)
    {
        gg.setColour (Theme::get().ink);
        gg.setFont (Theme::regular (13.5f));
        gg.drawFittedText (text, r.toNearestInt(), juce::Justification::centredLeft, 2);
    });
}

void LapizView::resized()
{
    auto area = getLocalBounds();

    // Header: the LAPiZ name, the preset bar (lined up with the Play page), Play / Advanced and the settings button.
    auto header = area.removeFromTop (headerHeight).reduced (20, 11);
    settingsButton.setBounds (header.removeFromRight (36));
    header.removeFromRight (12);
    editButton.setBounds (header.removeFromRight (90));
    chordsButton.setBounds (header.removeFromRight (78));
    playButton.setBounds (header.removeFromRight (66));
    presetBar.setBounds (header.withX (12 + libraryWidth + 10).withWidth (396));

    area.removeFromBottom (footerHeight);
    contentBounds = area.withTrimmedBottom (keyboardHeight);
    auto keyboardRow = area.removeFromBottom (keyboardHeight).reduced (20, 0).withTrimmedBottom (4);
    bendWheel.setBounds (keyboardRow.removeFromLeft (26));
    keyboardRow.removeFromLeft (6);
    modWheel.setBounds (keyboardRow.removeFromLeft (26));
    keyboardRow.removeFromLeft (10);
    keyboard.setBounds (keyboardRow);

    // Play: the library on the left, the Play page beside it.
    auto play = area.withTrimmedBottom (8).reduced (12, 0);
    library.setBounds (play.removeFromLeft (libraryWidth));
    play.removeFromLeft (10);
    playPage.setBounds (play);

    // Advanced: a row of tabs, then the page.
    auto edit = area;
    auto tabs = edit.removeFromTop (tabsHeight).reduced (20, 4).withTrimmedBottom (2);
    for (auto* tab : { &simpleTab, &wavesTab, &layersTab, &advancedTab, &effectsTab })
    {
        tab->setBounds (tabs.removeFromLeft (86));
        tabs.removeFromLeft (6);
    }
    chordsPage.setBounds (area.withTrimmedBottom (8));
    pageBounds = edit;
    simplePage.setBounds (edit);
    wavesPage.setBounds (edit);
    layersPage.setBounds (edit);
    advancedPage.setBounds (edit);
    effectsPage.setBounds (edit);

    viewHighlight.setBounds (playButton.getBounds().getUnion (editButton.getBounds()));
    tabHighlight.setBounds (simpleTab.getBounds().getUnion (effectsTab.getBounds()));
    viewHighlight.refresh();
    tabHighlight.refresh();
}

//==============================================================================
LapizAudioProcessorEditor::LapizAudioProcessorEditor (LapizAudioProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    addAndMakeVisible (view);
    view.onScaleChosen = [this] (float scale) { setScale (scale); };

    setResizable (true, true);
    setResizeLimits (juce::roundToInt (LapizView::designWidth * minScale), juce::roundToInt (LapizView::designHeight * minScale),
                     juce::roundToInt (LapizView::designWidth * maxScale), juce::roundToInt (LapizView::designHeight * maxScale));
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) LapizView::designWidth / (double) LapizView::designHeight);

    setScale (Settings::loadWindowScale());
}

LapizAudioProcessorEditor::~LapizAudioProcessorEditor()
{
    Settings::saveWindowScale (getScale());
}

float LapizAudioProcessorEditor::getScale() const
{
    return (float) getWidth() / (float) LapizView::designWidth;
}

void LapizAudioProcessorEditor::setScale (float scale)
{
    scale = juce::jlimit (minScale, maxScale, scale);
    setSize (juce::roundToInt (LapizView::designWidth * scale), juce::roundToInt (LapizView::designHeight * scale));
}

void LapizAudioProcessorEditor::resized()
{
    const auto scale = getScale();
    view.setBounds (0, 0, LapizView::designWidth, LapizView::designHeight);
    view.setTransform (juce::AffineTransform::scale (scale));
    view.currentScale = scale;
}
