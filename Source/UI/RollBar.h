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
//   [<]  [ (die) Roll a new sound ]  [>]   [ Anything v ]  [lock]  [star]
// The arrows go back and forward through your rolls, the menu picks what kind of sound to roll, the padlock
// picks parts of the sound to keep while the rest is rolled, and the star keeps the roll among your favorites in
// one click (saving it into your presets first).
class RollBar : public juce::Component, private juce::ChangeListener
{
public:
    explicit RollBar (LapizAudioProcessor& p) : processor (p)
    {
        for (juce::Component* c : { (juce::Component*) &back, (juce::Component*) &roll, (juce::Component*) &forward,
                                    (juce::Component*) &kind, (juce::Component*) &locks, (juce::Component*) &keep })
            addAndMakeVisible (c);
        processor.setRollLocks (Settings::loadRollLocks());
        locks.onClick = [this] { showLocks(); };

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
        const bool anyLocked = processor.getRollLocks() != 0;
        locks.setToggleState (anyLocked, juce::dontSendNotification);
        locks.setAccent (anyLocked);
    }

    // "Wave and filter": the parts the die keeps, for the line under it (empty when nothing is locked).
    static juce::String lockedParts (int lockBits)
    {
        juce::StringArray names;
        for (int i = 0; i < Surprise::numLocks; ++i)
            if ((lockBits & (1 << i)) != 0)
                names.add (juce::String (Surprise::lockNames[(size_t) i]).toLowerCase());
        if (names.size() > 1)
        {
            const auto last = names[names.size() - 1];
            names.remove (names.size() - 1);
            return names.joinIntoString (", ") + " and " + last;
        }
        return names.joinIntoString ("");
    }

    // The parts, for hover help and the tests.
    juce::Button& getRollButton()    { return roll; }
    juce::Button& getBackButton()    { return back; }
    juce::Button& getForwardButton() { return forward; }
    juce::Button& getKindButton()    { return kind; }
    juce::Button& getKeepButton()    { return keep; }
    juce::Button& getLockButton()    { return locks; }

    // How wide the whole row is, and where the middle of the Roll button is, so the page can center it.
    static constexpr int rowWidth = 34 + 6 + 210 + 6 + 34 + 14 + 112 + 6 + 34 + 6 + 34;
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
        locks.setBounds (area.removeFromLeft (34));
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

    // The parts to keep, ticked; the menu opens again after each pick so you can tick several, until you click away.
    void showLocks()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("Keep when rolling");
        const int now = processor.getRollLocks();
        static const char* const what[Surprise::numLocks] { "Wave (the wavetable and its shape)", "Envelope (attack and release)",
                                                            "Filter", "Movement (and glide)", "Thickness (copies, sub and analog)",
                                                            "Effects" };
        for (int i = 0; i < Surprise::numLocks; ++i)
            menu.addItem (i + 1, what[i], true, (now & (1 << i)) != 0);
        menu.addSeparator();
        menu.addItem (100, "Roll everything (unlock all)", now != 0);

        juce::Component::SafePointer<RollBar> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&locks),
                            [safeThis] (int result)
                            {
                                if (safeThis == nullptr || result <= 0)
                                    return;
                                auto& p = safeThis->processor;
                                const int next = result == 100 ? 0 : p.getRollLocks() ^ (1 << (result - 1));
                                p.setRollLocks (next);
                                Settings::saveRollLocks (next);
                                safeThis->refresh();
                                if (result != 100)
                                    safeThis->showLocks();
                            });
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

    LapizAudioProcessor& processor;
    IconButton back { "Back to the last roll", IconButton::Icon::previous }, forward { "Forward to the next roll", IconButton::Icon::next };
    DieButton roll { "Roll a new sound" };
    MenuButton kind { "Roll type" };
    IconButton locks { "Keep parts when rolling", IconButton::Icon::lock };
    IconButton keep { "Keep as a favorite", IconButton::Icon::star };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RollBar)
};
