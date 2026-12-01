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
//   Distortion -> Chorus -> Delay -> Reverb -> Tape
// Each one has an on/off switch and is skipped completely when off. Tape comes last, as if the whole
// sound (reverb and all) were recorded to tape.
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
    };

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

            tapeOversampling.initProcessing ((size_t) maxBlockSize);
            const int tapeSize = (int) (2.0 * tapeWobbleSeconds * sampleRate) + 8;
            for (auto& line : tapeLines)
                line.assign ((size_t) tapeSize, 0.0f);
            tapeWobbleAmount.reset (sampleRate, 0.05); // turning Wobble glides, so the pitch doesn't jump
            reset();
        }

        void reset()
        {
            oversampling.reset();
            toneFilter.reset();
            for (auto& line : chorusLines)
                std::fill (line.begin(), line.end(), 0.0f);
            chorusPhase = 0.0;
            for (auto& line : delayLines)
                std::fill (line.begin(), line.end(), 0.0f);
            reverb.reset();
            delayTimeSet = false;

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
        }

        // Latency added by the distortion's oversampling (it runs at 4x the sample rate so it doesn't alias).
        int getLatencySamples() const { return juce::roundToInt (oversampling.getLatencyInSamples()); }

        void process (juce::AudioBuffer<float>& buffer, const Params& p, double bpm)
        {
            if (buffer.getNumChannels() < 2)
                return; // the effects are stereo; a mono output plays the dry synth

            const int numSamples = buffer.getNumSamples();
            if (p.distOn->load() > 0.5f)   distort (buffer, p);
            if (p.chorusOn->load() > 0.5f) chorusBlock (buffer, p);
            if (p.delayOn->load() > 0.5f)  delayBlock (buffer, p, bpm, numSamples);
            else                           delayTimeSet = false;
            if (p.reverbOn->load() > 0.5f) reverbBlock (buffer, p);
            if (p.tapeOn->load() > 0.5f)   tapeBlock (buffer, p);
            else                           tapeWobbleAmount.setCurrentAndTargetValue (0.0f);
        }

    private:
        void distort (juce::AudioBuffer<float>& buffer, const Params& p)
        {
            const int numSamples = buffer.getNumSamples();
            const float mix = p.distMix->load();
            const float drive = juce::Decibels::decibelsToGain (p.distDrive->load() * maxDriveDb);
            const float makeUp = 0.3f / std::tanh (drive * 0.3f); // a typical note level comes out about as loud as it went in

            for (int c = 0; c < 2; ++c)
                dryCopy.copyFrom (c, 0, buffer, c, 0, numSamples);

            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 2, (size_t) numSamples);
            auto up = oversampling.processSamplesUp (block);
            for (size_t c = 0; c < up.getNumChannels(); ++c)
            {
                auto* data = up.getChannelPointer (c);
                for (size_t i = 0; i < up.getNumSamples(); ++i)
                    data[i] = std::tanh (data[i] * drive) * makeUp;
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

            juce::dsp::AudioBlock<float> block (buffer);
            reverb.process (juce::dsp::ProcessContextReplacing<float> (block));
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

        double sampleRate = 44100.0;
        juce::AudioBuffer<float> dryCopy;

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

        // Tape
        juce::dsp::Oversampling<float> tapeOversampling { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
        std::vector<float> tapeLines[2];
        int tapeWrite = 0;
        std::array<double, 4> tapeWowPhase { 0.0, 0.0, 0.0, 0.0 };
        juce::SmoothedValue<float> tapeWobbleAmount;
        std::array<float, 2> tapeBump { 0.0f, 0.0f }, tapeTone { 0.0f, 0.0f };
        std::array<std::uint32_t, 2> hissState { 0x9E3779B9u, 0x7F4A7C15u };
        std::array<float, 2> hissPrevious { 0.0f, 0.0f };
    };
}
