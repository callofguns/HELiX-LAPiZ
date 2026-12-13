#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "Analog.h"
#include "Circuits.h"
#include "FilterMath.h"
#include "Lfo.h"
#include "Wavetable.h"
#include "Wheels.h"

// Every synth needs a "sound" object; ours says it can play any note on any channel.
struct LapizSound : public juce::SynthesiserSound
{
    bool appliesToNote (int) override    { return true; }
    bool appliesToChannel (int) override { return true; }
};

// Pointers to the knob values. They are read once per audio block.
struct VoiceParams
{
    std::atomic<float>* position   = nullptr;
    std::atomic<float>* attack     = nullptr;
    std::atomic<float>* decay      = nullptr;
    std::atomic<float>* sustain    = nullptr;
    std::atomic<float>* release    = nullptr;
    std::atomic<float>* filterType = nullptr;
    std::atomic<float>* cutoff     = nullptr;
    std::atomic<float>* resonance  = nullptr;
    std::atomic<float>* filterSlope = nullptr; // 1 = steep (24 dB per octave: the filter runs twice)
    std::atomic<float>* circuit = nullptr;     // which filter circuit (Circuits.h)

    // Filter envelope
    std::atomic<float>* fenvAttack  = nullptr;
    std::atomic<float>* fenvDecay   = nullptr;
    std::atomic<float>* fenvSustain = nullptr;
    std::atomic<float>* fenvRelease = nullptr;
    std::atomic<float>* fenvAmount  = nullptr;

    // LFO
    std::atomic<float>* lfoShape     = nullptr;
    std::atomic<float>* lfoTarget    = nullptr;
    std::atomic<float>* lfoAmount    = nullptr;
    std::atomic<float>* lfoRetrigger = nullptr;
    const Lfo::Clock* lfoClock = nullptr;

    // Unison
    std::atomic<float>* unisonVoices = nullptr;
    std::atomic<float>* unisonDetune = nullptr;
    std::atomic<float>* unisonWidth  = nullptr;

    std::atomic<float>* analog = nullptr;

    // Pitch wheel and mod wheel
    const Wheels::State* wheels = nullptr;

    // Glide: how long a note takes to slide to its pitch (0 = off), whether the synth is in Mono, and the last
    // note played by any voice (where a new note slides in from). lastNote is only touched on the audio thread.
    std::atomic<float>* glide = nullptr;
    std::atomic<float>* mono = nullptr;

    // Sub: a sine wave one octave below the note, in the middle (0 = off).
    std::atomic<float>* sub = nullptr;
    float* lastNote = nullptr;

    // The wavetable to play during the current block (set by the processor before each block).
    const Wavetable* const* table = nullptr;
};

// One voice plays one note. The synth owns several, so chords can play.
// Signal path: wavetable oscillator (with up to 8 unison copies) -> filter -> volume envelope.
// The filter envelope and the LFO move the controls while the note plays, the pitch wheel bends the
// note and the mod wheel adds vibrato, opens the filter or moves the wave (see Wheels.h), and the Analog knob
// adds drift, small differences between notes and filter warmth (see Analog.h).
class LapizVoice : public juce::SynthesiserVoice
{
public:
    static constexpr int maxUnison = 8;
    static constexpr float maxDetuneCents = 50.0f; // how far the outermost copies go at full Detune
    static constexpr float maxSubLevel = 0.8f;     // the sub at full: a little quieter than the main wave

    explicit LapizVoice (const VoiceParams& p) : params (p) {}

    bool canPlaySound (juce::SynthesiserSound* sound) override
    {
        return dynamic_cast<LapizSound*> (sound) != nullptr;
    }

    void setCurrentPlaybackSampleRate (double newRate) override
    {
        juce::SynthesiserVoice::setCurrentPlaybackSampleRate (newRate);

        if (newRate > 0.0)
        {
            filter.prepare (newRate); // left and right, for unison copies spread across the stereo field
            steepFilter.prepare (newRate);
            ladder.prepare (newRate);
            cutoffSmoother.reset (newRate, 0.02); // 20 ms glide so moving the knob doesn't crackle
        }
    }

    void startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int) override
    {
        noteFrequency = juce::MidiMessage::getMidiNoteInHertz (midiNoteNumber);
        level = velocity;

        // Glide in Poly: the new note slides in from the last note played. (In Mono a fresh note never slides;
        // the slides there come from glideTo, when keys overlap.)
        const bool polyGlide = params.glide->load() > 0.0f && params.mono->load() < 0.5f && *params.lastNote >= 0.0f;
        glideOffset = polyGlide ? *params.lastNote - (float) midiNoteNumber : 0.0f;
        startSlide();
        targetNote = midiNoteNumber;
        *params.lastNote = (float) midiNoteNumber;
        subPhase = 0.0f; // the sub starts at zero, so it never clicks in

        // A restarted LFO begins at the start of its cycle, with its own random steps.
        noteLfoCycles = 0.0;
        randomSeed = ++noteCounter;
        startOrder = ++startCounter;

        // The first copy starts at the beginning of the wave (unless Analog is up, below). The other unison copies start at
        // random points, so they don't all line up and sound like one loud copy at the start.
        juce::Random random ((juce::int64) randomSeed);
        phases[0] = 0.0f;
        for (int k = 1; k < maxUnison; ++k)
            phases[(size_t) k] = random.nextFloat();

        // Analog: this note's own small differences, each from -1 to 1. They are scaled by the
        // Analog knob while the note plays, so turning the knob is heard straight away.
        analogRandom.setSeed ((juce::int64) randomSeed * 7919);
        notePitch = analogRandom.nextFloat() * 2.0f - 1.0f;
        noteBrightness = analogRandom.nextFloat() * 2.0f - 1.0f;
        noteLevel = analogRandom.nextFloat() * 2.0f - 1.0f;
        noteTiming = analogRandom.nextFloat() * 2.0f - 1.0f;
        for (auto& drift : drifts)
            drift.reset (analogRandom);

        // A real oscillator is already running when you press a key, so the wave starts anywhere.
        phases[0] = analogRandom.nextFloat() * params.analog->load();

        // The wheels may already be moved: the note starts bent, with no slide up to it.
        bendRatioNow = std::exp2 (params.wheels->bend.load() * params.wheels->bendRange.load() / 12.0f);
        modNow = params.wheels->modWheel.load();
        vibratoPhase = 0.0f;

        adsr.setSampleRate (getSampleRate());
        filterEnvelope.setSampleRate (getSampleRate());
        updateEnvelopes();
        adsr.noteOn();
        filterEnvelope.noteOn();

        // Start the filter at its current setting (no sweep from an old value).
        filter.reset();
        steepFilter.reset();
        ladder.reset();
        updateFilter (true);
        currentCutoffHz = -1.0f;
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
        {
            adsr.noteOff(); // let the release stage fade the note out
            filterEnvelope.noteOff();
        }
        else
        {
            adsr.reset();
            filterEnvelope.reset();
            clearCurrentNote();
        }
    }

    // Mono: moves this note to another key without restarting it. It slides there over Glide's time
    // (or jumps, at Glide 0), starting from wherever it is now, even half way through another slide.
    void glideTo (int midiNoteNumber)
    {
        glideOffset += (float) (targetNote - midiNoteNumber);
        startSlide();
        targetNote = midiNoteNumber;
        noteFrequency = juce::MidiMessage::getMidiNoteInHertz (midiNoteNumber);
        *params.lastNote = (float) midiNoteNumber;
        setKeyDown (true);
    }

    // The wheels are read from Wheels::State once per block (the processor keeps it up to date from MIDI
    // on every channel), so notes that start while a wheel is held come out right too.
    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& output, int startSample, int numSamples) override
    {
        if (! isVoiceActive())
            return;

        updateEnvelopes();
        updateFilter (false);
        const Wavetable& wavetable = **params.table;
        const float knobPosition = params.position->load();
        const float envAmount = params.fenvAmount->load();
        const int lfoShape = (int) params.lfoShape->load();
        const int lfoTarget = (int) params.lfoTarget->load();
        const float lfoAmount = params.lfoAmount->load();
        const bool restartLfo = params.lfoRetrigger->load() > 0.5f;
        const auto& clock = *params.lfoClock;
        const double sampleRate = getSampleRate();
        const float analog = params.analog->load();
        filter.setWarmth (analog);
        steepFilter.setWarmth (analog);
        ladder.setDrive (Circuits::ladderDrive (analog));
        const bool steep = params.filterSlope->load() > 0.5f;
        const float subLevel = params.sub->load() * maxSubLevel;

        // Pitch wheel and mod wheel. They move smoothly from where they were at the end of the last block
        // to where they are now, so a step in the wheel never clicks.
        const auto& wheels = *params.wheels;
        const float bendTarget = std::exp2 (wheels.bend.load() * wheels.bendRange.load() / 12.0f); // as a frequency ratio
        const float modTarget = wheels.modWheel.load();
        const int modWhat = (int) wheels.modTarget.load();
        const float bendStep = (bendTarget - bendRatioNow) / (float) numSamples;
        const float modStep = (modTarget - modNow) / (float) numSamples;
        const bool vibrato = modWhat == Wheels::vibrato && (modTarget > 0.0f || modNow > 0.0f);
        const float vibratoIncrement = Wheels::vibratoHz / (float) sampleRate;
        // Glide: this note's distance from its key (in semitones) shrinks evenly and lands exactly on the key after
        // the Glide time (see startSlide). Turning Glide to 0 ends any slide straight away.
        if (params.glide->load() <= 0.0f)
            glideOffset = 0.0f;

        const float highestWheelRatio = std::max (bendRatioNow, bendTarget)
                                      * (vibrato ? std::exp2 (std::max (modNow, modTarget) * Wheels::vibratoSemitones / 12.0f) : 1.0f)
                                      * (glideOffset > 0.0f ? std::exp2 (glideOffset / 12.0f) : 1.0f); // sliding down from higher

        // Unison: each copy is detuned and panned by its place in the spread (-1 = far left and flat,
        // +1 = far right and sharp). Equal-power panning keeps a centred copy at full level.
        const int copies = juce::jlimit (1, maxUnison, juce::roundToInt (params.unisonVoices->load()));
        const float detuneCents = params.unisonDetune->load() * maxDetuneCents;
        const float width = params.unisonWidth->load();
        const float copiesGain = 1.0f / std::sqrt ((float) copies);

        std::array<float, maxUnison> ratio {}, panLeft {}, panRight {};
        for (int k = 0; k < copies; ++k)
        {
            const float spread = copies > 1 ? 2.0f * (float) k / (float) (copies - 1) - 1.0f : 0.0f;
            ratio[(size_t) k] = std::exp2 (spread * detuneCents / 1200.0f);
            const float angle = (spread * width + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            panLeft[(size_t) k]  = std::cos (angle) * juce::MathConstants<float>::sqrt2 * copiesGain;
            panRight[(size_t) k] = std::sin (angle) * juce::MathConstants<float>::sqrt2 * copiesGain;
        }

        // Analog: each copy drifts on its own, on top of this note's fixed pitch offset.
        // The drift moves slowly, so updating it once per block is smooth enough.
        if (analog > 0.0f)
        {
            const float blockSeconds = (float) (numSamples / sampleRate);
            for (int k = 0; k < copies; ++k)
            {
                const float cents = analog * (Analog::maxDriftCents * drifts[(size_t) k].advance (blockSeconds, analogRandom)
                                              + Analog::maxNoteCents * notePitch);
                ratio[(size_t) k] *= std::exp2 (cents / 1200.0f);
            }
        }

        // The sharpest copy decides how many harmonics are safe, so none of them alias.
        const double highestRatio = (copies > 1 ? std::exp2 ((double) detuneCents / 1200.0) : 1.0)
                                  * std::exp2 ((double) Analog::maxPitchOffsetCents (analog) / 1200.0)
                                  * (double) highestWheelRatio;
        const float noteOctaves = analog * Analog::maxNoteOctaves * noteBrightness;
        const float noteGain = 1.0f + analog * Analog::maxNoteLevel * noteLevel;
        const int noteTableLevel = Wavetable::levelForFrequency (noteFrequency * highestRatio, sampleRate);
        const float phaseIncrement = (float) (noteFrequency / sampleRate);

        for (int i = 0; i < numSamples; ++i)
        {
            // The LFO either runs from this note's start, or follows the shared clock.
            lfoCycles = restartLfo ? noteLfoCycles
                                   : clock.cyclesAtBlockStart + (double) (startSample + i) * clock.cyclesPerSample;
            noteLfoCycles += clock.cyclesPerSample;

            bendRatioNow += bendStep;
            modNow += modStep;

            // The pitch wheel bends the note; the mod wheel (if it's set to Vibrato) swings it up and down.
            float pitchRatio = bendRatioNow;
            if (vibrato)
            {
                pitchRatio *= std::exp2 (std::sin (juce::MathConstants<float>::twoPi * vibratoPhase) * modNow
                                         * Wheels::vibratoSemitones / 12.0f);
                vibratoPhase += vibratoIncrement;
                if (vibratoPhase >= 1.0f)
                    vibratoPhase -= 1.0f;
            }

            if (glideOffset != 0.0f)
            {
                pitchRatio *= std::exp2 (glideOffset / 12.0f);
                glideOffset = std::abs (glideOffset) > std::abs (glideStep) ? glideOffset - glideStep : 0.0f;
            }

            const float lfo = lfoAmount > 0.0f ? Lfo::valueAt (lfoShape, lfoCycles, restartLfo ? randomSeed : 0u) * lfoAmount
                                               : 0.0f;

            // Filter: the knob setting, moved by the filter envelope and (if chosen) the LFO, in octaves.
            float octaves = filterEnvelope.getNextSample() * envAmount * Lfo::cutoffOctaves + noteOctaves;
            if (lfoTarget == Lfo::cutoff)
                octaves += lfo * Lfo::cutoffOctaves;
            if (modWhat == Wheels::brightness)
                octaves += modNow * Wheels::brightnessOctaves;

            const float knobCutoff = cutoffSmoother.getNextValue();
            const float cutoffHz = FilterMath::clampCutoff (octaves != 0.0f ? knobCutoff * std::exp2 (octaves) : knobCutoff,
                                                            getSampleRate());
            if (cutoffHz != currentCutoffHz)
            {
                if (useLadder)
                {
                    ladder.setCutoffFrequency (cutoffHz);
                }
                else
                {
                    filter.setCutoffFrequency (cutoffHz);
                    steepFilter.setCutoffFrequency (cutoffHz);
                }
                currentCutoffHz = cutoffHz;
            }

            // Oscillator
            const float basePosition = modWhat == Wheels::waveShape ? juce::jlimit (0.0f, 1.0f, knobPosition + modNow) : knobPosition;
            currentPosition = lfoTarget == Lfo::position ? juce::jlimit (0.0f, 1.0f, basePosition + lfo) : basePosition;

            float increment = phaseIncrement * pitchRatio;
            int tableLevel = noteTableLevel;
            if (lfoTarget == Lfo::pitch && lfo != 0.0f)
            {
                // A higher pitch needs fewer harmonics, so the band-limited level is chosen again.
                const double frequency = noteFrequency * (double) pitchRatio * std::exp2 ((double) (lfo * Lfo::pitchSemitones) / 12.0);
                increment = (float) (frequency / sampleRate);
                tableLevel = Wavetable::levelForFrequency (frequency * highestRatio, sampleRate);
            }

            float gain = level * 0.3f * noteGain;
            if (lfoTarget == Lfo::volume)
                gain *= 1.0f - 0.5f * (lfoAmount - lfo); // dips down from full volume, never above it

            float left = 0.0f, right = 0.0f;
            for (int k = 0; k < copies; ++k)
            {
                auto& phase = phases[(size_t) k];
                const float wave = wavetable.getSample (phase, currentPosition, tableLevel);
                left  += wave * panLeft[(size_t) k];
                right += wave * panRight[(size_t) k];

                phase += increment * ratio[(size_t) k];
                if (phase >= 1.0f)
                    phase -= 1.0f;
            }

            // Sub: a pure sine an octave below, the same in both speakers. It follows the note's pitch exactly
            // (bends, slides, vibrato), so it always sits right under it.
            if (subLevel > 0.0f)
            {
                const float subWave = std::sin (juce::MathConstants<float>::twoPi * subPhase) * subLevel;
                left += subWave;
                right += subWave;
            }
            subPhase += increment * 0.5f;
            if (subPhase >= 1.0f)
                subPhase -= 1.0f;

            const float envelope = adsr.getNextSample() * filterGain * gain;
            if (useLadder)
            {
                left = ladder.processSample (0, left) * envelope;
                right = copies > 1 ? ladder.processSample (1, right) * envelope : left;
            }
            else
            {
                left = filter.processSample (0, left);
                if (steep)
                    left = steepFilter.processSample (0, left);
                left *= envelope;
                if (copies > 1)
                    right = (steep ? steepFilter.processSample (1, filter.processSample (1, right)) : filter.processSample (1, right)) * envelope;
                else
                    right = left; // one copy is centred: both sides match
            }

            if (output.getNumChannels() >= 2)
            {
                output.addSample (0, startSample + i, left);
                output.addSample (1, startSample + i, right);
            }
            else
            {
                output.addSample (0, startSample + i, 0.5f * (left + right));
            }

            if (! adsr.isActive())
            {
                filterEnvelope.reset();
                clearCurrentNote(); // the note has fully faded out, so free this voice
                break;
            }
        }

        // Land exactly on the wheels' positions, so rounding never builds up over a long note.
        bendRatioNow = bendTarget;
        modNow = modTarget;
    }

    // What this voice is doing right now, for the live displays.
    std::uint64_t getStartOrder() const noexcept  { return startOrder; }
    float getCurrentCutoff() const noexcept       { return currentCutoffHz; }
    float getCurrentPosition() const noexcept     { return currentPosition; }
    double getLfoCycles() const noexcept          { return lfoCycles; }

private:
    void updateEnvelopes()
    {
        // Analog: each note's envelopes run a little faster or slower.
        const float stretch = 1.0f + params.analog->load() * Analog::maxNoteTiming * noteTiming;
        adsr.setParameters ({ params.attack->load() * stretch, params.decay->load() * stretch,
                              params.sustain->load(), params.release->load() * stretch });
        filterEnvelope.setParameters ({ params.fenvAttack->load() * stretch, params.fenvDecay->load() * stretch,
                                        params.fenvSustain->load(), params.fenvRelease->load() * stretch });
    }

    // Reads the filter knobs. jumpToTarget skips the glide (used when a note starts).
    void updateFilter (bool jumpToTarget)
    {
        const int type = (int) params.filterType->load();
        const float q = FilterMath::resonanceToQ (params.resonance->load());
        const float cutoff = params.cutoff->load();

        // Switching circuits during a note: the one taking over starts fresh at the current cutoff, so it doesn't
        // pick up from wherever it was left long ago.
        const int circuitNow = juce::jlimit (0, 2, (int) params.circuit->load());
        if ((circuitNow != Circuits::clean) != useLadder || (useLadder && circuitNow != ladder.getModel()))
        {
            useLadder = circuitNow != Circuits::clean;
            filter.reset();
            steepFilter.reset();
            ladder.setModel (useLadder ? circuitNow : Circuits::ladder);
            ladder.reset();
            currentCutoffHz = -1.0f;
        }
        ladder.setType (type);
        ladder.setSteep (params.filterSlope->load() > 0.5f);
        ladder.setEmphasis (params.resonance->load());

        filter.setType (type);
        filter.setResonance (q);
        steepFilter.setType (type);
        steepFilter.setResonance (FilterMath::resonanceToQ (0.0f)); // the second pass is plain, so Emphasis isn't doubled

        // JUCE's band-pass gets louder as Q rises; scaling by 1/Q keeps its peak at 0 dB.
        // (The ladder sets its own levels.)
        filterGain = type == FilterMath::bandPass && ! useLadder ? 1.0f / q : 1.0f;

        if (jumpToTarget)
            cutoffSmoother.setCurrentAndTargetValue (cutoff);
        else
            cutoffSmoother.setTargetValue (cutoff);
    }

    // Shared by all voices: counts notes, so the newest one can be found and each gets its own random steps.
    static inline std::atomic<std::uint64_t> startCounter { 0 };
    static inline std::atomic<std::uint32_t> noteCounter { 0 };

    VoiceParams params;
    juce::ADSR adsr, filterEnvelope;
    Analog::WarmFilter filter;
    Analog::WarmFilter steepFilter; // the second pass when the Slope is steep
    Circuits::Ladder ladder;        // used instead of the two above when the Circuit is Ladder or Diode
    bool useLadder = false;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> cutoffSmoother { 20000.0f };

    double noteFrequency = 440.0;
    std::array<float, maxUnison> phases {}; // one per unison copy
    float level = 0.0f;
    float filterGain = 1.0f;

    double noteLfoCycles = 0.0, lfoCycles = 0.0;
    std::uint32_t randomSeed = 0;
    std::uint64_t startOrder = 0;
    float currentCutoffHz = -1.0f;
    float currentPosition = 0.0f;

    // Where the pitch wheel (as a frequency ratio) and the mod wheel were at the end of the last block, and the vibrato's cycle.
    float bendRatioNow = 1.0f, modNow = 0.0f, vibratoPhase = 0.0f;

    // Glide: the key this note is heading for, how far (in semitones) it still is from it, and how much closer
    // it gets each sample.
    int targetNote = 0;
    float glideOffset = 0.0f, glideStep = 0.0f;
    float subPhase = 0.0f; // the sub's place in its cycle

    // A slide from where the note is now to its key, taking Glide's time (or no time, at Glide 0).
    void startSlide()
    {
        const float samples = params.glide->load() * (float) getSampleRate();
        if (samples < 1.0f)
            glideOffset = 0.0f;
        glideStep = samples >= 1.0f ? glideOffset / samples : 0.0f;
    }

    // Analog: this note's differences (-1..1 each) and one slow drift per unison copy.
    juce::Random analogRandom;
    float notePitch = 0.0f, noteBrightness = 0.0f, noteLevel = 0.0f, noteTiming = 0.0f;
    std::array<Analog::Drift, maxUnison> drifts;
};
