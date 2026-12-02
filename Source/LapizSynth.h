#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "LapizVoice.h"

// The synth: JUCE's, plus a Mono mode for slides.
//
// Poly (normal): every key plays its own voice, as JUCE does it (with Glide up, each new note slides in from the
// last one played; the voice handles that).
// Mono: one note at a time. Press a key while another is still held and the note slides to it (legato: the note
// doesn't restart, it just moves, taking Glide's time; at Glide 0 it jumps). Let go of it and the note goes back
// to the key you're still holding. Let go of every key and the note ends. A key pressed after all the others are
// up starts a fresh note, with no slide, so separate notes stay separate.
class LapizSynth : public juce::Synthesiser
{
public:
    LapizSynth() { heldNotes.ensureStorageAllocated (128); } // so holding keys never allocates on the audio thread

    // Called at the start of every block. Switching lets ringing notes fade out, so nothing gets stuck.
    void setMono (bool shouldBeMono)
    {
        if (shouldBeMono == mono)
            return;

        const juce::ScopedLock sl (lock);
        for (auto* voice : voices)
            if (voice->isVoiceActive())
                stopVoice (voice, 0.0f, true);

        mono = shouldBeMono;
        heldNotes.clearQuick();
        monoVoice = nullptr;
    }

    bool isMono() const noexcept { return mono; }

    void noteOn (int midiChannel, int midiNoteNumber, float velocity) override
    {
        if (! mono)
        {
            juce::Synthesiser::noteOn (midiChannel, midiNoteNumber, velocity);
            return;
        }

        const juce::ScopedLock sl (lock);
        heldNotes.removeFirstMatchingValue (midiNoteNumber);
        heldNotes.add (midiNoteNumber);

        // Another key is still down: slide to the new one.
        if (monoVoice != nullptr && monoVoice->isVoiceActive() && monoVoice->isKeyDown())
        {
            monoVoice->glideTo (midiNoteNumber);
            return;
        }

        // Nothing held: start a fresh note on the one voice (reusing it if it's still fading out).
        auto* sound = getNumSounds() > 0 ? getSound (0).get() : nullptr;
        if (sound == nullptr)
            return;

        auto* voice = monoVoice != nullptr ? monoVoice
                                           : dynamic_cast<LapizVoice*> (findFreeVoice (sound, midiChannel, midiNoteNumber, true));
        if (voice == nullptr)
            return;

        for (auto* other : voices)
            if (other != voice && other->isVoiceActive())
                stopVoice (other, 0.0f, true);

        startVoice (voice, sound, midiChannel, midiNoteNumber, velocity);
        monoVoice = voice;
    }

    void noteOff (int midiChannel, int midiNoteNumber, float velocity, bool allowTailOff) override
    {
        if (! mono)
        {
            juce::Synthesiser::noteOff (midiChannel, midiNoteNumber, velocity, allowTailOff);
            return;
        }

        const juce::ScopedLock sl (lock);
        const bool wasSounding = ! heldNotes.isEmpty() && heldNotes.getLast() == midiNoteNumber;
        heldNotes.removeFirstMatchingValue (midiNoteNumber);

        if (monoVoice == nullptr || ! monoVoice->isVoiceActive())
            return;

        // Other keys are still down: go back to the most recent one.
        if (! heldNotes.isEmpty())
        {
            if (wasSounding)
                monoVoice->glideTo (heldNotes.getLast());
            return;
        }

        monoVoice->setKeyDown (false);
        if (! monoVoice->isSustainPedalDown())
            stopVoice (monoVoice, velocity, allowTailOff);
    }

    void allNotesOff (int midiChannel, bool allowTailOff) override
    {
        {
            const juce::ScopedLock sl (lock);
            heldNotes.clearQuick();
        }
        juce::Synthesiser::allNotesOff (midiChannel, allowTailOff);
    }

private:
    bool mono = false;
    juce::Array<int> heldNotes; // keys held down in Mono, oldest first
    LapizVoice* monoVoice = nullptr;
};
