#pragma once

#include <map>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Updater.h"
#include "UI/AdvancedPage.h"
#include "UI/LayersPage.h"
#include "UI/ChordsPage.h"
#include "UI/EffectsPage.h"
#include "UI/LapizLookAndFeel.h"
#include "UI/Motion.h"
#include "UI/PianoKeyboard.h"
#include "UI/PlayPage.h"
#include "UI/PresetBar.h"
#include "UI/PresetLibrary.h"
#include "UI/SimplePage.h"
#include "UI/WheelControl.h"
#include "UI/WavesPage.h"

// A ring around whatever has keyboard focus, so people using Tab can see where they are.
// It only shows when focus moved by keyboard, not when something was clicked.
class FocusRing : public juce::Component, private juce::FocusChangeListener
{
public:
    FocusRing()
    {
        setInterceptsMouseClicks (false, false);
        setAlwaysOnTop (true);
        juce::Desktop::getInstance().addFocusChangeListener (this);
    }

    ~FocusRing() override { juce::Desktop::getInstance().removeFocusChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::get().ink);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 7.0f, 2.0f);
    }

private:
    void globalFocusChanged (juce::Component* focused) override
    {
        auto* parent = getParentComponent();
        const auto now = juce::Time::getCurrentTime();
        const auto lastClick = juce::Desktop::getInstance().getMainMouseSource().getLastMouseDownTime();
        const bool byMouse = (now - lastClick).inMilliseconds() < 400;

        if (focused == nullptr || parent == nullptr || byMouse || ! parent->isParentOf (focused) || ! focused->isShowing())
        {
            setVisible (false);
            return;
        }
        setBounds (parent->getLocalArea (focused, focused->getLocalBounds()).expanded (3));
        setVisible (true);
        toFront (false);
    }
};

// Everything in the plugin window. The header has the preset bar, the Play / Chords / Advanced switch and the settings button.
//   Play: the preset library on the left and the Play page (the waves, Attack, Release and the quick cards).
//   Chords: the chord progression generator.
//   Advanced: the full synth, on five tabs (Main, Waves, Layers, Movement, Effects) in a row under the header.
// A piano keyboard and a help bar run along the bottom of both. It's always laid out at its design size
// (1000 x 684); the editor below scales it to whatever size the window is.
class LapizView : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int designWidth = 1000, designHeight = 684;

    explicit LapizView (LapizAudioProcessor&);
    ~LapizView() override;

    // Called with a window scale (1.0 = 100 %) when one is chosen from the settings menu.
    std::function<void (float)> onScaleChosen;
    float currentScale = 1.0f;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    void registerHelp (juce::Component& component, const juce::String& text);
    enum class Page { simple, waves, layers, advanced, effects };
    void showPage (Page page);
    enum class View { play, chords, advanced };
    void showView (View view); // Play (library), Chords, or Advanced (the tabs)
    void applyView (View view);
    void applyPage (Page page);
    juce::Rectangle<int> footerArea() const;
    void setHelpText (const juce::String& text);
    void showSettingsMenu();
    void setLook (Theme::Look look);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    juce::String updateText() const; // shown in the footer instead of the version while there's news

    static constexpr int headerHeight = 52;
    static constexpr int tabsHeight = 40;      // Edit's row of tabs
    static constexpr int libraryWidth = 226;
    static constexpr int footerHeight = 34;
    static constexpr int keyboardHeight = 64;

    LapizAudioProcessor& processor;

    // Declared first so they outlive every component that uses them.
    juce::SharedResourcePointer<Theme::Fonts> fonts;
    LapizLookAndFeel lookAndFeel;
    juce::SharedResourcePointer<Updater> updater;

    // These must come before the pages: they register their help texts while being built.
    std::map<juce::Component*, juce::String> helpTexts;
    juce::Component* helpOwner = nullptr;
    juce::String helpText;

    // Animations (UI/Motion.h). The highlights are made before the buttons so they sit behind them.
    Motion::Highlight viewHighlight, tabHighlight;
    Motion::Transition transition;
    Motion::SliderGlide sliderGlide;
    Motion::Presses presses;
    Motion::TextSwap helpSwap { [this] { repaint (footerArea()); } };
    Motion::TextSwap newsSwap { [this] { repaint (footerArea()); } };
    bool ready = false; // switches animate only once the window is built
    juce::Rectangle<int> contentBounds, pageBounds;

    juce::TextButton simpleTab { "Main" }, wavesTab { "Waves" }, layersTab { "Layers" }, advancedTab { "Movement" }, effectsTab { "Effects" };
    juce::TextButton playButton { "Play" }, chordsButton { "Chords" }, editButton { "Advanced" };
    View view = View::play;
    PresetBar presetBar;
    SettingsButton settingsButton;
    SimplePage simplePage;
    WavesPage wavesPage;
    LayersPage layersPage;
    AdvancedPage advancedPage;
    EffectsPage effectsPage;
    PresetLibrary library;
    PlayPage playPage;
    ChordsPage chordsPage;
    WheelControl bendWheel, modWheel;
    PianoKeyboard keyboard;
    FocusRing focusRing;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LapizView)
};

// The plugin window. You can resize it by dragging the bottom-right corner (or with the host's own
// window controls), from 75 % to 200 %, or pick a size in the settings menu. It keeps its shape,
// and the size is remembered for every LAPiZ you open.
class LapizAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    static constexpr float minScale = 0.75f, maxScale = 2.0f;

    explicit LapizAudioProcessorEditor (LapizAudioProcessor&);
    ~LapizAudioProcessorEditor() override;

    void resized() override;
    void setScale (float scale);
    float getScale() const;

private:
    LapizView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LapizAudioProcessorEditor)
};
