#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DieButton.h"
#include "Favorites.h"
#include "Icons.h"
#include "Settings.h"
#include "ShareActions.h"
#include "Theme.h"
#include "../PluginProcessor.h"
#include "../Surprise.h"
#include "../Taste.h"

// The die, big, at the top of the Play page: LAPiZ's main idea is that every roll makes a brand-new sound.
//   [on/off Smart] [v]   [<]  [ (die) Roll a new sound ]  [>]   [ Anything v ]  [lock]  [star]  [mix]  [share]
// Smart makes rolls lean toward the sounds you starred, and the menu beside it picks how close. The arrows go back and forward through your rolls, the menu picks what kind of sound to roll, the padlock
// picks parts of the sound to keep while the rest is rolled, the star keeps the roll among your favorites in
// one click (saving it into your presets first), the rings mix this sound with another (or vary it), and Share
// copies the sound as a code or loads one.
class RollBar : public juce::Component, private juce::ChangeListener
{
public:
    explicit RollBar (LapizAudioProcessor& p) : processor (p)
    {
        for (juce::Component* c : { (juce::Component*) &smart, (juce::Component*) &smartMenu, (juce::Component*) &back, (juce::Component*) &roll, (juce::Component*) &forward,
                                    (juce::Component*) &kind, (juce::Component*) &locks, (juce::Component*) &keep,
                                    (juce::Component*) &mix, (juce::Component*) &share })
            addAndMakeVisible (c);
        processor.setRollLocks (Settings::loadRollLocks());
        locks.onClick = [this] { showLocks(); };

        smartMenu.setButtonText ({}); // just the arrow
        smart.onClick     = [this] { Settings::saveSmartDie (smart.getToggleState()); };
        smartMenu.onClick = [this] { showSmart(); };

        roll.onClick    = [this] { Favorites::roll (processor); };
        back.onClick    = [this] { processor.backToRoll(); };
        forward.onClick = [this] { processor.forwardToRoll(); };
        kind.onClick    = [this] { showKinds(); };
        mix.onClick     = [this] { showMix(); };
        share.onClick   = [this] { showShare(); };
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
        smart.setToggleState (Settings::loadSmartDie(), juce::dontSendNotification);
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
    juce::Button& getSmartButton()   { return smart; }
    juce::Button& getSmartMenuButton() { return smartMenu; }
    juce::Button& getBackButton()    { return back; }
    juce::Button& getForwardButton() { return forward; }
    juce::Button& getKindButton()    { return kind; }
    juce::Button& getKeepButton()    { return keep; }
    juce::Button& getLockButton()    { return locks; }
    juce::Button& getMixButton()     { return mix; }
    juce::Button& getShareButton()   { return share; }

    // How wide the whole row is, and where the middle of the Roll button is, so the page can center it.
    static constexpr int smartWidth = 88 + 4 + 28 + 14;
    static constexpr int rowWidth = smartWidth + 34 + 6 + 210 + 6 + 34 + 14 + 112 + 6 + 34 + 6 + 34 + 6 + 34 + 6 + 34;
    static constexpr int rollCentre = smartWidth + 34 + 6 + 105;

    void resized() override
    {
        auto area = getLocalBounds();
        smart.setBounds (area.removeFromLeft (88));
        area.removeFromLeft (4);
        smartMenu.setBounds (area.removeFromLeft (28));
        area.removeFromLeft (14);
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
        area.removeFromLeft (6);
        mix.setBounds (area.removeFromLeft (34));
        area.removeFromLeft (6);
        share.setBounds (area.removeFromLeft (34));
    }

private:
    // A sliding switch with its name beside it.
    class SmartSwitch : public juce::Button
    {
    public:
        SmartSwitch() : juce::Button ("Smart") { setClickingTogglesState (true); setTitle ("Smart die"); }

        void paintButton (juce::Graphics& g, bool highlighted, bool) override
        {
            const auto& p = Theme::get();
            const bool on = getToggleState();
            const auto track = getLocalBounds().toFloat().withWidth (34.0f).withSizeKeepingCentre (34.0f, 18.0f);
            g.setColour (on ? p.sound : p.edge);
            Theme::fillSquircle (g, track, 9.0f);
            const auto knob = on && Theme::currentLook() == Theme::Look::daylight ? juce::Colours::white : p.ink;
            g.setColour (highlighted ? knob.brighter() : knob);
            g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? track.getRight() - 9.0f : track.getX() + 9.0f, track.getCentreY() }));
            g.setColour (on ? p.ink : p.soft);
            g.setFont (Theme::regular (13.5f));
            g.drawText ("Smart", getLocalBounds().withTrimmedLeft (42), juce::Justification::centredLeft);
        }
    };

    // The smart die: on or off, how close to stay to your stars, and how many it's learning from.
    void showSmart()
    {
        juce::PopupMenu menu;
        const bool on = Settings::loadSmartDie();
        const int stars = (int) Favorites::list().size();
        menu.addSectionHeader ("Smart die");
        menu.addItem (1, "Lean toward sounds I star", true, on);
        menu.addSectionHeader ("How close");
        for (int i = 0; i < (int) Taste::leanNames.size(); ++i)
            menu.addItem (10 + i, Taste::leanNames[(size_t) i], on, i == Settings::loadSmartLean());
        menu.addSeparator();
        menu.addItem (-1, stars == 0 ? juce::String ("Star a sound to get started")
                                     : "Learning from " + juce::String (stars) + (stars == 1 ? " starred sound" : " starred sounds"), false);

        juce::Component::SafePointer<RollBar> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&smartMenu),
                            [safeThis] (int result)
                            {
                                if (safeThis == nullptr || result <= 0)
                                    return;
                                if (result == 1)
                                    Settings::saveSmartDie (! Settings::loadSmartDie());
                                else
                                    Settings::saveSmartLean (result - 10);
                                safeThis->refresh();
                            });
    }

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

    // Mix: again with the same two sounds, a variation of this one, or this one with another (a favorite, one of
    // your last rolls, a built-in sound or one of your presets).
    void showMix()
    {
        juce::PopupMenu menu, recent, builtIn, mine;
        enum { again = 1, vary = 2, favoriteBase = 1000, recentBase = 2000, builtInBase = 3000, mineBase = 10000 };

        menu.addSectionHeader ("Mix");
        menu.addItem (again, processor.canMixAgain() ? "Mix again: " + processor.getMixNames() : juce::String ("Mix again"),
                      processor.canMixAgain());
        menu.addItem (vary, "Vary this sound (small changes all over)");

        menu.addSectionHeader ("Mix this sound with");
        const auto favorites = Favorites::list();
        const auto nowKey = Favorites::currentKey (processor);
        for (size_t i = 0; i < favorites.size(); ++i)
            menu.addItem (favoriteBase + (int) i, favorites[i].name, favorites[i].key != nowKey);
        if (favorites.empty())
            menu.addItem (-1, "Your favorites show here (star a sound)", false);

        // Your last rolls, newest first.
        const int count = processor.getRollCount();
        const int now = processor.isOnRoll() ? processor.getRollNumber() - 1 : -1;
        for (int i = count - 1, shown = 0; i >= 0 && shown < 20; --i)
            if (i != now)
            {
                recent.addItem (recentBase + i, processor.getRollName (i));
                ++shown;
            }
        menu.addSubMenu ("Your last rolls", recent, recent.getNumItems() > 0);

        juce::String category;
        juce::PopupMenu categoryMenu;
        auto finishCategory = [&]
        {
            if (category.isNotEmpty() && categoryMenu.getNumItems() > 0)
                builtIn.addSubMenu (category, categoryMenu);
            categoryMenu = {};
        };
        const auto& presets = FactoryPresets::list();
        for (int i = 0; i < (int) presets.size(); ++i)
        {
            if (juce::String (presets[(size_t) i].category).isEmpty())
                continue; // Init: nothing to mix
            if (category != presets[(size_t) i].category)
            {
                finishCategory();
                category = presets[(size_t) i].category;
            }
            categoryMenu.addItem (builtInBase + i, presets[(size_t) i].name);
        }
        finishCategory();
        menu.addSubMenu ("Built-in sounds", builtIn);

        const auto files = LapizAudioProcessor::listUserPresets();
        for (int i = 0; i < files.size(); ++i)
            mine.addItem (mineBase + i, files[i].getFileNameWithoutExtension());
        menu.addSubMenu ("My presets", mine, mine.getNumItems() > 0);

        juce::Component::SafePointer<RollBar> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&mix),
                            [safeThis, favorites, files] (int result)
                            {
                                if (safeThis == nullptr || result <= 0)
                                    return;
                                auto& p = safeThis->processor;
                                Snapshot other;
                                if (result == again)
                                {
                                    p.mixAgain();
                                    return;
                                }
                                if (result == vary)
                                {
                                    p.varySound();
                                    return;
                                }
                                if (result >= mineBase)
                                {
                                    if (! p.snapshotOfFile (files[result - mineBase], other))
                                    {
                                        ShareActions::say (safeThis->mix, "LAPiZ couldn't read that preset.");
                                        return;
                                    }
                                }
                                else if (result >= builtInBase)
                                    other = p.snapshotOfFactoryPreset (result - builtInBase);
                                else if (result >= recentBase)
                                    other = p.snapshotOfRoll (result - recentBase);
                                else
                                {
                                    const auto& item = favorites[(size_t) (result - favoriteBase)];
                                    if (item.factoryIndex >= 0)
                                        other = p.snapshotOfFactoryPreset (item.factoryIndex);
                                    else if (! p.snapshotOfFile (item.file, other))
                                        return;
                                }
                                p.mixWith (other);
                            });
    }

    void showShare()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("Share");
        menu.addItem (1, "Copy sound code");
        menu.addItem (2, "Paste sound code");
        juce::Component::SafePointer<RollBar> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&share),
                            [safeThis] (int result)
                            {
                                if (safeThis == nullptr)
                                    return;
                                if (result == 1) ShareActions::copy (safeThis->processor, safeThis->share);
                                if (result == 2) ShareActions::paste (safeThis->processor, safeThis->share);
                            });
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

    LapizAudioProcessor& processor;
    SmartSwitch smart;
    MenuButton smartMenu { "Smart die options" };
    IconButton back { "Back to the last roll", IconButton::Icon::previous }, forward { "Forward to the next roll", IconButton::Icon::next };
    DieButton roll { "Roll a new sound" };
    MenuButton kind { "Roll type" };
    IconButton locks { "Keep parts when rolling", IconButton::Icon::lock };
    IconButton keep { "Keep as a favorite", IconButton::Icon::star };
    IconButton mix { "Mix sounds", IconButton::Icon::mix };
    IconButton share { "Share this sound", IconButton::Icon::share };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RollBar)
};
