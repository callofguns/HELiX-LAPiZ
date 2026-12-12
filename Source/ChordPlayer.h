#pragma once

#include <array>
#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Chords.h"

// Plays a chord progression on LAPiZ's own sound, so you can hear it before dragging it into FL Studio.
// The interface hands over the notes and asks it to play, stop or play one chord; the audio thread adds the notes
// to the MIDI it plays, at the song's tempo, a bar per chord. The notes light up on the piano too.
// Everything the audio thread touches is fixed-size and swapped in without waiting, so it never blocks or allocates.
class ChordPlayer
{
public:
    // ---- From the interface ----

    void setProgression (const Chords::Progression& p)
    {
        Notes fresh {};
        fresh.numChords = juce::jmin ((int) p.chords.size(), Chords::maxChords);
        for (int c = 0; c < fresh.numChords; ++c)
        {
            const auto& notes = p.chords[(size_t) c].notes;
            fresh.counts[(size_t) c] = juce::jmin ((int) notes.size(), Chords::maxNotes);
            for (int n = 0; n < fresh.counts[(size_t) c]; ++n)
                fresh.notes[(size_t) c][(size_t) n] = notes[(size_t) n];
        }
        const juce::SpinLock::ScopedLockType lock (pendingLock);
        pending = fresh;
        pendingVersion.fetch_add (1);
    }

    void playAll (int fromChord = 0)  { request.store (encode (playFrom, fromChord)); }
    void playOne (int chord)          { request.store (encode (playSingle, chord)); }
    void stop()                       { request.store (encode (stopNow, 0)); }

    // Which chord is sounding (-1 when none), and whether the whole progression is playing.
    int getPlayingChord() const { return playingChord.load(); }
    bool isPlayingAll() const   { return playingAll.load(); }

    // ---- From the audio thread ----

    // Adds this block's chord notes to `midi`. bpm is the song's tempo (or 120 when there's none).
    void process (juce::MidiBuffer& midi, int numSamples, double sampleRate, double bpm)
    {
        if (pendingVersion.load() != version)
        {
            const juce::SpinLock::ScopedTryLockType lock (pendingLock);
            if (lock.isLocked())
            {
                // New chords while one plays: the old notes stop, and the same chord starts again from the new notes.
                const bool wasSounding = current >= 0;
                if (wasSounding)
                    endChord (midi, 0);
                notes = pending;
                version = pendingVersion.load();
                if (wasSounding && current < notes.numChords)
                    startChord (midi, 0, current);
                else if (wasSounding)
                    finish();
            }
        }

        const int command = request.exchange (0);
        if (command != 0)
        {
            const int what = command / 100, index = command % 100;
            if (current >= 0)
                endChord (midi, 0);
            finish();
            if ((what == playFrom || what == playSingle) && index >= 0 && index < notes.numChords)
            {
                single = what == playSingle;
                playingAll.store (! single);
                startChord (midi, 0, index);
            }
        }

        if (current < 0)
            return;

        const double samplesPerChord = Chords::beatsPerChord * 60.0 / juce::jlimit (20.0, 999.0, bpm) * sampleRate;
        int position = 0;
        while (position < numSamples)
        {
            const double left = samplesPerChord - samplesIntoChord;
            if (left > (double) (numSamples - position))
            {
                samplesIntoChord += (double) (numSamples - position);
                break;
            }
            position += juce::jmax (0, (int) std::ceil (left));
            const int at = juce::jmin (position, numSamples - 1);
            endChord (midi, at);
            const int next = current + 1;
            if (single || next >= notes.numChords)
            {
                finish();
                return;
            }
            startChord (midi, at, next);
        }
    }

    // Lets go of everything at once (when playback is reset).
    void reset()
    {
        current = -1;
        playingChord.store (-1);
        playingAll.store (false);
    }

private:
    struct Notes
    {
        int numChords = 0;
        std::array<int, Chords::maxChords> counts {};
        std::array<std::array<int, Chords::maxNotes>, Chords::maxChords> notes {};
    };

    enum { playFrom = 1, playSingle = 2, stopNow = 3 };
    static int encode (int what, int index) { return what * 100 + juce::jlimit (0, 99, index); }

    void startChord (juce::MidiBuffer& midi, int at, int index)
    {
        current = index;
        samplesIntoChord = 0.0;
        playingChord.store (index);
        for (int n = 0; n < notes.counts[(size_t) index]; ++n)
        {
            sounding[(size_t) n] = notes.notes[(size_t) index][(size_t) n];
            midi.addEvent (juce::MidiMessage::noteOn (1, sounding[(size_t) n], n == 0 ? 0.78f : 0.7f), at);
        }
        numSounding = notes.counts[(size_t) index];
    }

    void endChord (juce::MidiBuffer& midi, int at)
    {
        for (int n = 0; n < numSounding; ++n)
            midi.addEvent (juce::MidiMessage::noteOff (1, sounding[(size_t) n]), at);
        numSounding = 0;
    }

    void finish()
    {
        current = -1;
        playingChord.store (-1);
        playingAll.store (false);
    }

    juce::SpinLock pendingLock;
    Notes pending;
    std::atomic<int> pendingVersion { 0 };
    std::atomic<int> request { 0 };
    std::atomic<int> playingChord { -1 };
    std::atomic<bool> playingAll { false };

    // Audio thread only.
    Notes notes;
    int version = 0;
    int current = -1;
    bool single = false;
    double samplesIntoChord = 0.0;
    std::array<int, Chords::maxNotes> sounding {};
    int numSounding = 0;
};
