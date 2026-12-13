#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DieButton.h"
#include "Favorites.h"
#include "Icons.h"
#include "Settings.h"
#include "Theme.h"
#include "../PluginProcessor.h"
#include "../Surprise.h"

// The die, big, at the top of the Play page: LAPiZ's main idea is that every roll makes a brand-new sound.
//   [<]  [ (die) Roll a new sound ]  [>]   [ Anything v ]  [star]
// The arrows go back and forward through your rolls, the menu picks what kind of sound to roll, and the
// star keeps the roll among your favorites in one click (saving it into your presets first).
class RollBar : public juce::Component, private juce::ChangeListener
{
public:
    explicit RollBar (LapizAudioProcessor& p) : processor (p)
    {
        for (juce::Component* c : { (juce::Component*) &back, (juce::Component*) &roll, (juce::Component*) &forward,
                                    (juce::Component*) &kind, (juce::Component*) &keep })
            addAndMakeVisible (c);

        roll.onClick    = [this] { processor.loadSurprise ((Surprise::Kind) Settings::loadRollKind()); };
        back.onClick    = [this] { processor.backToRoll(); };
        forward.onClick = [this] { processor.forwardToRoll(); };
        kind.onClick    = [this] { showKinds(); };
        keep.onClick    = [this]
        {
            if (Favorites::toggle (processor))
            {
                refresh();
                if (onFavoritesChanged)
                    onFavoritesChanged();
            }
        };

        processor.addChangeListener (this);
        refresh();
    }

    ~RollBar() override { processor.removeChangeListener (this); }

    std::function<void()> onFavoritesChanged; // so the other stars can follow
    void refresh()
    {
        back.setEnabled (processor.canGoBackToRoll());
        forward.setEnabled (processor.canGoForwardToRoll());
        keep.setEnabled (Favorites::canStar (processor));
        keep.setToggleState (Favorites::isStarred (processor), juce::dontSendNotification);
        kind.setButtonText (Surprise::kindNames[(size_t) Settings::loadRollKind()]);
    }

    // The parts, for hover help and the tests.
    juce::Button& getRollButton()    { return roll; }
    juce::Button& getBackButton()    { return back; }
    juce::Button& getForwardButton() { return forward; }
    juce::Button& getKindButton()    { return kind; }
    juce::Button& getKeepButton()    { return keep; }

    // How wide the whole row is, and where the middle of the Roll button is, so the page can center it.
    static constexpr int rowWidth = 34 + 6 + 210 + 6 + 34 + 14 + 112 + 6 + 34;
    static constexpr int rollCentre = 34 + 6 + 105;

    void resized() override
    {
        auto area = getLocalBounds();
        back.setBounds (area.removeFromLeft (34));
        area.removeFromLeft (6);
        roll.setBounds (area.removeFromLeft (210));
        area.removeFromLeft (6);
        forward.setBounds (area.removeFromLeft (34));
        area.removeFromLeft (14);
        kind.setBounds (area.removeFromLeft (112));
        area.removeFromLeft (6);
        keep.setBounds (area.removeFromLeft (34));
    }

private:
    void showKinds()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("Roll");
        const int now = Settings::loadRollKind();
        for (int i = 0; i < (int) Surprise::kindNames.size(); ++i)
            menu.addItem (i + 1, Surprise::kindNames[(size_t) i], true, i == now);

        juce::Component::SafePointer<RollBar> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&kind),
                            [safeThis] (int result)
                            {
                                if (safeThis == nullptr || result <= 0)
                                    return;
                                Settings::saveRollKind (result - 1);
                                safeThis->refresh();
                            });
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

    LapizAudioProcessor& processor;
    IconButton back { "Back to the last roll", IconButton::Icon::previous }, forward { "Forward to the next roll", IconButton::Icon::next };
    DieButton roll { "Roll a new sound" };
    MenuButton kind { "Roll type" };
    IconButton keep { "Keep as a favorite", IconButton::Icon::star };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RollBar)
};
