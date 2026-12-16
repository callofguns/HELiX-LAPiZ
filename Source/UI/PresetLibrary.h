#pragma once

#include <algorithm>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Panel.h"
#include "Settings.h"
#include "Theme.h"
#include "../FactoryPresets.h"
#include "../PluginProcessor.h"

// The preset library on the Play page: search, a grid of categories, and the list of sounds.
// Click a sound to load it and hear it: it plays one note, the low root of your key (as if you clicked that key on
// the piano). Click its star to add it to (or take it off) your favorites.
// Recent lists the sounds you loaded last, newest first; Mine lists the presets you saved.
class PresetLibrary : public juce::Component, private juce::ChangeListener, private juce::ListBoxModel
{
public:
    // One sound in the list.
    struct Item
    {
        juce::String name, category; // category as in FactoryPresets ("Pad", "Bass"...); "Mine" for saved ones
        int factoryIndex = -1;       // -1 for a saved file
        juce::File file;
        juce::String key() const { return factoryIndex >= 0 ? "factory:" + name : "file:" + file.getFullPathName(); }
    };

    // The grid, in order: label and what it shows.
    static constexpr int numCategories = 12;
    static constexpr std::array<const char*, numCategories> categoryLabels {
        "All", "Favorites", "Recent", "Pads", "Keys", "Plucks", "Arps", "Bells", "Leads", "Bass", "Textures", "Mine" };
    static constexpr std::array<const char*, numCategories> categoryKeys {
        "", "", "", "Pad", "Keys", "Pluck", "Arp", "Bell", "Lead", "Bass", "Texture", "Mine" };
    enum { all = 0, favorites = 1, recent = 2, mine = 11 };

    std::function<void()> onFavoritesChanged; // so the star in the preset bar can follow

    explicit PresetLibrary (LapizAudioProcessor& p) : processor (p)
    {
        search.setTextToShowWhenEmpty ("Search " + juce::String ((int) FactoryPresets::list().size() - 1) + " sounds", Theme::get().soft);
        search.setFont (Theme::regular (13.0f));
        search.setIndents (30, 7);
        search.setTitle ("Search sounds");
        search.onTextChange = [this] { rebuild(); };
        search.onReturnKey = [this] { if (! items.empty()) list.selectRow (0); list.grabKeyboardFocus(); };
        addAndMakeVisible (search);

        for (int i = 0; i < numCategories; ++i)
        {
            auto& chip = chips[(size_t) i];
            chip.setButtonText (categoryLabels[(size_t) i]);
            chip.setClickingTogglesState (true);
            chip.setRadioGroupId (4001);
            Theme::setQuiet (chip);
            chip.onClick = [this, i] { category = i; rebuild(); };
            addAndMakeVisible (chip);
        }
        chips[0].setToggleState (true, juce::dontSendNotification);

        list.setModel (this);
        list.setRowHeight (25);
        list.setOutlineThickness (0);
        list.setTitle ("Sounds");
        addAndMakeVisible (list);

        refreshLook();
        processor.addChangeListener (this);
        rebuild();
    }

    ~PresetLibrary() override { processor.removeChangeListener (this); }

    // The buttons and list, so the editor can give them hover help.
    juce::Component& getSearch() { return search; }
    juce::Button& getCategoryButton (int i) { return chips[(size_t) i]; }
    juce::ListBox& getList() { return list; }

    // For the tests: what's showing now, and picking a category or search by hand.
    const std::vector<Item>& getItems() const { return items; }
    void setCategory (int i) { chips[(size_t) i].setToggleState (true, juce::sendNotification); category = i; rebuild(); }
    void setSearchText (const juce::String& text) { search.setText (text, true); rebuild(); }
    void loadItem (int row) { if (row >= 0 && row < (int) items.size()) load (items[(size_t) row]); }
    void toggleFavoriteItem (int row) { if (row >= 0 && row < (int) items.size()) toggleFavorite (items[(size_t) row]); }

    // Called when the look changes, and when favorites change elsewhere.
    void refreshLook()
    {
        const auto& p = Theme::get();
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::textColourId, p.ink);
        search.setColour (juce::TextEditor::highlightColourId, p.sound.withAlpha (0.35f));
        search.setColour (juce::CaretComponent::caretColourId, p.ink);
        search.setTextToShowWhenEmpty (search.getTextToShowWhenEmpty(), p.soft);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, p.edge);
        list.repaint();
        repaint();
    }

    void refreshFavorites() { list.repaint(); if (category == favorites) rebuild(); }

    void paint (juce::Graphics& g) override
    {
        const auto& p = Theme::get();
        const auto bounds = getLocalBounds().toFloat();
        g.setColour (p.panel);
        Theme::fillSquircle (g, bounds, Panel::panelRadius);
        g.setColour (p.edge);
        Theme::strokeSquircle (g, bounds, Panel::panelRadius, 1.5f);

        // The search box, with a magnifying glass.
        const auto box = search.getBounds().toFloat();
        g.setColour (p.well);
        Theme::fillSquircle (g, box, 7.0f);
        const auto glass = juce::Rectangle<float> (box.getX() + 11.0f, box.getCentreY() - 6.0f, 9.0f, 9.0f);
        g.setColour (p.soft);
        g.drawEllipse (glass, 1.5f);
        g.drawLine (glass.getRight() - 1.0f, glass.getBottom() - 1.0f, glass.getRight() + 3.5f, glass.getBottom() + 3.5f, 1.5f);

        // A line between the categories and the list, and how many sounds are showing.
        g.setColour (p.edge);
        g.fillRect (juce::Rectangle<float> ((float) list.getX(), (float) list.getY() - 6.0f, (float) list.getWidth(), 1.0f));
        g.setColour (p.soft);
        g.setFont (Theme::regular (11.5f));
        // Init (the blank starting point) isn't counted as a sound.
        const int n = (int) std::count_if (items.begin(), items.end(), [] (const Item& i) { return ! (i.factoryIndex >= 0 && i.category.isEmpty()); });
        g.drawText (juce::String (n) + (n == 1 ? " sound" : " sounds"), countArea, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10);
        search.setBounds (area.removeFromTop (30));
        area.removeFromTop (10);

        // A clean grid: three across, four down.
        constexpr int columns = 3, gap = 6, chipHeight = 28;
        const int chipWidth = (area.getWidth() - gap * (columns - 1)) / columns;
        for (int i = 0; i < numCategories; ++i)
            chips[(size_t) i].setBounds (area.getX() + (i % columns) * (chipWidth + gap),
                                        area.getY() + (i / columns) * (chipHeight + gap), chipWidth, chipHeight);
        area.removeFromTop (4 * chipHeight + 3 * gap + 13);

        countArea = area.removeFromBottom (18).withTrimmedLeft (8);
        area.removeFromBottom (4);
        list.setBounds (area);
        showCurrent(); // now the list knows its size, it can bring the current sound into view
    }

private:
    // ---- What's in the list ----
    static std::vector<Item> everything()
    {
        std::vector<Item> all;
        const auto& presets = FactoryPresets::list();
        for (int i = 0; i < (int) presets.size(); ++i)
            all.push_back ({ presets[(size_t) i].name, presets[(size_t) i].category, i, {} });
        for (auto& f : LapizAudioProcessor::listUserPresets())
            all.push_back ({ f.getFileNameWithoutExtension(), "Mine", -1, f });
        return all;
    }

    void rebuild()
    {
        const auto everyItem = everything();
        const auto text = search.getText().trim();
        auto matches = [&text] (const Item& item) { return text.isEmpty() || item.name.containsIgnoreCase (text); };

        items.clear();
        if (category == favorites || category == recent)
        {
            // In the order you starred them, or newest first.
            for (auto& key : category == favorites ? Settings::loadFavorites() : Settings::loadRecent())
                for (auto& item : everyItem)
                    if (item.key() == key && matches (item))
                        items.push_back (item);
        }
        else
        {
            const juce::String wanted = categoryKeys[(size_t) category];
            for (auto& item : everyItem)
                if ((category == all || item.category == wanted) && matches (item))
                    items.push_back (item);
        }

        list.updateContent();
        showCurrent();
        list.repaint();
        repaint();
    }

    // Scrolls the list so the sound you're playing is in view.
    void showCurrent()
    {
        const auto key = currentKey();
        for (int row = 0; row < (int) items.size(); ++row)
            if (items[(size_t) row].key() == key)
            {
                list.scrollToEnsureRowIsOnscreen (row);
                return;
            }
    }

    juce::String currentKey() const
    {
        const auto file = processor.getPresetFile();
        if (file != juce::File())
            return "file:" + file.getFullPathName();
        const auto name = processor.getPresetName();
        for (auto& preset : FactoryPresets::list())
            if (name == preset.name)
                return juce::String ("factory:") + preset.name;
        return {};
    }

    void load (const Item& item)
    {
        if (item.factoryIndex >= 0)
            processor.loadFactoryPreset (item.factoryIndex);
        else if (! processor.loadPresetFile (item.file))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't open preset",
                                                    "LAPiZ couldn't read " + item.file.getFullPathName());
            return;
        }
        preview.play (previewNote (processor));
    }

public:
    // The note a sound in the list plays when you pick it: the root of your key, low down where a bassline sits
    // (C2 to B2 in standard note names; FL Studio calls these C3 to B3). The key is your chord progression's,
    // or the one picked on the Chords page, or C.
    static int previewNote (const LapizAudioProcessor& p)
    {
        const int key = p.hasProgression() ? p.getProgression().key : Settings::loadChordKey() >= 0 ? Settings::loadChordKey() : 0;
        return 36 + juce::jlimit (0, 11, key);
    }

    static constexpr int previewMilliseconds = 700; // how long the key is held (the sound's release rings on after)
    int getPreviewNote() const { return preview.note; } // the note held now, or -1

private:
    // Presses the key on the piano (so it lights up and plays, exactly like clicking it) and lets go a moment later.
    // A new pick lets go of the last one first.
    struct Preview : private juce::Timer
    {
        explicit Preview (juce::MidiKeyboardState& s) : state (s) {}
        ~Preview() override { release(); }

        void play (int noteNumber)
        {
            release();
            note = noteNumber;
            state.noteOn (1, note, 0.8f);
            startTimer (previewMilliseconds);
        }

        void release()
        {
            stopTimer();
            if (note >= 0)
                state.noteOff (1, note, 0.0f);
            note = -1;
        }

        void timerCallback() override { release(); }

        juce::MidiKeyboardState& state;
        int note = -1;
    };

    void toggleFavorite (const Item& item)
    {
        auto favoriteKeys = Settings::loadFavorites();
        if (favoriteKeys.contains (item.key()))
            favoriteKeys.removeString (item.key());
        else
            favoriteKeys.add (item.key());
        Settings::saveFavorites (favoriteKeys);
        refreshFavorites();
        if (onFavoritesChanged)
            onFavoritesChanged();
    }

    // A preset was loaded (from here, the preset bar, or a project): remember it under Recent and show it.
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        const auto key = currentKey();
        if (key.isNotEmpty() && key != lastRecent)
        {
            Settings::addRecent (key);
            lastRecent = key;
            // A sound you just saved (or kept from a roll) joins the list right away.
            const bool listed = std::any_of (items.begin(), items.end(), [&key] (const Item& i) { return i.key() == key; });
            if (category == recent || (! listed && (category == all || category == mine)))
                rebuild();
        }
        showCurrent();
        list.repaint();
    }

    // ---- The list ----
    int getNumRows() override { return (int) items.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (row < 0 || row >= (int) items.size())
            return;

        const auto& p = Theme::get();
        const auto& item = items[(size_t) row];
        const bool current = item.key() == currentKey();
        const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.0f, 1.0f);

        if (current || selected)
        {
            g.setColour (current ? p.edge : p.well);
            Theme::fillSquircle (g, bounds, 7.0f);
        }

        // The star: filled gold for a favorite.
        const bool favorite = Settings::loadFavorites().contains (item.key());
        juce::Path star;
        star.addStar ({ 15.0f, (float) height * 0.5f }, 5, 2.4f, 5.6f, 0.0f);
        if (favorite)
        {
            g.setColour (p.motion);
            g.fillPath (star);
        }
        else
        {
            g.setColour (current ? p.soft : p.edge.brighter (0.25f));
            g.strokePath (star, juce::PathStrokeType (1.1f));
        }

        g.setColour (p.ink);
        g.setFont (current ? Theme::bold (13.0f) : Theme::regular (13.0f));
        g.drawFittedText (item.name, juce::Rectangle<int> (30, 0, width - 36, height), juce::Justification::centredLeft, 1, 0.85f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (row < 0 || row >= (int) items.size())
            return;
        if (e.x < 28)
            toggleFavorite (items[(size_t) row]);
        else
            load (items[(size_t) row]);
    }

    void returnKeyPressed (int row) override { loadItem (row); }

    juce::String getNameForRow (int row) override
    {
        return row >= 0 && row < (int) items.size() ? items[(size_t) row].name : juce::String();
    }

    LapizAudioProcessor& processor;
    Preview preview { processor.getKeyboardState() };
    juce::TextEditor search;
    std::array<juce::TextButton, numCategories> chips;
    juce::ListBox list;
    juce::Rectangle<int> countArea;
    std::vector<Item> items;
    int category = all;
    juce::String lastRecent;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetLibrary)
};
