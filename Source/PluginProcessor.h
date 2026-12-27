#pragma once

#include <memory>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Wavetable.h"
#include "Effects.h"
#include "LapizVoice.h"
#include "Wheels.h"
#include "LapizSynth.h"
#include "Snapshot.h"
#include "Surprise.h"
#include "Taste.h"
#include "Chords.h"
#include "ChordPlayer.h"

// Which wavetable is loaded, and where it came from.
struct TableChoice
{
    enum class Kind { factory, file, drawn };

    Kind kind = Kind::factory;
    int factoryIndex = 0;                      // for factory
    juce::File file;                           // for file
    juce::String name;                         // shown in the wavetable picker
    std::vector<Wavetable::Frame> keyframes;   // for drawn: the waves you drew
    juce::uint32 editorTag = 0;                // for drawn: which Waves tab sent it (0 = loaded from a project)
    juce::String recipe;                       // for drawn: a rolled or mixed wave's recipe (TableRecipes.h), so it saves small
    bool made = false;                         // for drawn: made by LAPiZ (a rolled or mixed wave), not drawn by you
};

// The "processor" is the plugin itself: it receives MIDI notes and produces audio.
// It sends a change message whenever a different wavetable is loaded.
class LapizAudioProcessor : public juce::AudioProcessor,
                            public juce::ChangeBroadcaster,
                            private juce::Timer,
                            private juce::AudioProcessorValueTreeState::Listener
{
public:
    LapizAudioProcessor();
    ~LapizAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override { keyboardState.reset(); chordPlayer.reset(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;

    // What the newest note is doing right now, after the filter envelope and LFO have moved things.
    // Written by the audio thread, read by the displays. cutoff and position are -1 when nothing plays.
    struct LiveState
    {
        std::atomic<float> cutoff { -1.0f };
        std::atomic<float> position { -1.0f };
        std::atomic<double> lfoCycles { 0.0 };
        std::atomic<double> lfo2Cycles { 0.0 };
    };

    // The safety limiter at the very end: the output never goes above this (about -0.5 dB), however loud a sound gets.
    static constexpr float outputCeiling = 0.944f;
    static constexpr double limiterReleaseSeconds = 0.08;

    // Used by the interface to attach knobs and draw the live visuals.
    juce::AudioProcessorValueTreeState& getState() { return parameters; }
    const LiveState& getLive() const { return live; }

    // The pitch wheel and mod wheel, and how they're set up. Filled in from the host's MIDI (any channel) and by
    // the on-screen wheels. Not part of a preset: these are your own settings (see Wheels.h and Settings.h).
    Wheels::State& getWheels() { return wheels; }

    // The on-screen piano: its notes are mixed in with the host's, and the host's light up its keys.
    juce::MidiKeyboardState& getKeyboardState() { return keyboardState; }

    // Wavetables. Call these from the interface (not from the audio thread).
    std::shared_ptr<const Wavetable> getTable() const;
    TableChoice getTableChoice() const;
    void selectFactoryTable (int index);
    bool selectTableFile (const juce::File& file);                        // false if the file couldn't be read
    void setDrawnTable (std::vector<Wavetable::Frame> keyframes, const juce::String& name, juce::uint32 editorTag = 0);
    void renameDrawnTable (const juce::String& name);

    // Your most recent drawing, kept after you switch to another table so it can be picked again.
    TableChoice getLastDrawing() const;

    // Presets: a whole sound (every control plus the wavetable). Call these from the interface.
    // A preset file holds the same thing a project does. Saved ones live in Documents\LAPiZ\Presets.
    static constexpr const char* presetExtension = ".lapiz";
    static juce::File presetFolder();
    static juce::Array<juce::File> listUserPresets();
    juce::String getPresetName() const;
    juce::File getPresetFile() const;                // empty for a built-in preset
    void loadFactoryPreset (int index);              // index into FactoryPresets::list()
    void loadSurprise (juce::Random& random, Surprise::Kind kind = Surprise::Kind::anything); // "Surprise me": a new random but musical sound (Surprise.h)
    void loadSurprise (Surprise::Kind kind = Surprise::Kind::anything) { loadSurprise (surpriseRandom, kind); }
    // Locks (Surprise::Lock bits): the parts of the current sound the die keeps when it rolls.
    void setRollLocks (int locks) { rollLocks = locks & ((1 << Surprise::numLocks) - 1); }
    int getRollLocks() const { return rollLocks; }

    // The smart die (Taste.h): the sounds you starred, which rolls lean toward. None of them turns it off.
    void setTaste (std::vector<Taste::Star> stars, Taste::Lean lean) { tasteStars = std::move (stars); tasteLean = lean; }
    Taste::Star starOf (const Snapshot& sound) const; // a sound as the smart die sees it
    std::vector<float> tasteWeights() const;          // how much each part of it counts (nothing for a locked part)
    juce::String getRollLeaning() const;              // the starred sound the roll you're on leans toward, or empty

    // Your rolls of the die, oldest first, so you can go back to one you liked. Changes you make to a roll
    // are kept with it. Not saved with the project: it starts empty each time LAPiZ opens.
    bool isOnRoll() const;                           // the sound playing is a roll you haven't saved
    bool canGoBackToRoll() const;
    bool canGoForwardToRoll() const;
    void backToRoll();                               // the roll before this one (or the last roll, after loading a preset)
    void forwardToRoll();
    int getRollNumber() const { return rollPosition + 1; } // which roll this is, from 1; 0 before the first
    int getRollCount() const { return (int) rolls.size(); }

    // Saves the roll that's playing into your presets folder under its own name (adding a number if that's
    // taken), so it can be starred. Returns the file, or an empty one if it couldn't be written.
    juce::File keepRoll();
    juce::String getRollName (int index) const;      // index from 0 (the oldest roll)

    // Mixing two sounds (Mix.h): the sound playing and another make a new sound between them, which joins your
    // rolls. Mix again makes another mix of the same two; Vary changes the sound playing a little.
    void mixWith (juce::Random& random, const Snapshot& other);
    void mixWith (const Snapshot& other) { mixWith (surpriseRandom, other); }
    bool canMixAgain() const { return lastMix != nullptr; }
    juce::String getMixNames() const;                // "Warm Pad and Glass Keys", for the menu
    void mixAgain (juce::Random& random);
    void mixAgain() { mixAgain (surpriseRandom); }
    void varySound (juce::Random& random);
    void varySound() { varySound (surpriseRandom); }

    // Sounds held apart from the plugin, to mix with or share (Snapshot.h).
    Snapshot snapshot() const;                       // the sound playing
    Snapshot snapshotOfFactoryPreset (int index) const;
    bool snapshotOfFile (const juce::File& file, Snapshot& result) const; // false if the file couldn't be read
    Snapshot snapshotOfRoll (int index) const;
    std::map<juce::String, float> defaults() const;  // every control's default, 0 to 1

    // Share codes (ShareCode.h): the whole sound as a line of text to paste anywhere. Loading one makes it a
    // new sound among your rolls. false if the text holds no code LAPiZ can read.
    juce::String getShareCode() const;
    bool loadShareCode (const juce::String& text);
    bool loadPresetFile (const juce::File& file);    // false if the file couldn't be read
    bool savePresetFile (const juce::File& file);    // false if the file couldn't be written

    // The chord progression generator (Chords.h). The progression you're working on is kept with the project;
    // the ones you rolled before it are kept while LAPiZ is open, so you can go back to one. Call from the interface.
    bool hasProgression() const { return chordPosition >= 0; }
    const Chords::Progression& getProgression() const { return chordHistory[(size_t) juce::jmax (0, chordPosition)]; }
    // A new roll keeps the kind of line you have (a melody or a bassline) and rolls a new one for it.
    void rollProgression (Chords::Mood mood, int key, int length, Chords::Style style = Chords::Style::block);
    void rollProgression (juce::Random& random, Chords::Mood mood, int key, int length, Chords::Style style = Chords::Style::block);
    // Plays the progression you're on in another style (block, pulse, strum or arp); the chords stay the same.
    void setProgressionStyle (Chords::Style style);
    // Rolls a new melody or bassline for the progression you're on, or takes it away (Line::none).
    void rollLine (Chords::Line kind);
    void rollLine (juce::Random& random, Chords::Line kind);
    bool canGoBackToProgression() const    { return chordPosition > 0; }
    bool canGoForwardToProgression() const { return chordPosition + 1 < (int) chordHistory.size(); }
    void backToProgression();
    void forwardToProgression();
    int getProgressionNumber() const { return chordPosition + 1; }
    int getProgressionCount() const  { return (int) chordHistory.size(); }
    ChordPlayer& getChordPlayer() { return chordPlayer; }
    double getSongTempo() const { return songTempo.load(); } // for the MIDI file; 120 when the host doesn't say

    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; } // delay and reverb echoes can ring on after the notes stop

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void advanceLfoClock (int numSamples);
    void publishLiveState();
    void readWheels (const juce::MidiBuffer& midi);
    void applyLowCut (juce::AudioBuffer<float>& buffer);

    void installTable (std::shared_ptr<const Wavetable> newTable, TableChoice newChoice);
    bool selectRecipe (const juce::String& recipe);  // a built-in table, rolled wave or mixed wave; false if unknown
    void selectMadeTable (std::vector<Wavetable::Frame> frames, const juce::String& name);
    void applySnapshot (const Snapshot& sound);      // as a new sound among your rolls
    void addRoll (const juce::String& name);
    Snapshot snapshotOfState (const juce::XmlElement& state, const juce::String& name) const;
    std::vector<float> fingerprint (const Surprise::Sound& sound) const;
    std::vector<float> fingerprint (const std::function<float (const char*, float)>& valueOf, float wavetable) const;
    void applySound (const juce::String& name, int factoryTable, const std::vector<std::pair<juce::String, float>>& settings,
                     const juce::String& recipe = {});
    std::unique_ptr<juce::XmlElement> createStateXml();
    bool applyStateXml (const juce::XmlElement& xml);
    void applyTableTree (const juce::ValueTree& tableTree);
    void timerCallback() override; // frees old wavetables once the audio thread is done with them
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void advanceLfo2Clock (int numSamples);
    void applySafetyLimiter (juce::AudioBuffer<float>& buffer);

    // Wave 2's table, when it isn't Wave 1's: a built-in table, made the first time it's picked and kept after that.
    // Made on the message thread only; the audio thread reads audioTable2 once per block (null = Wave 1's table).
    void updateLayerTable();
    std::array<std::unique_ptr<const Wavetable>, 7> layerTables;
    std::atomic<const Wavetable*> audioTable2 { nullptr };
    std::atomic<bool> layerTableWanted { false };
    const Wavetable* blockTable2 = nullptr;
    float limiterEnvelope = 0.0f;

    static constexpr int numVoices = 8;

    LapizSynth synth;
    juce::MidiKeyboardState keyboardState;
    Wheels::State wheels;
    float lastNotePlayed = -1.0f; // where a new note glides in from (audio thread only)
    juce::AudioProcessorValueTreeState parameters;

    // The current wavetable. The audio thread only ever reads audioTable, once per block.
    // A replaced table is kept in `retired` until the audio thread can no longer be using it.
    mutable juce::CriticalSection tableLock;
    std::shared_ptr<const Wavetable> table;
    TableChoice tableChoice, lastDrawing;
    juce::String presetName { "Init" }; // also guarded by tableLock
    juce::File presetFile;
    std::vector<std::shared_ptr<const Wavetable>> retired;
    std::atomic<const Wavetable*> audioTable { nullptr };
    std::atomic<bool> inBlock { false };
    const Wavetable* blockTable = nullptr; // what the voices play during the current block

    juce::Random surpriseRandom; // seeded from the clock, so every click is different

    struct Roll
    {
        juce::String name;
        std::unique_ptr<juce::XmlElement> state; // the whole sound, as it was when you last left it
        juce::String leaning;                    // the starred sound it leans toward, if any (the smart die)
    };
    std::vector<Roll> rolls;
    int rollPosition = -1; // the roll you're on, or were on last
    static constexpr int maxRolls = 100;
    void rememberRollChanges(); // before leaving a roll: keeps your changes to it
    int rollLocks = 0;
    void goToRoll (int index);
    std::vector<std::vector<float>> recentRolls;     // the last 60 rolls' fingerprints, so a new roll can stay away from them
    std::vector<Taste::Star> tasteStars;
    Taste::Lean tasteLean = Taste::Lean::balanced;
    juce::String lastLeaning;
    std::unique_ptr<std::pair<Snapshot, Snapshot>> lastMix;

    std::vector<Chords::Progression> chordHistory;
    int chordPosition = -1;
    static constexpr int maxProgressions = 100;
    void showProgression (int index);
    ChordPlayer chordPlayer;
    std::atomic<double> songTempo { 120.0 };

    Lfo::Clock lfoClock, lfo2Clock;
    double lfoCycles = 0.0;  // the shared LFO's position, in cycles
    double lfo2Cycles = 0.0; // LFO 2's
    double bpm = 120.0;     // the song's tempo, read at the start of each block
    double songBeats = -1.0; // where the song is (in beats) at the start of the block, or -1 when it isn't playing
    LiveState live;

    Effects::Chain effects;
    Analog::Saturator analogSaturator; // the Analog knob's warmth on the whole synth, before the effects
    juce::dsp::StateVariableTPTFilter<float> lowCutFilter; // the High Pass control
    Effects::Params effectParams;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LapizAudioProcessor)
};
