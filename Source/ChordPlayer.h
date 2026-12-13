#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <cmath>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Chords.h"

// Plays a chord progression (in its style, with its melody or bassline) on LAPiZ's own sound, so you can hear it
// before dragging it into FL Studio. The interface hands over the notes and asks it to play, stop or play one
// chord; the audio thread adds the notes to the MIDI it plays, at the song's tempo, a bar per chord. The notes light
// up on the piano too. Everything the audio thread touches is fixed-size and swapped in without waiting, so it
// never blocks or allocates.
class ChordPlayer
{
public:
    static constexpr int maxEvents = 1024;

    // ---- From the interface ----

    void setProgression (const Chords::Progression& p)
    {
        auto fresh = std::make_unique<Notes>();
        fresh->numChords = juce::jmin ((int) p.chords.size(), Chords::maxChords);
        // The chords on MIDI channel 1 and the line on channel 2, so a melody note that matches a chord note never
        // cuts it short.
        auto add = [&fresh] (const std::vector<Chords::Note>& from, int channel)
        {
            for (const auto& n : from)
                if (fresh->count < maxEvents && n.start < fresh->numChords * (double) Chords::beatsPerChord)
                    fresh->events[(size_t) fresh->count++] = { n.start, n.end(), n.note, juce::jlimit (1, 127, n.velocity), channel };
        };
        add (Chords::chordNotes (p), 1);
        add (p.lineNotes, 2);
        const juce::SpinLock::ScopedLockType lock (pendingLock);
        pending = *fresh;
        pendingVersion.fetch_add (1);
    }

    void playAll (int fromChord = 0)  { request.store (encode (playFrom, fromChord)); }
    void playOne (int chord)          { request.store (encode (playSingle, chord)); }
    void stop()                       { request.store (encode (stopNow, 0)); }

    // Which chord is sounding (-1 when none), and whether the whole progression is playing.
    int getPlayingChord() const { return playingChord.load(); }
    bool isPlayingAll() const   { return playingAll.load(); }

    // ---- From the audio thread ----

    // Adds this block's notes to `midi`. bpm is the song's tempo (or 120 when there's none).
    void process (juce::MidiBuffer& midi, int numSamples, double sampleRate, double bpm)
    {
        if (pendingVersion.load() != version)
        {
            const juce::SpinLock::ScopedTryLockType lock (pendingLock);
            if (lock.isLocked())
            {
                // New notes while playing: the old ones stop, and whatever the new ones have sounding right now starts.
                allOff (midi, 0);
                notes = pending;
                version = pendingVersion.load();
                if (playing)
                {
                    endBeat = juce::jmin (endBeat, notes.numChords * (double) Chords::beatsPerChord);
                    if (beat >= endBeat)
                        finish();
                    else
                        for (int e = 0; e < notes.count; ++e)
                            if (notes.events[(size_t) e].start < beat && notes.events[(size_t) e].end > beat)
                                noteOn (midi, 0, e);
                }
            }
        }

        const int command = request.exchange (0);
        if (command != 0)
        {
            const int what = command / 100, index = command % 100;
            allOff (midi, 0);
            finish();
            if ((what == playFrom || what == playSingle) && index >= 0 && index < notes.numChords)
            {
                const bool single = what == playSingle;
                beat = index * (double) Chords::beatsPerChord;
                endBeat = single ? beat + Chords::beatsPerChord : notes.numChords * (double) Chords::beatsPerChord;
                playing = true;
                playingAll.store (! single);
                playingChord.store (index);
            }
        }

        if (! playing || numSamples <= 0)
            return;

        const double beatsPerSample = juce::jlimit (20.0, 999.0, bpm) / 60.0 / sampleRate;
        const double blockEnd = beat + numSamples * beatsPerSample;
        auto sampleAt = [&] (double b) { return juce::jlimit (0, numSamples - 1, (int) std::floor ((b - beat) / beatsPerSample)); };

        // Notes ending in this block stop first, then the ones starting in it begin, then any of those short
        // enough to end in it too.
        for (int e = 0; e < notes.count; ++e)
            if (sounding[(size_t) e] && juce::jmin (notes.events[(size_t) e].end, endBeat) < blockEnd)
                noteOff (midi, sampleAt (juce::jmin (notes.events[(size_t) e].end, endBeat)), e);
        for (int e = 0; e < notes.count; ++e)
        {
            const auto& ev = notes.events[(size_t) e];
            if (! sounding[(size_t) e] && ev.start >= beat && ev.start < blockEnd && ev.start < endBeat)
            {
                const int on = sampleAt (ev.start);
                noteOn (midi, on, e);
                if (juce::jmin (ev.end, endBeat) < blockEnd)
                    noteOff (midi, juce::jmax (on, sampleAt (juce::jmin (ev.end, endBeat))), e);
            }
        }

        beat = blockEnd;
        if (beat >= endBeat)
        {
            allOff (midi, numSamples - 1);
            finish();
            return;
        }
        playingChord.store (juce::jlimit (0, notes.numChords - 1, (int) (beat / Chords::beatsPerChord)));
    }

    // Lets go of everything at once (when playback is reset).
    void reset()
    {
        sounding.fill (false);
        finish();
    }

private:
    struct Event { double start = 0.0, end = 0.0; int note = 60, velocity = 84, channel = 1; };
    struct Notes
    {
        int numChords = 0, count = 0;
        std::array<Event, maxEvents> events {};
    };

    enum { playFrom = 1, playSingle = 2, stopNow = 3 };
    static int encode (int what, int index) { return what * 100 + juce::jlimit (0, 99, index); }

    void noteOn (juce::MidiBuffer& midi, int at, int e)
    {
        const auto& ev = notes.events[(size_t) e];
        midi.addEvent (juce::MidiMessage::noteOn (ev.channel, ev.note, (juce::uint8) ev.velocity), at);
        sounding[(size_t) e] = true;
    }

    void noteOff (juce::MidiBuffer& midi, int at, int e)
    {
        midi.addEvent (juce::MidiMessage::noteOff (notes.events[(size_t) e].channel, notes.events[(size_t) e].note), at);
        sounding[(size_t) e] = false;
    }

    void allOff (juce::MidiBuffer& midi, int at)
    {
        for (int e = 0; e < notes.count; ++e)
            if (sounding[(size_t) e])
                noteOff (midi, at, e);
    }

    void finish()
    {
        playing = false;
        playingChord.store (-1);
        playingAll.store (false);
    }

    // The note tables are big (about 66 KB together), so they live on the heap: a player, and the processor that holds
    // one, stays small enough to sit on the stack (Windows gives a thread only 1 MB).
    struct Tables
    {
        Notes pending, notes;
        std::array<bool, maxEvents> sounding {};
    };
    std::unique_ptr<Tables> tables = std::make_unique<Tables>();

    juce::SpinLock pendingLock;
    Notes& pending = tables->pending;
    std::atomic<int> pendingVersion { 0 };
    std::atomic<int> request { 0 };
    std::atomic<int> playingChord { -1 };
    std::atomic<bool> playingAll { false };

    // Audio thread only.
    Notes& notes = tables->notes;
    int version = 0;
    bool playing = false;
    double beat = 0.0, endBeat = 0.0;
    std::array<bool, maxEvents>& sounding = tables->sounding;
};
