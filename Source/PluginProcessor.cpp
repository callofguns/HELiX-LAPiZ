#include "PluginProcessor.h"
#include "Surprise.h"
#include "Mix.h"
#include "ShareCode.h"
#include "TableRecipes.h"
#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "FactoryTables.h"
#include "WavetableFile.h"
#include "UI/Settings.h"

LapizAudioProcessor::LapizAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "LapizState", createParameterLayout())
{
    selectFactoryTable (0);
    blockTable = audioTable.load();
    startTimer (250);

    VoiceParams voiceParams;
    voiceParams.position = parameters.getRawParameterValue ("position");
    voiceParams.attack   = parameters.getRawParameterValue ("attack");
    voiceParams.decay    = parameters.getRawParameterValue ("decay");
    voiceParams.sustain  = parameters.getRawParameterValue ("sustain");
    voiceParams.release  = parameters.getRawParameterValue ("release");
    voiceParams.filterType = parameters.getRawParameterValue ("filterType");
    voiceParams.cutoff     = parameters.getRawParameterValue ("cutoff");
    voiceParams.resonance  = parameters.getRawParameterValue ("resonance");
    voiceParams.filterSlope = parameters.getRawParameterValue ("filterSlope");
    voiceParams.circuit = parameters.getRawParameterValue ("circuit");
    voiceParams.fenvAttack  = parameters.getRawParameterValue ("fenvAttack");
    voiceParams.fenvDecay   = parameters.getRawParameterValue ("fenvDecay");
    voiceParams.fenvSustain = parameters.getRawParameterValue ("fenvSustain");
    voiceParams.fenvRelease = parameters.getRawParameterValue ("fenvRelease");
    voiceParams.fenvAmount  = parameters.getRawParameterValue ("fenvAmount");
    voiceParams.lfoShape     = parameters.getRawParameterValue ("lfoShape");
    voiceParams.lfoTarget    = parameters.getRawParameterValue ("lfoTarget");
    voiceParams.lfoAmount    = parameters.getRawParameterValue ("lfoAmount");
    voiceParams.lfoRetrigger = parameters.getRawParameterValue ("lfoRetrigger");
    voiceParams.lfoClock = &lfoClock;
    voiceParams.unisonVoices = parameters.getRawParameterValue ("unisonVoices");
    voiceParams.unisonDetune = parameters.getRawParameterValue ("unisonDetune");
    voiceParams.unisonWidth  = parameters.getRawParameterValue ("unisonWidth");
    voiceParams.analog = parameters.getRawParameterValue ("analog");
    voiceParams.wheels = &wheels;
    voiceParams.glide = parameters.getRawParameterValue ("glide");
    voiceParams.mono = parameters.getRawParameterValue ("mono");
    voiceParams.sub = parameters.getRawParameterValue ("sub");
    voiceParams.lastNote = &lastNotePlayed;
    voiceParams.osc2Level = parameters.getRawParameterValue ("osc2Level");
    voiceParams.osc2Position = parameters.getRawParameterValue ("osc2Position");
    voiceParams.osc2Pitch = parameters.getRawParameterValue ("osc2Pitch");
    voiceParams.osc2Fine = parameters.getRawParameterValue ("osc2Fine");
    voiceParams.table2 = &blockTable2;
    voiceParams.pitchEnvAmount = parameters.getRawParameterValue ("pitchEnvAmount");
    voiceParams.pitchEnvTime = parameters.getRawParameterValue ("pitchEnvTime");
    voiceParams.noiseLevel = parameters.getRawParameterValue ("noiseLevel");
    voiceParams.noiseColor = parameters.getRawParameterValue ("noiseColor");
    voiceParams.noiseFade = parameters.getRawParameterValue ("noiseFade");
    voiceParams.velBright = parameters.getRawParameterValue ("velBright");
    voiceParams.lfo2Shape = parameters.getRawParameterValue ("lfo2Shape");
    voiceParams.lfo2Target = parameters.getRawParameterValue ("lfo2Target");
    voiceParams.lfo2Amount = parameters.getRawParameterValue ("lfo2Amount");
    voiceParams.lfo2Clock = &lfo2Clock;
    parameters.addParameterListener ("osc2Table", this);
    wheels.bendRange.store (Settings::loadBendRange());
    wheels.modTarget.store ((float) Settings::loadModTarget());
    voiceParams.table = &blockTable;

    for (int i = 0; i < numVoices; ++i)
        synth.addVoice (new LapizVoice (voiceParams));

    auto raw = [this] (const char* id) { return parameters.getRawParameterValue (id); };
    effectParams = { raw ("distOn"), raw ("distDrive"), raw ("distTone"), raw ("distMix"),
                     raw ("chorusOn"), raw ("chorusRate"), raw ("chorusDepth"), raw ("chorusMix"),
                     raw ("delayOn"), raw ("delayDivision"), raw ("delayFeedback"), raw ("delayMix"),
                     raw ("reverbOn"), raw ("reverbSize"), raw ("reverbDamping"), raw ("reverbMix"),
                     raw ("tapeOn"), raw ("tapeWarmth"), raw ("tapeWobble"), raw ("tapeHiss"),
                     raw ("halfTimeOn"), raw ("halfTimeLength") };
    effectParams.distCircuit = raw ("distCircuit");
    effectParams.phaserOn = raw ("phaserOn");
    effectParams.phaserRate = raw ("phaserRate");
    effectParams.phaserDepth = raw ("phaserDepth");
    effectParams.phaserMix = raw ("phaserMix");
    effectParams.reverbShimmer = raw ("reverbShimmer");

    synth.addSound (new LapizSound());
}

juce::AudioProcessorValueTreeState::ParameterLayout LapizAudioProcessor::createParameterLayout()
{
    using Param = juce::AudioParameterFloat;
    using Range = juce::NormalisableRange<float>;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<Param> (juce::ParameterID { "position", 1 }, "Wave Position",
                                         Range (0.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "attack", 1 }, "Attack",
                                         Range (0.001f, 5.0f, 0.0f, 0.4f), 0.01f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "decay", 1 }, "Decay",
                                         Range (0.001f, 5.0f, 0.0f, 0.4f), 0.2f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "sustain", 1 }, "Sustain",
                                         Range (0.0f, 1.0f), 0.8f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "release", 1 }, "Release",
                                         Range (0.001f, 5.0f, 0.0f, 0.4f), 0.3f));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "filterType", 1 }, "Filter Type",
                                                              juce::StringArray { "Low-pass", "High-pass", "Band-pass" }, 0));

    // 20 Hz to 20 kHz, with the knob's halfway point at 1 kHz. Fully open by default.
    Range cutoffRange (20.0f, 20000.0f);
    cutoffRange.setSkewForCentre (1000.0f);
    layout.add (std::make_unique<Param> (juce::ParameterID { "cutoff", 1 }, "Cutoff", cutoffRange, 20000.0f));

    layout.add (std::make_unique<Param> (juce::ParameterID { "resonance", 1 }, "Resonance",
                                         Range (0.0f, 1.0f), 0.0f));

    // Slope: gentle (12 dB per octave) or steep (24 dB, the filter runs twice). Gentle by default.
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "filterSlope", 1 }, "Filter Slope Steep", false));

    // Circuit: which vintage filter circuit is modeled (see Circuits.h). Clean, LAPiZ's own filter, by default.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "circuit", 1 }, "Filter Circuit",
                                                              Circuits::names, Circuits::clean));

    // High Pass (low cut): takes the lows out of the whole synth, before the effects. At 20 Hz it's off.
    Range lowCutRange (20.0f, 2000.0f);
    lowCutRange.setSkewForCentre (200.0f);
    layout.add (std::make_unique<Param> (juce::ParameterID { "lowCut", 1 }, "High Pass", lowCutRange, 20.0f));

    // Analog: drift, note-to-note differences and warmth (see Analog.h). 0 is the clean digital sound.
    layout.add (std::make_unique<Param> (juce::ParameterID { "analog", 1 }, "Analog", Range (0.0f, 1.0f), 0.0f));

    layout.add (std::make_unique<Param> (juce::ParameterID { "volume", 1 }, "Volume",
                                         Range (0.0f, 1.0f), 0.7f));

    // Filter envelope: its own Attack/Decay/Sustain/Release, and how far it moves the cutoff.
    // Sweep is 0 by default, so the filter only moves once you turn it.
    layout.add (std::make_unique<Param> (juce::ParameterID { "fenvAttack", 1 }, "Filter Env Attack",
                                         Range (0.001f, 5.0f, 0.0f, 0.4f), 0.01f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "fenvDecay", 1 }, "Filter Env Decay",
                                         Range (0.001f, 5.0f, 0.0f, 0.4f), 0.4f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "fenvSustain", 1 }, "Filter Env Sustain",
                                         Range (0.0f, 1.0f), 0.3f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "fenvRelease", 1 }, "Filter Env Release",
                                         Range (0.001f, 5.0f, 0.0f, 0.4f), 0.3f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "fenvAmount", 1 }, "Filter Env Amount",
                                         Range (-1.0f, 1.0f), 0.0f));

    // LFO. Wobble (amount) is 0 by default, so nothing moves until you turn it.
    juce::StringArray shapes, targets, divisions;
    for (auto* name : Lfo::shapeNames)  shapes.add (name);
    for (auto* name : Lfo::targetNames) targets.add (name);
    for (auto& d : Lfo::divisions)      divisions.add (d.name);

    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lfoShape", 1 }, "LFO Shape", shapes, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lfoTarget", 1 }, "LFO Target", targets, 0));
    layout.add (std::make_unique<Param> (juce::ParameterID { "lfoAmount", 1 }, "LFO Amount", Range (0.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "lfoSync", 1 }, "LFO Tempo Sync", true));

    Range rateRange (0.05f, 20.0f);
    rateRange.setSkewForCentre (2.0f);
    layout.add (std::make_unique<Param> (juce::ParameterID { "lfoRate", 1 }, "LFO Rate", rateRange, 2.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lfoDivision", 1 }, "LFO Sync Rate",
                                                              divisions, Lfo::defaultDivision));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "lfoRetrigger", 1 }, "LFO Restart On Note", false));

    // Glide: notes slide into each other. Off (0) by default. Mono plays one note at a time, sliding when keys overlap.
    Range glideRange (0.0f, 2.0f);
    glideRange.setSkewForCentre (0.25f);
    layout.add (std::make_unique<Param> (juce::ParameterID { "glide", 1 }, "Glide", glideRange, 0.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "mono", 1 }, "Mono", false));

    // Sub: a sine an octave below each note, for weight under basses. Off (0) by default.
    layout.add (std::make_unique<Param> (juce::ParameterID { "sub", 1 }, "Sub Level", Range (0.0f, 1.0f), 0.0f));

    // Unison. One copy by default, so the sound only thickens once you add copies.
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "unisonVoices", 1 }, "Unison Voices",
                                                           1, LapizVoice::maxUnison, 1));
    layout.add (std::make_unique<Param> (juce::ParameterID { "unisonDetune", 1 }, "Unison Detune", Range (0.0f, 1.0f), 0.25f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "unisonWidth", 1 }, "Unison Width", Range (0.0f, 1.0f), 0.8f));

    // Effects. All off by default.
    auto onSwitch = [&layout] (const char* id, const char* name)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, false));
    };

    onSwitch ("distOn", "Distortion On");
    layout.add (std::make_unique<Param> (juce::ParameterID { "distDrive", 1 }, "Distortion Drive", Range (0.0f, 1.0f), 0.4f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "distTone", 1 }, "Distortion Tone", Range (0.0f, 1.0f), 0.7f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "distMix", 1 }, "Distortion Mix", Range (0.0f, 1.0f), 1.0f));
    // The distortion's circuit (Effects.h): Soft, as it always was, or Overdrive.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "distCircuit", 1 }, "Distortion Circuit",
                                                              Effects::distortionCircuitNames, Effects::softClip));

    onSwitch ("chorusOn", "Chorus On");
    Range chorusRateRange (0.05f, 5.0f);
    chorusRateRange.setSkewForCentre (0.8f);
    layout.add (std::make_unique<Param> (juce::ParameterID { "chorusRate", 1 }, "Chorus Rate", chorusRateRange, 0.8f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "chorusDepth", 1 }, "Chorus Depth", Range (0.0f, 1.0f), 0.4f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "chorusMix", 1 }, "Chorus Mix", Range (0.0f, 1.0f), 0.5f));

    onSwitch ("delayOn", "Delay On");
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "delayDivision", 1 }, "Delay Time",
                                                              divisions, Effects::defaultDelayDivision));
    layout.add (std::make_unique<Param> (juce::ParameterID { "delayFeedback", 1 }, "Delay Feedback", Range (0.0f, 0.9f), 0.35f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "delayMix", 1 }, "Delay Mix", Range (0.0f, 1.0f), 0.3f));

    onSwitch ("reverbOn", "Reverb On");
    layout.add (std::make_unique<Param> (juce::ParameterID { "reverbSize", 1 }, "Reverb Size", Range (0.0f, 1.0f), 0.6f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "reverbDamping", 1 }, "Reverb Damping", Range (0.0f, 1.0f), 0.5f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "reverbMix", 1 }, "Reverb Mix", Range (0.0f, 1.0f), 0.3f));

    // Tape: after everything else, as if the whole sound were recorded to tape (see Effects.h).
    onSwitch ("tapeOn", "Tape On");
    layout.add (std::make_unique<Param> (juce::ParameterID { "tapeWarmth", 1 }, "Tape Warmth", Range (0.0f, 1.0f), 0.5f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "tapeWobble", 1 }, "Tape Wobble", Range (0.0f, 1.0f), 0.3f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "tapeHiss", 1 }, "Tape Hiss", Range (0.0f, 1.0f), 0.2f));

    // Half Time: everything at half speed, in time with the song (see Effects.h). Automate it for half-time drops.
    onSwitch ("halfTimeOn", "Half Time On");
    juce::StringArray halfTimeLengths;
    for (auto* name : Effects::halfTimeLengthNames)
        halfTimeLengths.add (name);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "halfTimeLength", 1 }, "Half Time Length",
                                                              halfTimeLengths, Effects::defaultHalfTimeLength));

    // ---- Added in 1.12 (the Layers tab, the Phaser and Shimmer). Each starts off or neutral, so every sound made
    // before them plays exactly as it did. They go last, so a host's list of controls keeps its old order. ----

    // Wave 2: a second oscillator layered on the first, with its own table, wave shape and tuning. Off at Level 0.
    layout.add (std::make_unique<Param> (juce::ParameterID { "osc2Level", 1 }, "Wave 2 Level", Range (0.0f, 1.0f), 0.0f));
    juce::StringArray osc2Tables { "Same as Wave 1" };
    for (auto& info : FactoryTables::list)
        osc2Tables.add (info.name);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "osc2Table", 1 }, "Wave 2 Table", osc2Tables, 0));
    layout.add (std::make_unique<Param> (juce::ParameterID { "osc2Position", 1 }, "Wave 2 Position", Range (0.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "osc2Pitch", 1 }, "Wave 2 Pitch", -24, 24, 0));
    layout.add (std::make_unique<Param> (juce::ParameterID { "osc2Fine", 1 }, "Wave 2 Fine", Range (-50.0f, 50.0f), 0.0f));

    // Pitch Drop (pitch envelope): each note starts this many semitones away and slides to its key over the Time.
    layout.add (std::make_unique<Param> (juce::ParameterID { "pitchEnvAmount", 1 }, "Pitch Drop Amount", Range (-48.0f, 48.0f), 0.0f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "pitchEnvTime", 1 }, "Pitch Drop Time",
                                         Range (0.005f, 2.0f, 0.0f, 0.4f), 0.15f));

    // Noise: breath and air, mixed in before the filter. Fade 0 keeps it for the whole note.
    layout.add (std::make_unique<Param> (juce::ParameterID { "noiseLevel", 1 }, "Noise Level", Range (0.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "noiseColor", 1 }, "Noise Color", Range (0.0f, 1.0f), 0.6f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "noiseFade", 1 }, "Noise Fade", Range (0.0f, 2.0f, 0.0f, 0.5f), 0.0f));

    // Touch: how much harder playing opens the filter.
    layout.add (std::make_unique<Param> (juce::ParameterID { "velBright", 1 }, "Touch Brightness", Range (0.0f, 1.0f), 0.0f));

    // LFO 2: a second movement, always running with the song (it never restarts on each note).
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lfo2Shape", 1 }, "LFO 2 Shape", shapes, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lfo2Target", 1 }, "LFO 2 Target", targets, 1));
    layout.add (std::make_unique<Param> (juce::ParameterID { "lfo2Amount", 1 }, "LFO 2 Amount", Range (0.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "lfo2Sync", 1 }, "LFO 2 Tempo Sync", true));
    layout.add (std::make_unique<Param> (juce::ParameterID { "lfo2Rate", 1 }, "LFO 2 Rate", rateRange, 0.5f));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "lfo2Division", 1 }, "LFO 2 Sync Rate",
                                                              divisions, 1)); // a whole bar: slow next to LFO 1

    // Phaser: a sweeping, swirling notch, between the Chorus and the Delay.
    onSwitch ("phaserOn", "Phaser On");
    Range phaserRateRange (0.05f, 5.0f);
    phaserRateRange.setSkewForCentre (0.6f);
    layout.add (std::make_unique<Param> (juce::ParameterID { "phaserRate", 1 }, "Phaser Rate", phaserRateRange, 0.3f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "phaserDepth", 1 }, "Phaser Depth", Range (0.0f, 1.0f), 0.6f));
    layout.add (std::make_unique<Param> (juce::ParameterID { "phaserMix", 1 }, "Phaser Mix", Range (0.0f, 1.0f), 0.5f));

    // Shimmer: the reverb's tail rises an octave as it rings. 0 is the plain reverb.
    layout.add (std::make_unique<Param> (juce::ParameterID { "reverbShimmer", 1 }, "Reverb Shimmer", Range (0.0f, 1.0f), 0.0f));

    return layout;
}

void LapizAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    chordPlayer.reset();
    effects.prepare (sampleRate, samplesPerBlock);
    analogSaturator.prepare (sampleRate, samplesPerBlock);
    lowCutFilter.prepare ({ sampleRate, (juce::uint32) samplesPerBlock, 2 });
    lowCutFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    lowCutFilter.reset();
    limiterEnvelope = 0.0f;
    setLatencySamples (effects.getLatencySamples());
}

// LFO 2's clock: like LFO 1's (locked to the song while it plays, in tempo mode), but never restarted by a note.
void LapizAudioProcessor::advanceLfo2Clock (int numSamples)
{
    const double sampleRate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    double cyclesPerSample;

    if (parameters.getRawParameterValue ("lfo2Sync")->load() > 0.5f)
    {
        const int division = juce::jlimit (0, (int) Lfo::divisions.size() - 1,
                                           (int) parameters.getRawParameterValue ("lfo2Division")->load());
        const double beatsPerCycle = Lfo::divisions[(size_t) division].beats;
        cyclesPerSample = bpm / 60.0 / beatsPerCycle / sampleRate;
        if (songBeats >= 0.0)
            lfo2Cycles = songBeats / beatsPerCycle;
    }
    else
    {
        cyclesPerSample = parameters.getRawParameterValue ("lfo2Rate")->load() / sampleRate;
    }

    lfo2Clock.cyclesAtBlockStart = lfo2Cycles;
    lfo2Clock.cyclesPerSample = cyclesPerSample;
    live.lfo2Cycles.store (lfo2Cycles);
    lfo2Cycles = std::fmod (lfo2Cycles + (double) numSamples * cyclesPerSample, 1048576.0);
}

// The safety limiter: the very last thing before the sound leaves LAPiZ. It follows the loudest peak and turns the
// sound down just enough that nothing goes over outputCeiling, then lets go over about 80 ms. Sounds that stay
// under the ceiling (nearly all of them) pass through untouched. If something ever went wrong and made a broken
// number, the block goes silent and everything restarts clean, instead of a blast of noise.
void LapizAudioProcessor::applySafetyLimiter (juce::AudioBuffer<float>& buffer)
{
    const int channels = buffer.getNumChannels(), numSamples = buffer.getNumSamples();
    if (channels == 0)
        return;

    const float release = (float) std::exp (-1.0 / (limiterReleaseSeconds * (getSampleRate() > 0.0 ? getSampleRate() : 44100.0)));
    auto* const* data = buffer.getArrayOfWritePointers();

    for (int i = 0; i < numSamples; ++i)
    {
        float peak = 0.0f;
        for (int c = 0; c < channels; ++c)
            peak = juce::jmax (peak, std::abs (data[c][i]));

        if (! std::isfinite (peak))
        {
            buffer.clear();
            effects.reset();
            lowCutFilter.reset();
            synth.allNotesOff (0, false);
            limiterEnvelope = 0.0f;
            return;
        }

        limiterEnvelope = juce::jmax (peak, limiterEnvelope * release);
        if (limiterEnvelope > outputCeiling)
        {
            const float gain = outputCeiling / limiterEnvelope;
            for (int c = 0; c < channels; ++c)
                data[c][i] *= gain;
        }
    }
}

// Sets the shared LFO's speed and position for the coming block.
// In tempo mode, while FL Studio is playing, the LFO is locked to the song position,
// so the wobble lands on the beat every time you press play.
void LapizAudioProcessor::advanceLfoClock (int numSamples)
{
    const double sampleRate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    double cyclesPerSample = 0.0;

    // The song's tempo (120 BPM when there is no host, as in the standalone app). The delay uses it too.
    bpm = 120.0;
    juce::Optional<double> songPosition;
    songBeats = -1.0;

    if (auto* host = getPlayHead())
        if (auto position = host->getPosition())
        {
            if (auto hostBpm = position->getBpm())
                bpm = *hostBpm;
            if (position->getIsPlaying())
            {
                songPosition = position->getPpqPosition();
                if (songPosition)
                    songBeats = *songPosition;
            }
        }

    if (parameters.getRawParameterValue ("lfoSync")->load() > 0.5f)
    {
        const int division = juce::jlimit (0, (int) Lfo::divisions.size() - 1,
                                           (int) parameters.getRawParameterValue ("lfoDivision")->load());
        const double beatsPerCycle = Lfo::divisions[(size_t) division].beats;
        cyclesPerSample = bpm / 60.0 / beatsPerCycle / sampleRate;

        if (songPosition)
            lfoCycles = *songPosition / beatsPerCycle;
    }
    else
    {
        cyclesPerSample = parameters.getRawParameterValue ("lfoRate")->load() / sampleRate;
    }

    lfoClock.cyclesAtBlockStart = lfoCycles;
    lfoClock.cyclesPerSample = cyclesPerSample;

    // Moved on now, ready for the next block. Kept small so it never loses precision.
    lfoCycles = std::fmod (lfoCycles + (double) numSamples * cyclesPerSample, 1048576.0);
}

void LapizAudioProcessor::publishLiveState()
{
    LapizVoice* newest = nullptr;
    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* voice = dynamic_cast<LapizVoice*> (synth.getVoice (i)))
            if (voice->isVoiceActive() && (newest == nullptr || voice->getStartOrder() > newest->getStartOrder()))
                newest = voice;

    live.cutoff.store (newest != nullptr ? newest->getCurrentCutoff() : -1.0f);
    live.position.store (newest != nullptr ? newest->getCurrentPosition() : -1.0f);
    live.lfoCycles.store (newest != nullptr ? newest->getLfoCycles() : lfoClock.cyclesAtBlockStart);
}

// High Pass: a 12 dB-per-octave low cut on the whole synth. At its lowest (20 Hz) it's skipped, so the sound is
// exactly as before; turning it up glides the cutoff, so it doesn't click.
void LapizAudioProcessor::applyLowCut (juce::AudioBuffer<float>& buffer)
{
    const float hz = parameters.getRawParameterValue ("lowCut")->load();
    if (hz <= 20.5f || buffer.getNumChannels() < 1)
    {
        lowCutFilter.reset();
        return;
    }

    lowCutFilter.setCutoffFrequency (juce::jmin (hz, (float) (getSampleRate() * 0.45)));
    juce::dsp::AudioBlock<float> block (buffer);
    lowCutFilter.process (juce::dsp::ProcessContextReplacing<float> (block));
}

// The pitch wheel and mod wheel from the host's MIDI. They're read from every channel, and the last move in the
// block is the one that counts (the voices glide to it, so it never clicks).
// A host clearing every control sends the pitch wheel all the way down on several channels at once, or along with a
// "reset all controllers". No hand on a wheel does that, so it means the wheel is at rest, not a bend.
void LapizAudioProcessor::readWheels (const juce::MidiBuffer& midi)
{
    int bottomChannels = 0; // a bit for each channel whose wheel went all the way down in this block
    bool controllersReset = false;
    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (message.isPitchWheel())
        {
            wheels.bend.store (juce::jlimit (-1.0f, 1.0f, (float) (message.getPitchWheelValue() - 8192) / 8192.0f));
            if (message.getPitchWheelValue() == 0)
                bottomChannels |= 1 << (message.getChannel() - 1);
        }
        else if (message.isControllerOfType (1))
            wheels.modWheel.store ((float) message.getControllerValue() / 127.0f);
        else if (message.isControllerOfType (121)) // "reset all controllers": both wheels go back to rest
        {
            controllersReset = true;
            wheels.bend.store (0.0f);
            wheels.modWheel.store (0.0f);
        }
    }

    const bool severalChannels = (bottomChannels & (bottomChannels - 1)) != 0;
    if (wheels.bend.load() <= -1.0f && bottomChannels != 0 && (severalChannels || controllersReset))
        wheels.bend.store (0.0f);
}

bool LapizAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void LapizAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    buffer.clear();

    // Marked before reading the table, so the interface never frees a table this block is using.
    inBlock.store (true);
    blockTable = audioTable.load();

    blockTable2 = audioTable2.load();
    advanceLfoClock (buffer.getNumSamples());
    advanceLfo2Clock (buffer.getNumSamples());
    readWheels (midi);
    songTempo.store (bpm);
    chordPlayer.process (midi, buffer.getNumSamples(), getSampleRate(), bpm); // before the piano, so its keys light up
    synth.setMono (parameters.getRawParameterValue ("mono")->load() > 0.5f);
    keyboardState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);
    synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
    publishLiveState();
    applyLowCut (buffer);
    analogSaturator.process (buffer, parameters.getRawParameterValue ("analog")->load());
    effects.process (buffer, effectParams, bpm, songBeats);
    buffer.applyGain (parameters.getRawParameterValue ("volume")->load());
    applySafetyLimiter (buffer);

    inBlock.store (false);
}

//==============================================================================
// Wavetables

std::shared_ptr<const Wavetable> LapizAudioProcessor::getTable() const
{
    const juce::ScopedLock lock (tableLock);
    return table;
}

TableChoice LapizAudioProcessor::getTableChoice() const
{
    const juce::ScopedLock lock (tableLock);
    return tableChoice;
}

void LapizAudioProcessor::selectFactoryTable (int index)
{
    index = juce::jlimit (0, (int) FactoryTables::list.size() - 1, index);

    TableChoice choice;
    choice.kind = TableChoice::Kind::factory;
    choice.factoryIndex = index;
    choice.name = FactoryTables::list[(size_t) index].name;
    installTable (std::make_shared<const Wavetable> (FactoryTables::make (index)), std::move (choice));
}

bool LapizAudioProcessor::selectTableFile (const juce::File& file)
{
    auto frames = WavetableFile::load (file);
    if (frames.empty())
        return false;

    TableChoice choice;
    choice.kind = TableChoice::Kind::file;
    choice.file = file;
    choice.name = file.getFileNameWithoutExtension();
    installTable (std::make_shared<const Wavetable> (frames), std::move (choice));
    return true;
}

void LapizAudioProcessor::setDrawnTable (std::vector<Wavetable::Frame> keyframes, const juce::String& name, juce::uint32 editorTag)
{
    if (keyframes.empty())
        return;

    auto newTable = std::make_shared<const Wavetable> (keyframes);

    TableChoice choice;
    choice.kind = TableChoice::Kind::drawn;
    choice.name = name;
    choice.keyframes = std::move (keyframes);
    choice.editorTag = editorTag;
    installTable (std::move (newTable), std::move (choice));
}

void LapizAudioProcessor::renameDrawnTable (const juce::String& name)
{
    {
        const juce::ScopedLock lock (tableLock);
        if (tableChoice.kind != TableChoice::Kind::drawn)
            return;
        tableChoice.name = name;
        lastDrawing.name = name;
    }
    sendChangeMessage();
}

bool LapizAudioProcessor::selectRecipe (const juce::String& recipe)
{
    if (recipe.startsWith ("factory:") && TableRecipes::isSimple (recipe))
    {
        selectFactoryTable (recipe.fromFirstOccurrenceOf (":", false, false).getIntValue());
        return true;
    }
    auto frames = TableRecipes::frames (recipe);
    if (frames.empty())
        return false;
    auto newTable = std::make_shared<const Wavetable> (frames);
    TableChoice choice;
    choice.kind = TableChoice::Kind::drawn;
    choice.name = TableRecipes::name (recipe);
    choice.keyframes = std::move (frames);
    choice.recipe = recipe;
    choice.made = true;
    installTable (std::move (newTable), std::move (choice));
    return true;
}

void LapizAudioProcessor::selectMadeTable (std::vector<Wavetable::Frame> frames, const juce::String& name)
{
    if (frames.empty())
        return;
    auto newTable = std::make_shared<const Wavetable> (frames);
    TableChoice choice;
    choice.kind = TableChoice::Kind::drawn;
    choice.name = name;
    choice.keyframes = std::move (frames);
    choice.made = true;
    installTable (std::move (newTable), std::move (choice));
}

TableChoice LapizAudioProcessor::getLastDrawing() const
{
    const juce::ScopedLock lock (tableLock);
    return lastDrawing;
}

void LapizAudioProcessor::installTable (std::shared_ptr<const Wavetable> newTable, TableChoice newChoice)
{
    {
        const juce::ScopedLock lock (tableLock);
        if (table != nullptr)
            retired.push_back (table);

        table = std::move (newTable);
        tableChoice = std::move (newChoice);
        if (tableChoice.kind == TableChoice::Kind::drawn && ! tableChoice.made)
            lastDrawing = tableChoice; // (a rolled or mixed wave isn't one of your drawings)
        audioTable.store (table.get());
    }
    sendChangeMessage();
}

void LapizAudioProcessor::parameterChanged (const juce::String& parameterID, float)
{
    if (parameterID != "osc2Table")
        return;

    // Making a table takes a moment, so it's never done on the audio thread (a host automating the choice):
    // the timer picks it up instead.
    auto* messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages == nullptr || messages->isThisTheMessageThread())
        updateLayerTable();
    else
        layerTableWanted.store (true);
}

void LapizAudioProcessor::updateLayerTable()
{
    layerTableWanted.store (false);
    const int choice = juce::roundToInt (parameters.getRawParameterValue ("osc2Table")->load());
    if (choice <= 0 || choice > (int) layerTables.size())
    {
        audioTable2.store (nullptr);
        return;
    }

    auto& slot = layerTables[(size_t) (choice - 1)];
    if (slot == nullptr)
        slot = std::make_unique<const Wavetable> (FactoryTables::make (choice - 1));
    audioTable2.store (slot.get());
}

void LapizAudioProcessor::timerCallback()
{
    if (layerTableWanted.load())
        updateLayerTable();

    // If the audio thread is not inside a block now, it can't still hold an old table:
    // the next block will read the new one.
    const juce::ScopedLock lock (tableLock);
    if (! retired.empty() && ! inBlock.load())
        retired.clear();
}

juce::AudioProcessorEditor* LapizAudioProcessor::createEditor()
{
    return new LapizAudioProcessorEditor (*this);
}

// The knobs are saved by the parameter tree. The wavetable is saved alongside it:
// built-in and file tables by name or path, drawn tables with the drawings themselves.
// Projects and preset files hold exactly the same thing.
// The project keeps the sound and the chord progression you're working on. (A preset is only the sound, so
// loading one never changes your chords.)
void LapizAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = createStateXml())
    {
        if (hasProgression())
            xml->addChildElement (Chords::toXml (getProgression()).release());
        copyXmlToBinary (*xml, destData);
    }
}

void LapizAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (auto* chords = xml->getChildByName ("Chords"))
        {
            Chords::Progression p;
            if (Chords::fromXml (*chords, p))
            {
                chordHistory = { p };
                showProgression (0);
            }
            xml->removeChildElement (chords, true);
        }
        applyStateXml (*xml);
    }
}

//==============================================================================
// Chord progressions

void LapizAudioProcessor::rollProgression (Chords::Mood mood, int key, int length, Chords::Style style)
{
    rollProgression (surpriseRandom, mood, key, length, style);
}

void LapizAudioProcessor::rollProgression (juce::Random& random, Chords::Mood mood, int key, int length, Chords::Style style)
{
    const auto line = hasProgression() ? getProgression().line : Chords::Line::none;
    auto fresh = Chords::make (random, mood, key, length, style);
    Chords::rollLine (random, fresh, line);

    // A new roll goes after the one you're on; any you'd gone back past are dropped, like undo.
    if (chordPosition + 1 < (int) chordHistory.size())
        chordHistory.erase (chordHistory.begin() + (chordPosition + 1), chordHistory.end());
    chordHistory.push_back (std::move (fresh));
    if ((int) chordHistory.size() > maxProgressions)
        chordHistory.erase (chordHistory.begin());
    showProgression ((int) chordHistory.size() - 1);
}

void LapizAudioProcessor::setProgressionStyle (Chords::Style style)
{
    if (! hasProgression() || style == Chords::Style::any)
        return;
    chordHistory[(size_t) chordPosition].style = style;
    showProgression (chordPosition);
}

void LapizAudioProcessor::rollLine (Chords::Line kind)
{
    rollLine (surpriseRandom, kind);
}

void LapizAudioProcessor::rollLine (juce::Random& random, Chords::Line kind)
{
    if (! hasProgression())
        return;
    Chords::rollLine (random, chordHistory[(size_t) chordPosition], kind);
    showProgression (chordPosition);
}

void LapizAudioProcessor::backToProgression()
{
    if (canGoBackToProgression())
        showProgression (chordPosition - 1);
}

void LapizAudioProcessor::forwardToProgression()
{
    if (canGoForwardToProgression())
        showProgression (chordPosition + 1);
}

void LapizAudioProcessor::showProgression (int index)
{
    chordPosition = juce::jlimit (0, (int) chordHistory.size() - 1, index);
    chordPlayer.setProgression (chordHistory[(size_t) chordPosition]);
    sendChangeMessage();
}

std::unique_ptr<juce::XmlElement> LapizAudioProcessor::createStateXml()
{
    auto state = parameters.copyState();
    state.removeChild (state.getChildWithName ("Wavetable"), nullptr);

    {
        const juce::ScopedLock lock (tableLock);
        state.setProperty ("presetName", presetName, nullptr);
        state.setProperty ("presetPath", presetFile.getFullPathName(), nullptr);
    }

    const auto choice = getTableChoice();
    const auto currentTable = getTable();
    juce::ValueTree tableTree ("Wavetable");
    tableTree.setProperty ("name", choice.name, nullptr);

    // Drawn and file tables also store the waves themselves, so the project still sounds
    // the same if the file is moved or opened on another computer.
    auto storeFrames = [&tableTree] (int numFrames, const std::function<const float* (int)>& frameData)
    {
        juce::MemoryBlock samples;
        for (int f = 0; f < numFrames; ++f)
            samples.append (frameData (f), (size_t) Wavetable::tableSize * sizeof (float));
        tableTree.setProperty ("frames", numFrames, nullptr);
        tableTree.setProperty ("data", samples.toBase64Encoding(), nullptr);
    };

    switch (choice.kind)
    {
        case TableChoice::Kind::factory:
            tableTree.setProperty ("kind", "factory", nullptr);
            tableTree.setProperty ("index", choice.factoryIndex, nullptr);
            break;

        case TableChoice::Kind::file:
            tableTree.setProperty ("kind", "file", nullptr);
            tableTree.setProperty ("path", choice.file.getFullPathName(), nullptr);
            storeFrames (currentTable->getNumFrames(), [&currentTable] (int f) { return currentTable->getFrame (f); });
            break;

        case TableChoice::Kind::drawn:
            tableTree.setProperty ("kind", "drawn", nullptr);
            if (choice.made)
                tableTree.setProperty ("made", true, nullptr);
            if (choice.recipe.isNotEmpty())
                tableTree.setProperty ("recipe", choice.recipe, nullptr); // rebuilt from this, so the waves needn't be stored
            else
                storeFrames ((int) choice.keyframes.size(), [&choice] (int f) { return choice.keyframes[(size_t) f].data(); });
            break;
    }
    state.appendChild (tableTree, nullptr);
    return state.createXml();
}

bool LapizAudioProcessor::applyStateXml (const juce::XmlElement& xml)
{
    if (! xml.hasTagName (parameters.state.getType()))
        return false;

    auto state = juce::ValueTree::fromXml (xml);
    const auto tableTree = state.getChildWithName ("Wavetable");
    state.removeChild (tableTree, nullptr);

    {
        const juce::ScopedLock lock (tableLock);
        presetName = state.getProperty ("presetName", "Init").toString();
        presetFile = juce::File (state.getProperty ("presetPath").toString());
    }

    // Controls added in later versions are missing from older projects: those start at their defaults.
    for (auto* param : getParameters())
        if (auto* withID = dynamic_cast<juce::RangedAudioParameter*> (param))
            withID->setValueNotifyingHost (withID->getDefaultValue());

    parameters.replaceState (state);
    applyTableTree (tableTree);
    sendChangeMessage();
    return true;
}

// A project's or preset's stored waves, or none if they are missing or damaged.
static std::vector<Wavetable::Frame> framesFromTree (const juce::ValueTree& tableTree)
{
    std::vector<Wavetable::Frame> frames;
    juce::MemoryBlock samples;
    const int numFrames = juce::jlimit (0, Wavetable::maxFrames, (int) tableTree["frames"]);
    if (samples.fromBase64Encoding (tableTree["data"].toString())
        && numFrames > 0 && samples.getSize() == (size_t) numFrames * Wavetable::tableSize * sizeof (float))
    {
        frames.resize ((size_t) numFrames);
        auto* source = static_cast<const float*> (samples.getData());
        for (int f = 0; f < numFrames; ++f)
            frames[(size_t) f].assign (source + f * Wavetable::tableSize, source + (f + 1) * Wavetable::tableSize);
    }
    return frames;
}

void LapizAudioProcessor::applyTableTree (const juce::ValueTree& tableTree)
{

    if (! tableTree.isValid())
    {
        selectFactoryTable (0); // saved by v0.3 or earlier (when this synth was called Helix), which only had the basic shapes
        return;
    }

    auto storedFrames = [&tableTree] { return framesFromTree (tableTree); };

    const auto kind = tableTree["kind"].toString();
    if (kind == "drawn")
    {
        if (tableTree.hasProperty ("recipe") && selectRecipe (tableTree["recipe"].toString()))
            return;
        auto frames = storedFrames();
        if (! frames.empty())
        {
            if ((bool) tableTree["made"])
                selectMadeTable (std::move (frames), tableTree["name"].toString());
            else
                setDrawnTable (std::move (frames), tableTree["name"].toString());
            return;
        }
    }
    else if (kind == "file")
    {
        const juce::File file (tableTree["path"].toString());
        if (selectTableFile (file))
            return;

        // The file has gone: use the copy stored in the project.
        auto frames = storedFrames();
        if (! frames.empty())
        {
            TableChoice choice;
            choice.kind = TableChoice::Kind::file;
            choice.file = file;
            choice.name = tableTree["name"].toString();
            installTable (std::make_shared<const Wavetable> (frames), std::move (choice));
            return;
        }
    }
    else
    {
        selectFactoryTable ((int) tableTree["index"]);
        return;
    }

    selectFactoryTable (0); // nothing usable was saved
}

//==============================================================================
// Presets

juce::File LapizAudioProcessor::presetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("LAPiZ").getChildFile ("Presets");
}

juce::Array<juce::File> LapizAudioProcessor::listUserPresets()
{
    auto files = presetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + presetExtension);
    files.sort();
    return files;
}

juce::String LapizAudioProcessor::getPresetName() const
{
    const juce::ScopedLock lock (tableLock);
    return presetName;
}

juce::File LapizAudioProcessor::getPresetFile() const
{
    const juce::ScopedLock lock (tableLock);
    return presetFile;
}

void LapizAudioProcessor::loadFactoryPreset (int index)
{
    const auto& presets = FactoryPresets::list();
    const auto& preset = presets[(size_t) juce::jlimit (0, (int) presets.size() - 1, index)];

    std::vector<std::pair<juce::String, float>> settings;
    for (auto& [id, value] : preset.settings)
        settings.emplace_back (id, value);
    applySound (preset.name, preset.table, settings);
}

void LapizAudioProcessor::loadSurprise (juce::Random& random, Surprise::Kind kind)
{
    // With locks, the roll keeps those parts of the sound you have: their controls as they are now (and for the
    // Wave lock, the wavetable too, even one you drew), and rolls everything else.
    const bool keepWave = (rollLocks & Surprise::lockWave) != 0;
    int lockedTable = -1;
    if (keepWave)
    {
        const auto choice = getTableChoice();
        lockedTable = choice.kind == TableChoice::Kind::factory ? choice.factoryIndex : Surprise::customTable;
    }
    Surprise::Sound sound;
    std::vector<float> chosenPrint;
    juce::String leaning;

    // The smart die: from a crowd of rolls, one that's close to a sound you starred (Taste.h).
    if (! tasteStars.empty() && random.nextFloat() < Taste::leanChance (tasteLean, (int) tasteStars.size()))
    {
        const auto character = Taste::characterOf (tasteLean);
        const auto weights = tasteWeights();
        const int wanted = (int) kind - 1; // -1 for Anything

        // A few rolls of each kind show what kind of sound each star is.
        Taste::Samples samples (Surprise::kindNames.size() - 1);
        for (int k = 0; k < (int) samples.size(); ++k)
            for (int i = 0; i < 12; ++i)
                samples[(size_t) k].push_back (fingerprint (Surprise::make (random, (Surprise::Kind) (k + 1), lockedTable)));
        const int star = Taste::pickStar (random, tasteStars, samples, wanted, weights, lastLeaning);
        if (star >= 0)
        {
            const auto& leanOn = tasteStars[(size_t) star];
            const auto starKind = wanted >= 0 ? kind : (Surprise::Kind) (1 + Taste::kindOf (leanOn, samples, weights));
            std::vector<Surprise::Sound> options;
            std::vector<std::vector<float>> prints;
            std::vector<float> fresh;
            for (int candidate = 0; candidate < character.candidates; ++candidate)
            {
                options.push_back (Surprise::make (random, starKind, lockedTable));
                prints.push_back (fingerprint (options.back()));
                float nearest = std::numeric_limits<float>::max(); // how unlike your last rolls it sounds
                for (auto& recent : recentRolls)
                    nearest = std::min (nearest, Taste::distance (prints.back(), recent, weights));
                fresh.push_back (nearest);
            }
            const auto choice = (size_t) Taste::pickCandidate (leanOn, prints, fresh, weights, character.stale);
            sound = std::move (options[choice]);
            chosenPrint = std::move (prints[choice]);
            leaning = lastLeaning = leanOn.name;
        }
    }

    // Otherwise, never the same sound twice in a row: the die makes a few candidates and keeps the one least like your
    // last 12 rolls (its kind, wavetable, envelope, filter, movement and effects all count). The first roll just takes
    // the first.
    if (chosenPrint.empty())
    {
        float farthest = -1.0f;
        for (int candidate = 0; candidate < (recentRolls.empty() ? 1 : 6); ++candidate)
        {
            auto option = Surprise::make (random, kind, lockedTable);
            auto print = fingerprint (option);
            float nearest = std::numeric_limits<float>::max();
            for (size_t r = recentRolls.size() - std::min ((size_t) 12, recentRolls.size()); r < recentRolls.size(); ++r)
            {
                const auto& recent = recentRolls[r];
                float distance = print.back() == recent.back() ? 0.0f : 3.0f; // a different wavetable counts for the most
                for (size_t i = 0; i + 1 < print.size(); ++i)
                    distance += std::abs (print[i] - recent[i]);
                nearest = std::min (nearest, distance);
            }
            if (nearest > farthest)
            {
                farthest = nearest;
                sound = std::move (option);
                chosenPrint = std::move (print);
            }
        }
    }
    recentRolls.push_back (std::move (chosenPrint));
    if (recentRolls.size() > 60) // smart rolls look back further: they gather around your stars, so two could come out alike
        recentRolls.erase (recentRolls.begin());

    for (int lock = 0; lock < Surprise::numLocks; ++lock)
    {
        if ((rollLocks & (1 << lock)) == 0)
            continue;
        for (const char* id : Surprise::lockedControls (lock))
        {
            auto& settings = sound.settings;
            settings.erase (std::remove_if (settings.begin(), settings.end(), [id] (const auto& s) { return s.first == id; }), settings.end());
            if (auto* param = parameters.getParameter (id))
                settings.emplace_back (id, param->convertFrom0to1 (param->getValue()));
        }
    }
    // The roll's level suits a sound of its kind. Kept copies (Thickness) or effects can stack up louder than that,
    // so then it plays no louder than the sound they came from.
    if ((rollLocks & (Surprise::lockThickness | Surprise::lockEffects)) != 0)
        if (auto* volume = parameters.getParameter ("volume"))
            for (auto& [id, level] : sound.settings)
                if (id == "volume")
                    level = juce::jmin (level, volume->convertFrom0to1 (volume->getValue()));
    applySound (sound.name, keepWave ? -1 : sound.table, sound.settings,
                keepWave || sound.growSeed == 0 ? juce::String() : "grow:" + juce::String ((juce::int64) sound.growSeed));
    addRoll (sound.name);
    rolls.back().leaning = leaning;
}

// A new sound (a roll, a mix, a variation or a shared code) goes on the end of the rolls, so going back never loses one.
void LapizAudioProcessor::addRoll (const juce::String& name)
{
    rolls.push_back ({ name, createStateXml(), {} });
    if ((int) rolls.size() > maxRolls)
        rolls.erase (rolls.begin());
    rollPosition = (int) rolls.size() - 1;
    sendChangeMessage(); // the history buttons follow
}

// What a sound is like, as numbers the die compares. `differs` is how much each one counts toward two rolls being
// different; `heard` is how much it counts toward a roll sounding like a star, fitted to recordings of rolls
// beside built-in sounds: how a note starts and how bright it is count for the most.
struct RollFeature { const char* id; float differs, heard; };
static constexpr RollFeature rollFeatures[] {
    { "position", 0.5f, 0.7f }, { "attack", 1.0f, 2.0f }, { "decay", 0.5f, 0.4f }, { "sustain", 0.5f, 1.3f },
    { "release", 0.7f, 0.6f }, { "filterType", 0.7f, 0.5f }, { "cutoff", 1.0f, 2.0f }, { "resonance", 0.5f, 0.3f },
    { "circuit", 0.5f, 0.3f }, { "fenvAmount", 0.5f, 1.3f }, { "lfoTarget", 0.3f, 0.3f }, { "lfoAmount", 0.5f, 1.3f },
    { "unisonVoices", 0.7f, 0.5f }, { "unisonDetune", 0.3f, 0.2f }, { "analog", 0.2f, 0.1f }, { "sub", 0.3f, 0.3f },
    { "mono", 0.5f, 0.8f }, { "chorusOn", 0.4f, 0.2f }, { "delayOn", 0.5f, 0.4f }, { "reverbOn", 0.3f, 0.4f },
    { "distOn", 0.5f, 0.3f }, { "tapeOn", 0.3f, 0.2f }, { "halfTimeOn", 0.5f, 0.8f }, { "lowCut", 0.3f, 0.3f },
    { "osc2Level", 0.5f, 0.3f }, { "noiseLevel", 0.4f, 0.4f }, { "pitchEnvAmount", 0.6f, 1.0f }, { "lfo2Amount", 0.3f, 0.2f },
    { "phaserOn", 0.4f, 0.2f }, { "reverbShimmer", 0.4f, 0.3f }
};

// The features of a sound, and its wavetable last. valueOf gives a control's value (0 to 1), or the default passed to it.
std::vector<float> LapizAudioProcessor::fingerprint (const std::function<float (const char*, float)>& valueOf, float wavetable) const
{
    std::vector<float> print;
    for (auto& feature : rollFeatures)
        print.push_back (valueOf (feature.id, parameters.getParameter (feature.id)->getDefaultValue()) * feature.differs);
    print.push_back (wavetable);
    return print;
}

std::vector<float> LapizAudioProcessor::fingerprint (const Surprise::Sound& sound) const
{
    return fingerprint ([this, &sound] (const char* id, float value)
                        {
                            for (auto& [setting, real] : sound.settings)
                                if (setting == id)
                                    value = parameters.getParameter (id)->convertTo0to1 (real);
                            return value;
                        },
                        sound.growSeed != 0 ? Taste::ownWave + (float) (sound.growSeed % 100000) : (float) sound.table);
}

Taste::Star LapizAudioProcessor::starOf (const Snapshot& sound) const
{
    const bool builtIn = sound.recipe.startsWith ("factory:") && TableRecipes::isSimple (sound.recipe);
    const float wavetable = builtIn ? (float) sound.recipe.fromFirstOccurrenceOf (":", false, false).getIntValue() : Taste::ownWave;
    return { sound.name, fingerprint ([&sound] (const char* id, float fallback) { return sound.get (id, fallback); }, wavetable) };
}

std::vector<float> LapizAudioProcessor::tasteWeights() const
{
    std::vector<float> weights;
    for (auto& feature : rollFeatures)
    {
        bool locked = false;
        for (int lock = 0; lock < Surprise::numLocks; ++lock)
            if ((rollLocks & (1 << lock)) != 0)
                for (const char* id : Surprise::lockedControls (lock))
                    locked = locked || juce::String (id) == feature.id;
        weights.push_back (locked ? 0.0f : feature.heard / feature.differs);
    }
    weights.push_back ((rollLocks & Surprise::lockWave) != 0 ? 0.0f : 1.0f);
    return weights;
}

juce::String LapizAudioProcessor::getRollLeaning() const
{
    return isOnRoll() ? rolls[(size_t) rollPosition].leaning : juce::String();
}

bool LapizAudioProcessor::isOnRoll() const
{
    if (rollPosition < 0 || rollPosition >= (int) rolls.size())
        return false;
    const juce::ScopedLock lock (tableLock);
    return presetFile == juce::File() && presetName == rolls[(size_t) rollPosition].name;
}

bool LapizAudioProcessor::canGoBackToRoll() const
{
    return isOnRoll() ? rollPosition > 0 : rollPosition >= 0;
}

bool LapizAudioProcessor::canGoForwardToRoll() const
{
    return isOnRoll() && rollPosition < (int) rolls.size() - 1;
}

void LapizAudioProcessor::backToRoll()
{
    if (canGoBackToRoll())
        goToRoll (isOnRoll() ? rollPosition - 1 : rollPosition);
}

void LapizAudioProcessor::forwardToRoll()
{
    if (canGoForwardToRoll())
        goToRoll (rollPosition + 1);
}

void LapizAudioProcessor::rememberRollChanges()
{
    if (isOnRoll())
        rolls[(size_t) rollPosition].state = createStateXml();
}

void LapizAudioProcessor::goToRoll (int index)
{
    rememberRollChanges();
    rollPosition = index;
    const auto& roll = rolls[(size_t) index];
    applyStateXml (*roll.state); // the stored state has the roll's name and no file, so it counts as that roll again
}

juce::String LapizAudioProcessor::getRollName (int index) const
{
    return juce::isPositiveAndBelow (index, (int) rolls.size()) ? rolls[(size_t) index].name : juce::String();
}

//==============================================================================
// Sounds held apart from the plugin: mixing and sharing

std::map<juce::String, float> LapizAudioProcessor::defaults() const
{
    std::map<juce::String, float> values;
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            values[ranged->getParameterID()] = ranged->getDefaultValue();
    return values;
}

Snapshot LapizAudioProcessor::snapshot() const
{
    Snapshot sound;
    sound.name = getPresetName();
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            sound.values[ranged->getParameterID()] = ranged->getValue();

    const auto choice = getTableChoice();
    switch (choice.kind)
    {
        case TableChoice::Kind::factory:
            sound.recipe = "factory:" + juce::String (choice.factoryIndex);
            break;
        case TableChoice::Kind::drawn:
            if (choice.recipe.isNotEmpty())
                sound.recipe = choice.recipe;
            else
                sound.frames = choice.keyframes;
            break;
        case TableChoice::Kind::file:
            sound.frames = TableRecipes::framesOf (*getTable());
            break;
    }
    if (sound.recipe.isEmpty())
        sound.tableName = choice.name;
    return sound;
}

Snapshot LapizAudioProcessor::snapshotOfFactoryPreset (int index) const
{
    const auto& presets = FactoryPresets::list();
    const auto& preset = presets[(size_t) juce::jlimit (0, (int) presets.size() - 1, index)];
    Snapshot sound;
    sound.name = preset.name;
    sound.values = defaults();
    for (auto& [id, value] : preset.settings)
        if (auto* param = parameters.getParameter (id))
            sound.values[id] = param->convertTo0to1 (value);
    sound.recipe = "factory:" + juce::String (preset.table);
    return sound;
}

Snapshot LapizAudioProcessor::snapshotOfState (const juce::XmlElement& xml, const juce::String& name) const
{
    Snapshot sound;
    sound.name = name;
    sound.values = defaults();
    const auto state = juce::ValueTree::fromXml (xml);
    for (const auto& child : state)
        if (child.hasType ("PARAM"))
            if (auto* param = parameters.getParameter (child["id"].toString()))
                sound.values[child["id"].toString()] = param->convertTo0to1 ((float) child["value"]);

    const auto table = state.getChildWithName ("Wavetable");
    const auto kind = table["kind"].toString();
    if (kind == "drawn" && TableRecipes::isValid (table["recipe"].toString()))
    {
        sound.recipe = table["recipe"].toString();
    }
    else if (kind == "drawn" || kind == "file")
    {
        sound.frames = framesFromTree (table);
        sound.tableName = table["name"].toString();
    }
    if (sound.recipe.isEmpty() && sound.frames.empty())
        sound.recipe = "factory:" + juce::String (juce::jlimit (0, (int) FactoryTables::list.size() - 1, (int) table["index"]));
    return sound;
}

bool LapizAudioProcessor::snapshotOfFile (const juce::File& file, Snapshot& result) const
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return false;
    result = snapshotOfState (*xml, file.getFileNameWithoutExtension());
    return true;
}

Snapshot LapizAudioProcessor::snapshotOfRoll (int index) const
{
    if (index == rollPosition && isOnRoll())
        return snapshot(); // with the changes you've made to it
    index = juce::jlimit (0, (int) rolls.size() - 1, index);
    return snapshotOfState (*rolls[(size_t) index].state, rolls[(size_t) index].name);
}

void LapizAudioProcessor::applySnapshot (const Snapshot& given)
{
    // A new sound needs a name of its own, so it's never taken for the sound playing or an earlier roll
    // (Mix again on the same two sounds could otherwise come up with the same name).
    Snapshot sound = given;
    auto taken = [this] (const juce::String& name)
    {
        if (name == getPresetName())
            return true;
        for (auto& roll : rolls)
            if (roll.name == name)
                return true;
        return false;
    };
    const auto words = juce::StringArray::fromTokens (sound.name, " ", "");
    const auto noun = words.size() > 1 ? words[words.size() - 1] : sound.name;
    for (int attempt = 0; attempt < 40 && taken (sound.name); ++attempt)
        sound.name = Surprise::adjective (surpriseRandom) + " " + noun;
    for (int n = 2; taken (sound.name); ++n)
        sound.name = given.name + " " + juce::String (n);

    rememberRollChanges();
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            const auto found = sound.values.find (ranged->getParameterID());
            ranged->setValueNotifyingHost (found != sound.values.end() ? found->second : ranged->getDefaultValue());
        }
    {
        const juce::ScopedLock lock (tableLock);
        presetName = sound.name;
        presetFile = juce::File();
    }
    if (sound.recipe.isEmpty() || ! selectRecipe (sound.recipe))
    {
        if (! sound.frames.empty())
            selectMadeTable (sound.frames, sound.tableName.isNotEmpty() ? sound.tableName : juce::String ("Shared wave"));
        else
            selectFactoryTable (0);
    }
    addRoll (sound.name);
}

void LapizAudioProcessor::mixWith (juce::Random& random, const Snapshot& other)
{
    lastMix = std::make_unique<std::pair<Snapshot, Snapshot>> (snapshot(), other);
    mixAgain (random);
}

juce::String LapizAudioProcessor::getMixNames() const
{
    return lastMix != nullptr ? lastMix->first.name + " and " + lastMix->second.name : juce::String();
}

void LapizAudioProcessor::mixAgain (juce::Random& random)
{
    if (lastMix != nullptr)
        applySnapshot (Mix::blend (random, lastMix->first, lastMix->second, defaults()));
}

void LapizAudioProcessor::varySound (juce::Random& random)
{
    applySnapshot (Mix::vary (random, snapshot(), defaults()));
}

juce::String LapizAudioProcessor::getShareCode() const
{
    return ShareCode::encode (snapshot(), defaults());
}

bool LapizAudioProcessor::loadShareCode (const juce::String& text)
{
    Snapshot sound;
    if (! ShareCode::decode (text, defaults(), sound))
        return false;
    applySnapshot (sound);
    return true;
}

juce::File LapizAudioProcessor::keepRoll()
{
    if (! isOnRoll())
        return {};
    const auto folder = presetFolder();
    const auto name = juce::File::createLegalFileName (getPresetName());
    auto file = folder.getChildFile (name + presetExtension);
    for (int n = 2; file.exists(); ++n)
        file = folder.getChildFile (name + " " + juce::String (n) + presetExtension);
    return savePresetFile (file) ? file : juce::File();
}

void LapizAudioProcessor::applySound (const juce::String& name, int factoryTable,
                                      const std::vector<std::pair<juce::String, float>>& settings, const juce::String& recipe)
{
    rememberRollChanges();

    // Every control goes back to its default first, so nothing is left over from the last sound.
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());

    for (auto& [id, value] : settings)
        if (auto* param = parameters.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));

    {
        const juce::ScopedLock lock (tableLock);
        presetName = name;
        presetFile = juce::File();
    }
    if (recipe.isNotEmpty() && selectRecipe (recipe))
        return; // (a rolled wave; this also tells the interface to refresh)
    if (factoryTable >= 0)
        selectFactoryTable (factoryTable); // also tells the interface to refresh
    else
        sendChangeMessage(); // the wavetable stays (a roll with the Wave locked)
}

bool LapizAudioProcessor::loadPresetFile (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml != nullptr)
        rememberRollChanges();
    if (xml == nullptr || ! applyStateXml (*xml))
        return false;

    {
        const juce::ScopedLock lock (tableLock);
        presetName = file.getFileNameWithoutExtension();
        presetFile = file;
    }
    sendChangeMessage();
    return true;
}

bool LapizAudioProcessor::savePresetFile (const juce::File& file)
{
    rememberRollChanges();
    {
        const juce::ScopedLock lock (tableLock);
        presetName = file.getFileNameWithoutExtension();
        presetFile = file;
    }

    auto xml = createStateXml();
    const bool saved = xml != nullptr && file.getParentDirectory().createDirectory() && xml->writeTo (file);
    sendChangeMessage();
    return saved;
}

// This creates the plugin when the host (FL Studio) loads it.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LapizAudioProcessor();
}
