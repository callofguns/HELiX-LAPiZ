#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"
#include "DieButton.h"
#include "Icons.h"
#include "Motion.h"
#include "Theme.h"

// The Chords page: a chord progression generator.
//   Top: [<] [ (die) Roll a progression ] [>]   [ Key ] [ Mood ] [ Length ] [ Style ]
//   Then a card for every chord (its name, its place in the key and its notes), and the notes drawn over time.
//   Bottom: Play (hear it on LAPiZ's current sound), the handle to drag the chords into FL Studio as MIDI, Save MIDI,
//   and the line: [ (die) Roll a melody ] [ Melody / Bassline ] and a handle to drag the line on its own.
// Click a chord card to hear just that chord. The progression is kept with the project (see the processor).
class ChordsPage : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    using HelpRegistrar = std::function<void (juce::Component&, const juce::String&)>;

    ChordsPage (LapizAudioProcessor& processor, HelpRegistrar registerHelp);
    ~ChordsPage() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent& e) override;
    void visibilityChanged() override;

    // The parts, for the tests.
    juce::Button& getRollButton() { return roll; }
    juce::Button& getPlayButton() { return play; }
    juce::Component& getDragHandle() { return drag; }
    juce::Component& getLineDragHandle() { return lineDrag; }
    juce::Button& getLineRollButton() { return lineRoll; }
    juce::Button& getSaveButton() { return save; }

    // Where Save MIDI puts files: Documents\LAPiZ\Chords.
    static juce::File chordsFolder();
    // Writes the chords (or the line) to a MIDI file for dragging (a temporary file), or an empty File if it couldn't.
    static juce::File writeDragFile (LapizAudioProcessor& processor, bool line = false);

private:
    // The handle you drag from: grabbing it writes the MIDI file, and the drag carries the file to FL Studio.
    class DragHandle : public juce::Component
    {
    public:
        DragHandle (LapizAudioProcessor& p, bool forLine) : processor (p), line (forLine)
        {
            setTitle (forLine ? "Drag the line into FL Studio" : "Drag the chords into FL Studio");
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }
        void paint (juce::Graphics& g) override;
        void mouseDrag (const juce::MouseEvent& e) override;
        void mouseUp (const juce::MouseEvent&) override { dragging = false; }
    private:
        LapizAudioProcessor& processor;
        const bool line;
        bool dragging = false;
    };

    void refresh();
    juce::String titleLine() const;   // key, mood, length and style, and which roll this is
    void updateTitle();               // the title, or a status message, changing with a blur
    float popAt (double start, float delay) const; // how far a card or note has popped in (0 to 1, past 1 at the bounce)
    void showMenu (int which); // 0 key, 1 mood, 2 length, 3 style, 4 line
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void saveMidi();
    int cardAt (juce::Point<int> position) const;

    LapizAudioProcessor& processor;
    IconButton back { "Back to the last progression", IconButton::Icon::previous }, forward { "Forward to the next progression", IconButton::Icon::next };
    DieButton roll { "Roll a progression" }, lineRoll { "Roll a melody", true };
    MenuButton keyMenu { "Key" }, moodMenu { "Mood" }, lengthMenu { "Length" }, styleMenu { "Style" }, lineMenu { "Line" };
    juce::TextButton play { "Play" }, save { "Save MIDI" };
    DragHandle drag, lineDrag;

    int mood = 0, key = Chords::anyKey, length = 4, style = 0, lineKind = 1;
    int statusTicks = 0;
    int shownPlaying = -2;
    juce::String status; // after Save MIDI: where it went

    // A new progression's cards and notes pop in one after another; a new line's notes pop in on their own.
    Motion::TextSwap titleSwap { [this] { repaint (titleArea); } };
    juce::String shownChords, shownLine;
    bool primed = false;
    double popStart = -1.0, linePopStart = -1.0, popEnd = 0.0;
    Motion::Driver popDriver { [this] (float)
    {
        repaint();
        if (Motion::now() < popEnd)
            return true;
        popStart = linePopStart = -1.0;
        return false;
    } };

    juce::Rectangle<int> titleArea, cardsArea, rollArea;
    std::vector<juce::Rectangle<float>> cards;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordsPage)
};
