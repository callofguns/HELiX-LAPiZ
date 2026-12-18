#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Lfo.h"

// The effects after the synth, always in this order:
//   Distortion -> Chorus -> Phaser -> Delay -> Reverb (with Shimmer) -> Tape -> Half Time
// Each one has an on/off switch and is skipped completely when off. Tape comes after the others, as if
// the whole sound (reverb and all) were recorded to tape, and Half Time slows all of it down together.
namespace Effects
{
    // Pointers to the knob values, read once per audio block.
    struct Params
    {
        std::atomic<float>* distOn = nullptr;
        std::atomic<float>* distDrive = nullptr;
        std::atomic<float>* distTone = nullptr;
        std::atomic<float>* distMix = nullptr;

        std::atomic<float>* chorusOn = nullptr;
        std::atomic<float>* chorusRate = nullptr;
        std::atomic<float>* chorusDepth = nullptr;
        std::atomic<float>* chorusMix = nullptr;

        std::atomic<float>* delayOn = nullptr;
        std::atomic<float>* delayDivision = nullptr;
        std::atomic<float>* delayFeedback = nullptr;
        std::atomic<float>* delayMix = nullptr;

        std::atomic<float>* reverbOn = nullptr;
        std::atomic<float>* reverbSize = nullptr;
        std::atomic<float>* reverbDamping = nullptr;
        std::atomic<float>* reverbMix = nullptr;

        std::atomic<float>* tapeOn = nullptr;
        std::atomic<float>* tapeWarmth = nullptr;
        std::atomic<float>* tapeWobble = nullptr;
        std::atomic<float>* tapeHiss = nullptr;

        std::atomic<float>* halfTimeOn = nullptr;
        std::atomic<float>* halfTimeLength = nullptr;

        std::atomic<float>* distCircuit = nullptr; // Soft or Overdrive (distortionCircuits)

        std::atomic<float>* phaserOn = nullptr;
        std::atomic<float>* phaserRate = nullptr;
        std::atomic<float>* phaserDepth = nullptr;
        std::atomic<float>* phaserMix = nullptr;

        std::atomic<float>* reverbShimmer = nullptr; // 0 = the plain reverb
    };

    // Phaser: the middle of its sweep, and how much it feeds back (more Depth also feeds back more, for a stronger swirl).
    inline constexpr float phaserCentreHz = 1300.0f;
    inline constexpr float phaserMinFeedback = 0.25f, phaserMaxFeedback = 0.7f;

    // Shimmer: the reverb's tail is copied an octave up and fed back into the reverb, so each pass rings higher.
    inline constexpr int shimmerChunk = 64;              // the reverb runs in chunks this long while Shimmer is up
    inline constexpr double shimmerWindowSeconds = 0.06; // the octave-up shifter's window
    inline constexpr float shimmerMaxFeedback = 0.55f;   // how much of the tail goes round again at Shimmer 100 %

    // The distortion's circuits. Soft rounds the whole sound off evenly. Overdrive works like the classic green
    // overdrive pedals: the lows pass through clean while the mids above them are boosted into a pair of clipping
    // diodes, so it growls in the middle and keeps its weight.
    enum DistortionCircuit { softClip = 0, overdrive = 1 };
    inline const juce::StringArray distortionCircuitNames { "Soft", "Overdrive" };
    inline constexpr float overdriveSplitHz = 720.0f; // below this the sound passes the clipping diodes by

    // Half Time: how long each slowed-down stretch is, in beats. Same order as the Length buttons.
    static constexpr std::array<const char*, 3> halfTimeLengthNames { "1/4", "1/2", "1 bar" };
    static constexpr std::array<double, 3> halfTimeLengthBeats { 1.0, 2.0, 4.0 };
    inline constexpr int defaultHalfTimeLength = 1;   // 1/2
    inline constexpr double halfTimeMaxSeconds = 6.0; // a bar at 40 BPM; slower songs use shorter stretches
    inline constexpr double halfTimeFadeSeconds = 0.008; // the crossfade where one stretch hands over to the next

    // Tape: how far each knob goes when turned all the way up.
    inline constexpr float tapeMaxDriveGain = 4.5f;     // Warmth: how hard the tape is pushed into soft saturation
    inline constexpr float tapeBumpGain = 0.3f;         // Warmth: extra low end around 100 Hz (about +2 dB)
    inline constexpr float tapeBrightHz = 18000.0f;     // Warmth 0: where the tape's top end starts to roll off...
    inline constexpr float tapeDullRatio = 0.38f;       // ...and Warmth 100 %: 18 kHz * 0.38 = about 6.8 kHz
    inline constexpr double tapeWobbleSeconds = 0.0016; // Wobble: the furthest the tape speed swings the sound (wow and flutter)
    inline constexpr float tapeHissLevel = 0.0025f;     // Hiss at 100 %: about -52 dB (before the Volume knob)

    inline constexpr float maxDriveDb = 36.0f;
    inline constexpr double maxDelaySeconds = 4.0;
    inline constexpr int defaultDelayDivision = 9; // 1/8 D

    // Distortion's Tone knob (0..1) as a low-pass cutoff in Hz: 800 Hz to 20 kHz.
    inline float toneToHz (float tone) { return 800.0f * std::pow (25.0f, tone); }

    class Chain
    {
    public:
        void prepare (double newSampleRate, int maxBlockSize)
        {
            sampleRate = newSampleRate;
            const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlockSize, 2 };

            oversampling.initProcessing ((size_t) maxBlockSize);
            toneFilter.prepare (spec);
            toneFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);

            const int chorusSize = (int) ((chorusCentreMs + chorusDepthMs) * 0.001 * sampleRate) + 4;
            for (auto& line : chorusLines)
                line.assign ((size_t) chorusSize, 0.0f);
            chorusWrite = 0;

            const int delaySize = (int) (maxDelaySeconds * sampleRate) + 4;
            for (auto& line : delayLines)
                line.assign ((size_t) delaySize, 0.0f);
            delayWrite = 0;
            delayTime.reset (sampleRate, 0.08); // glides to a new time instead of clicking

            reverb.prepare (spec);
            dryCopy.setSize (2, maxBlockSize);

            phaser.prepare (spec);
            shimmerInput.setSize (2, maxBlockSize);
            shimmerWindow = juce::jmax (64, (int) (shimmerWindowSeconds * sampleRate));
            shimmerLine.assign ((size_t) (shimmerWindow + 2 * shimmerChunk + 8), 0.0f);
            // The feedback's filters: a low cut at 250 Hz (no rumble builds up) and a high cut at 9 kHz (no fizz).
            shimmerLowCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 250.0f / (float) sampleRate);
            shimmerHighCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (9000.0f, (float) sampleRate * 0.4f)
                                                / (float) sampleRate);

            tapeOversampling.initProcessing ((size_t) maxBlockSize);
            const int tapeSize = (int) (2.0 * tapeWobbleSeconds * sampleRate) + 8;
            for (auto& line : tapeLines)
                line.assign ((size_t) tapeSize, 0.0f);
            tapeWobbleAmount.reset (sampleRate, 0.05); // turning Wobble glides, so the pitch doesn't jump

            const int halfTimeSize = (int) (halfTimeMaxSeconds * sampleRate) + 8;
            for (auto& line : halfTimeLines)
                line.assign ((size_t) halfTimeSize, 0.0f);
            halfTimeWet.reset (sampleRate, 0.01); // switching on or off fades over 10 ms, so it doesn't click
            reset();
        }

        void reset()
        {
            oversampling.reset();
            toneFilter.reset();
            overdriveLow = {};
            for (auto& line : chorusLines)
                std::fill (line.begin(), line.end(), 0.0f);
            chorusPhase = 0.0;
            for (auto& line : delayLines)
                std::fill (line.begin(), line.end(), 0.0f);
            reverb.reset();
            delayTimeSet = false;
            phaser.reset();
            phaserWasOn = false;
            std::fill (shimmerLine.begin(), shimmerLine.end(), 0.0f);
            shimmerWrite = 0;
            shimmerPhase = 0.0f;
            shimmerLow = shimmerHigh = 0.0f;

            tapeOversampling.reset();
            for (auto& line : tapeLines)
                std::fill (line.begin(), line.end(), 0.0f);
            tapeWrite = 0;
            tapeWowPhase = { 0.0, 0.0, 0.0, 0.0 };
            tapeWobbleAmount.setCurrentAndTargetValue (0.0f);
            tapeBump = { 0.0f, 0.0f };
            tapeTone = { 0.0f, 0.0f };
            hissState = { 0x9E3779B9u, 0x7F4A7C15u };
            hissPrevious = { 0.0f, 0.0f };

            for (auto& line : halfTimeLines)
                std::fill (line.begin(), line.end(), 0.0f);
            halfTimeWrite = 0;
            halfTimeStart = halfTimeElapsed = 0.0;
            halfTimeFade = 1.0f;
            halfTimeWet.setCurrentAndTargetValue (0.0f);
        }

        // Latency added by the distortion's oversampling (it runs at 4x the sample rate so it doesn't alias).
        int getLatencySamples() const { return juce::roundToInt (oversampling.getLatencyInSamples()); }

        // songBeats: where the song is, in beats, at the start of this block, or -1 when the song isn't playing.
        void process (juce::AudioBuffer<float>& buffer, const Params& p, double bpm, double songBeats = -1.0)
        {
            if (buffer.getNumChannels() < 2)
                return; // the effects are stereo; a mono output plays the dry synth

            const int numSamples = buffer.getNumSamples();
            if (p.distOn->load() > 0.5f)   distort (buffer, p);
            if (p.chorusOn->load() > 0.5f) chorusBlock (buffer, p);
            if (p.phaserOn != nullptr && p.phaserOn->load() > 0.5f) phaserBlock (buffer, p);
            else                                                    phaserWasOn = false;
            if (p.delayOn->load() > 0.5f)  delayBlock (buffer, p, bpm, numSamples);
            else                           delayTimeSet = false;
            if (p.reverbOn->load() > 0.5f) reverbBlock (buffer, p);
            if (p.tapeOn->load() > 0.5f)   tapeBlock (buffer, p);
            else                           tapeWobbleAmount.setCurrentAndTargetValue (0.0f);
            halfTimeBlock (buffer, p, bpm, songBeats);
        }

    private:
        void distort (juce::AudioBuffer<float>& buffer, const Params& p)
        {
            const int numSamples = buffer.getNumSamples();
            const float mix = p.distMix->load();
            const float drive = juce::Decibels::decibelsToGain (p.distDrive->load() * maxDriveDb);
            const float makeUp = 0.3f / std::tanh (drive * 0.3f); // a typical note level comes out about as loud as it went in
            const bool pedal = p.distCircuit != nullptr && (int) p.distCircuit->load() == overdrive;

            for (int c = 0; c < 2; ++c)
                dryCopy.copyFrom (c, 0, buffer, c, 0, numSamples);

            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) numSamples);
            auto up = oversampling.processSamplesUp (block);
            if (pedal)
            {
                // The lows (a one-pole split at 720 Hz) go straight through; the rest is driven into the diodes,
                // whose knee is softer than tanh. The make-up keeps a typical level about where it went in.
                const float split = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * overdriveSplitHz / (float) (sampleRate * 4.0));
                const float diodeMakeUp = 0.3f / diodeClip (drive * 0.3f);
                for (size_t c = 0; c < up.getNumChannels(); ++c)
                {
                    auto* data = up.getChannelPointer (c);
                    float& low = overdriveLow[c];
                    for (size_t i = 0; i < up.getNumSamples(); ++i)
                    {
                        low += split * (data[i] - low);
                        data[i] = low + diodeClip ((data[i] - low) * drive) * diodeMakeUp;
                    }
                }
            }
            else
            {
                for (size_t c = 0; c < up.getNumChannels(); ++c)
                {
                    auto* data = up.getChannelPointer (c);
                    for (size_t i = 0; i < up.getNumSamples(); ++i)
                        data[i] = std::tanh (data[i] * drive) * makeUp;
                }
            }
            oversampling.processSamplesDown (block);

            toneFilter.setCutoffFrequency (juce::jmin (toneToHz (p.distTone->load()), (float) (sampleRate * 0.45)));
            juce::dsp::ProcessContextReplacing<float> context (block);
            toneFilter.process (context);

            // The dry copy is a few samples early (the oversampling delays the wet one), which is fine for a blend.
            for (int c = 0; c < 2; ++c)
            {
                buffer.applyGain (c, 0, numSamples, mix);
                buffer.addFrom (c, 0, dryCopy, c, 0, numSamples, 1.0f - mix);
            }
        }

        // A pair of clipping diodes: like tanh near zero, but it bends over more gently and never quite flattens.
        static float diodeClip (float x) { return std::copysign (1.0f - std::exp (-std::abs (x)), x); }

        // A short delay whose length sways up and down, blended with the dry sound. The left and right
        // sides sway a quarter-cycle apart, which is what makes the chorus sound wide.
        void chorusBlock (juce::AudioBuffer<float>& buffer, const Params& p)
        {
            const double increment = p.chorusRate->load() / sampleRate;
            const float depthSamples = p.chorusDepth->load() * (float) (chorusDepthMs * 0.001 * sampleRate);
            const float centreSamples = (float) (chorusCentreMs * 0.001 * sampleRate);
            const float mix = p.chorusMix->load();
            const int size = (int) chorusLines[0].size();

            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                for (int c = 0; c < 2; ++c)
                {
                    auto* data = buffer.getWritePointer (c);
                    auto& line = chorusLines[c];
                    line[(size_t) chorusWrite] = data[i];

                    const double lfoPhase = chorusPhase + (c == 1 ? 0.25 : 0.0);
                    const float sway = (float) std::sin (juce::MathConstants<double>::twoPi * lfoPhase);
                    float readPos = (float) chorusWrite - (centreSamples + depthSamples * sway);
                    if (readPos < 0.0f)
                        readPos += (float) size;

                    // A position just below 0 plus the size can round up to exactly the size, one past the end.
                    const int i0 = juce::jmin ((int) readPos, size - 1);
                    const int i1 = (i0 + 1) % size;
                    const float frac = readPos - (float) i0;
                    const float wet = line[(size_t) i0] + frac * (line[(size_t) i1] - line[(size_t) i0]);
                    data[i] = data[i] * (1.0f - 0.5f * mix) + wet * 0.5f * mix; // 100 % is the classic half-and-half blend
                }

                chorusWrite = (chorusWrite + 1) % size;
                chorusPhase += increment;
                if (chorusPhase >= 1.0)
                    chorusPhase -= 1.0;
            }
        }

        // A ping-pong delay: the echoes bounce between the left and right speakers.
        void delayBlock (juce::AudioBuffer<float>& buffer, const Params& p, double bpm, int numSamples)
        {
            const int division = juce::jlimit (0, (int) Lfo::divisions.size() - 1, juce::roundToInt (p.delayDivision->load()));
            const double seconds = juce::jmin (maxDelaySeconds, Lfo::divisions[(size_t) division].beats * 60.0 / bpm);
            const float targetSamples = (float) (seconds * sampleRate);

            if (! delayTimeSet)
            {
                delayTime.setCurrentAndTargetValue (targetSamples);
                delayTimeSet = true;
            }
            delayTime.setTargetValue (targetSamples);

            const float feedback = p.delayFeedback->load();
            const float mix = p.delayMix->load();
            const int size = (int) delayLines[0].size();
            auto* left = buffer.getWritePointer (0);
            auto* right = buffer.getWritePointer (1);

            for (int i = 0; i < numSamples; ++i)
            {
                const float delay = delayTime.getNextValue();
                float readPos = (float) delayWrite - delay;
                if (readPos < 0.0f)
                    readPos += (float) size;

                const int i0 = juce::jmin ((int) readPos, size - 1); // can round up to exactly the size, as in the chorus
                const int i1 = (i0 + 1) % size;
                const float frac = readPos - (float) i0;
                const float echoL = delayLines[0][(size_t) i0] + frac * (delayLines[0][(size_t) i1] - delayLines[0][(size_t) i0]);
                const float echoR = delayLines[1][(size_t) i0] + frac * (delayLines[1][(size_t) i1] - delayLines[1][(size_t) i0]);

                // The input goes into the left line; each echo crosses to the other side.
                delayLines[0][(size_t) delayWrite] = 0.5f * (left[i] + right[i]) + feedback * echoR;
                delayLines[1][(size_t) delayWrite] = feedback * echoL;
                delayWrite = (delayWrite + 1) % size;

                left[i] += mix * echoL;
                right[i] += mix * echoR;
            }
        }

        void reverbBlock (juce::AudioBuffer<float>& buffer, const Params& p)
        {
            juce::dsp::Reverb::Parameters settings;
            settings.roomSize = p.reverbSize->load();
            settings.damping = p.reverbDamping->load();
            settings.wetLevel = p.reverbMix->load() * 0.5f;
            settings.dryLevel = 1.0f;
            settings.width = 1.0f;
            reverb.setParameters (settings);

            const float shimmer = p.reverbShimmer != nullptr ? p.reverbShimmer->load() : 0.0f;
            if (shimmer <= 0.0f || buffer.getNumSamples() > shimmerInput.getNumSamples())
            {
                juce::dsp::AudioBlock<float> block (buffer);
                reverb.process (juce::dsp::ProcessContextReplacing<float> (block));
                return;
            }

            // Shimmer. The reverb runs exactly as above, a short chunk at a time, with an octave-up copy of its own
            // tail added to what goes in. The reverb passes what goes in through at double level (that's how it
            // keeps the clean sound at full volume), so the copy's share is taken back out of the clean sound after.
            // Without that, the reverb is the same as with Shimmer at 0, so turning it up never jumps.
            const int numSamples = buffer.getNumSamples();
            const float feedback = shimmer * shimmerMaxFeedback / juce::jmax (0.05f, settings.wetLevel * 2.0f);
            auto* left = buffer.getWritePointer (0);
            auto* right = buffer.getWritePointer (1);
            auto* inLeft = shimmerInput.getWritePointer (0);
            auto* inRight = shimmerInput.getWritePointer (1);
            const int lineSize = (int) shimmerLine.size();

            for (int start = 0; start < numSamples; start += shimmerChunk)
            {
                const int length = juce::jmin (shimmerChunk, numSamples - start);
                std::array<float, shimmerChunk> added {};

                for (int j = 0; j < length; ++j)
                {
                    added[(size_t) j] = feedback * shimmerShifted (j, lineSize);
                    inLeft[start + j] = left[start + j] + added[(size_t) j];
                    inRight[start + j] = right[start + j] + added[(size_t) j];
                }

                juce::dsp::AudioBlock<float> chunk (shimmerInput);
                auto part = chunk.getSubBlock ((size_t) start, (size_t) length);
                reverb.process (juce::dsp::ProcessContextReplacing<float> (part));

                for (int j = 0; j < length; ++j)
                {
                    const int i = start + j;
                    const float dryLeft = left[i], dryRight = right[i];
                    left[i] = inLeft[i] - 2.0f * added[(size_t) j];
                    right[i] = inRight[i] - 2.0f * added[(size_t) j];

                    // The tail alone (what the reverb added), into the shifter's line through its filters.
                    float tail = 0.5f * ((left[i] - 2.0f * dryLeft) + (right[i] - 2.0f * dryRight));
                    shimmerHigh += shimmerHighCoeff * (tail - shimmerHigh);
                    shimmerLow += shimmerLowCoeff * (shimmerHigh - shimmerLow);
                    tail = std::tanh (shimmerHigh - shimmerLow);
                    shimmerLine[(size_t) shimmerWrite] = tail;
                    shimmerWrite = (shimmerWrite + 1) % lineSize;
                }
            }
        }

        // The octave-up shifter: two read heads sweep through the tail at twice its speed, each fading in and out
        // (a Hann window) while the other takes over, so the jumps back are never heard. Both stay at least one chunk
        // behind the write head, so they only read what the reverb has already made. j: the sample in this chunk.
        float shimmerShifted (int j, int lineSize)
        {
            float out = 0.0f;
            for (int head = 0; head < 2; ++head)
            {
                float phase = shimmerPhase + 0.5f * (float) head;
                if (phase >= 1.0f)
                    phase -= 1.0f;
                const float delay = (float) shimmerChunk + (float) shimmerWindow * (1.0f - phase);
                float readAt = (float) (shimmerWrite + j) - delay;
                while (readAt < 0.0f)
                    readAt += (float) lineSize;
                const int a = (int) readAt % lineSize;
                const int b = (a + 1) % lineSize;
                const float frac = readAt - std::floor (readAt);
                const float sample = shimmerLine[(size_t) a] + frac * (shimmerLine[(size_t) b] - shimmerLine[(size_t) a]);
                const float window = std::sin (juce::MathConstants<float>::pi * phase);
                out += sample * window * window;
            }
            shimmerPhase += 1.0f / (float) shimmerWindow;
            if (shimmerPhase >= 1.0f)
                shimmerPhase -= 1.0f;
            return out;
        }

        // Phaser: JUCE's six-stage phaser, swept by its own slow LFO.
        void phaserBlock (juce::AudioBuffer<float>& buffer, const Params& p)
        {
            if (! phaserWasOn)
                phaser.reset(); // starts clean, with nothing left over from the last time it was on
            phaserWasOn = true;

            const float depth = p.phaserDepth->load();
            phaser.setRate (p.phaserRate->load());
            phaser.setDepth (depth);
            phaser.setCentreFrequency (phaserCentreHz);
            phaser.setFeedback (phaserMinFeedback + depth * (phaserMaxFeedback - phaserMinFeedback));
            phaser.setMix (p.phaserMix->load());

            juce::dsp::AudioBlock<float> block (buffer);
            phaser.process (juce::dsp::ProcessContextReplacing<float> (block));
        }

        // Tape, in the order the sound meets it: the tape's speed swaying (wow and flutter), then the tape
        // itself, pushed into soft saturation, with a little extra low end and a softer top, then hiss.
        void tapeBlock (juce::AudioBuffer<float>& buffer, const Params& p)
        {
            const int numSamples = buffer.getNumSamples();
            const float warmth = p.tapeWarmth->load();
            const float hiss = p.tapeHiss->load() * tapeHissLevel;
            tapeWobbleAmount.setTargetValue (p.tapeWobble->load());

            auto* left = buffer.getWritePointer (0);
            auto* right = buffer.getWritePointer (1);

            // Wow and flutter: the sound is read from a short delay whose length sways up and down, which
            // moves the pitch a little. Slow sways (wow) and quick ones (flutter) are mixed from sine waves
            // that never line up, so it wanders instead of repeating. Both channels sway together, like one tape.
            // At Wobble 0 the delay is 0, so the sound passes straight through.
            static constexpr double rates[4]  = { 0.43, 0.71, 6.3, 9.1 };               // Hz
            static constexpr double depths[4] = { 0.0011, 0.00045, 0.00003, 0.000014 }; // seconds; adds up to tapeWobbleSeconds
            const int size = (int) tapeLines[0].size();

            for (int i = 0; i < numSamples; ++i)
            {
                const float amount = tapeWobbleAmount.getNextValue();
                double sway = 0.0;
                for (int k = 0; k < 4; ++k)
                {
                    sway += depths[k] * std::sin (juce::MathConstants<double>::twoPi * tapeWowPhase[(size_t) k]);
                    tapeWowPhase[(size_t) k] += rates[k] / sampleRate;
                    if (tapeWowPhase[(size_t) k] >= 1.0)
                        tapeWowPhase[(size_t) k] -= 1.0;
                }

                tapeLines[0][(size_t) tapeWrite] = left[i];
                tapeLines[1][(size_t) tapeWrite] = right[i];

                const float delay = amount * (float) ((tapeWobbleSeconds + sway) * sampleRate);
                float readPos = (float) tapeWrite - delay;
                if (readPos < 0.0f)
                    readPos += (float) size;

                const int i0 = juce::jmin ((int) readPos, size - 1);
                const int i1 = (i0 + 1) % size;
                const float frac = readPos - (float) i0;
                left[i]  = tapeLines[0][(size_t) i0] + frac * (tapeLines[0][(size_t) i1] - tapeLines[0][(size_t) i0]);
                right[i] = tapeLines[1][(size_t) i0] + frac * (tapeLines[1][(size_t) i1] - tapeLines[1][(size_t) i0]);
                tapeWrite = (tapeWrite + 1) % size;
            }

            // Saturation: peaks are rounded off, so loud notes squash gently. It runs at twice the sample rate so
            // the extra harmonics don't alias. The level is matched for a typical note, so Warmth changes the tone,
            // not the volume.
            const float drive = 0.03f + warmth * tapeMaxDriveGain; // barely there at 0, so it stays clean
            const float makeUp = 0.25f / std::tanh (0.25f * drive);
            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) numSamples);
            auto up = tapeOversampling.processSamplesUp (block);
            for (size_t c = 0; c < up.getNumChannels(); ++c)
            {
                auto* data = up.getChannelPointer (c);
                for (size_t i = 0; i < up.getNumSamples(); ++i)
                    data[i] = std::tanh (data[i] * drive) * makeUp;
            }
            tapeOversampling.processSamplesDown (block);

            // The tape's tone: a little extra low end ("head bump") and a softer top that gets darker with Warmth.
            const float toneHz = juce::jmin (tapeBrightHz * std::pow (tapeDullRatio, warmth), (float) (sampleRate * 0.45));
            const float toneCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * toneHz / (float) sampleRate);
            const float bumpCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 100.0f / (float) sampleRate);
            const float bump = tapeBumpGain * warmth;
            const float levelTrim = 1.0f / (1.0f + 0.22f * warmth); // the rounded peaks and the low end add a little level back

            for (int c = 0; c < 2; ++c)
            {
                auto* data = buffer.getWritePointer (c);
                auto& low = tapeBump[(size_t) c];
                auto& top = tapeTone[(size_t) c];
                auto& noise = hissState[(size_t) c];
                auto& previous = hissPrevious[(size_t) c];

                for (int i = 0; i < numSamples; ++i)
                {
                    low += bumpCoeff * (data[i] - low);
                    float y = (data[i] + bump * low) * levelTrim;
                    top += toneCoeff * (y - top);
                    y = top;

                    // Hiss: random noise with the low end taken out, like tape noise. Each side has its own.
                    if (hiss > 0.0f)
                    {
                        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5; // a quick random number generator
                        const float white = (float) (noise >> 8) / (float) (1u << 23) - 1.0f;
                        y += hiss * 0.5f * (white - previous);
                        previous = white;
                    }
                    data[i] = y;
                }
            }
        }

        // Half Time: plays everything at half speed, so it sounds an octave lower and twice as slow, while staying
        // in time with the song. The sound is cut into stretches (Length: 1/4, 1/2 or a bar). Each stretch plays
        // the first half of what came in during it, slowed to fill the whole stretch; the second half is skipped.
        // While the song plays, the stretches line up with its beats. Each one fades into the next over 8 ms.
        // The sound is always recorded (even while off), so switching on mid-song has the past ready to play.
        void halfTimeBlock (juce::AudioBuffer<float>& buffer, const Params& p, double bpm, double songBeats)
        {
            const int numSamples = buffer.getNumSamples();
            const int size = (int) halfTimeLines[0].size();
            const int lengthIndex = juce::jlimit (0, (int) halfTimeLengthBeats.size() - 1, juce::roundToInt (p.halfTimeLength->load()));
            const double beats = halfTimeLengthBeats[(size_t) lengthIndex];
            const double secondsPerBeat = 60.0 / juce::jmax (1.0, bpm);
            const double stretch = juce::jmin (beats * secondsPerBeat, halfTimeMaxSeconds) * sampleRate; // in samples
            const float fadeStep = 1.0f / (float) juce::jmax (1.0, halfTimeFadeSeconds * sampleRate);
            halfTimeWet.setTargetValue (p.halfTimeOn->load() > 0.5f ? 1.0f : 0.0f);

            // While the song plays, line the stretches up with its beats (and follow it when it jumps).
            if (songBeats >= 0.0 && stretch < halfTimeMaxSeconds * sampleRate)
            {
                const double into = std::fmod (songBeats, beats) * secondsPerBeat * sampleRate;
                if (std::abs (into - halfTimeElapsed) > 64.0)
                    startStretch ((double) halfTimeWrite - into, into);
            }

            const bool listening = halfTimeWet.isSmoothing() || halfTimeWet.getTargetValue() > 0.0f;
            for (int i = 0; i < numSamples; ++i)
            {
                for (int c = 0; c < 2; ++c)
                    halfTimeLines[c][(size_t) halfTimeWrite] = buffer.getSample (c, i);

                if (halfTimeElapsed >= stretch)
                    startStretch ((double) halfTimeWrite, 0.0);

                if (listening)
                {
                    const float wet = halfTimeWet.getNextValue();
                    const double now = halfTimeStart + halfTimeElapsed * 0.5;
                    const double before = halfTimeOldStart + halfTimeOldElapsed * 0.5;
                    for (int c = 0; c < 2; ++c)
                    {
                        float slowed = readHalfTime (c, now, size);
                        if (halfTimeFade < 1.0f)
                            slowed = slowed * halfTimeFade + readHalfTime (c, before, size) * (1.0f - halfTimeFade);
                        const float dry = buffer.getSample (c, i);
                        buffer.setSample (c, i, dry + wet * (slowed - dry));
                    }
                }

                halfTimeElapsed += 1.0;
                halfTimeOldElapsed += 1.0;
                halfTimeFade = juce::jmin (1.0f, halfTimeFade + fadeStep);
                halfTimeWrite = (halfTimeWrite + 1) % size;
            }
        }

        // A new stretch starts reading from `start` (a position in the recording), `elapsed` samples in.
        // The one before keeps playing underneath for the crossfade.
        void startStretch (double start, double elapsed)
        {
            halfTimeOldStart = halfTimeStart;
            halfTimeOldElapsed = halfTimeElapsed;
            halfTimeStart = start;
            halfTimeElapsed = elapsed;
            halfTimeFade = 0.0f;
        }

        float readHalfTime (int channel, double position, int size) const
        {
            position = std::fmod (position, (double) size);
            if (position < 0.0)
                position += (double) size;
            const int i0 = juce::jmin ((int) position, size - 1);
            const int i1 = (i0 + 1) % size;
            const float frac = (float) (position - (double) i0);
            const auto& line = halfTimeLines[channel];
            return line[(size_t) i0] + frac * (line[(size_t) i1] - line[(size_t) i0]);
        }

        double sampleRate = 44100.0;
        juce::AudioBuffer<float> dryCopy;
        std::array<float, 2> overdriveLow {};

        juce::dsp::Oversampling<float> oversampling { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
        juce::dsp::StateVariableTPTFilter<float> toneFilter;

        static constexpr double chorusCentreMs = 7.0, chorusDepthMs = 5.0;
        std::vector<float> chorusLines[2];
        int chorusWrite = 0;
        double chorusPhase = 0.0;

        std::vector<float> delayLines[2];
        int delayWrite = 0;
        juce::SmoothedValue<float> delayTime;
        bool delayTimeSet = false;

        juce::dsp::Reverb reverb;

        // Phaser
        juce::dsp::Phaser<float> phaser;
        bool phaserWasOn = false;

        // Shimmer
        juce::AudioBuffer<float> shimmerInput;
        std::vector<float> shimmerLine;
        int shimmerWrite = 0, shimmerWindow = 2646;
        float shimmerPhase = 0.0f;
        float shimmerLow = 0.0f, shimmerHigh = 0.0f, shimmerLowCoeff = 0.0f, shimmerHighCoeff = 1.0f;

        // Tape
        juce::dsp::Oversampling<float> tapeOversampling { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
        std::vector<float> tapeLines[2];
        int tapeWrite = 0;
        std::array<double, 4> tapeWowPhase { 0.0, 0.0, 0.0, 0.0 };
        juce::SmoothedValue<float> tapeWobbleAmount;
        std::array<float, 2> tapeBump { 0.0f, 0.0f }, tapeTone { 0.0f, 0.0f };
        std::array<std::uint32_t, 2> hissState { 0x9E3779B9u, 0x7F4A7C15u };
        std::array<float, 2> hissPrevious { 0.0f, 0.0f };

        // Half Time
        std::vector<float> halfTimeLines[2];
        int halfTimeWrite = 0;
        double halfTimeStart = 0.0, halfTimeElapsed = 0.0;       // the stretch playing now
        double halfTimeOldStart = 0.0, halfTimeOldElapsed = 0.0; // the one before, while it fades out
        float halfTimeFade = 1.0f;
        juce::SmoothedValue<float> halfTimeWet;
    };
}
