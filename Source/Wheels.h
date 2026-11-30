#pragma once

#include <array>
#include <atomic>

// The pitch wheel and the mod wheel on a MIDI keyboard (and the matching wheels on LAPiZ's on-screen piano).
// The voices read these once per audio block. They're set by the processor from the host's MIDI and by the
// on-screen wheels, and they're not part of a preset: how far the pitch wheel bends and what the mod wheel
// does are your own settings (saved with the other settings), so choosing a different sound doesn't change them.
namespace Wheels
{
    // What the mod wheel moves. Same order as the "Mod wheel moves" menu.
    enum ModTarget { vibrato = 0, brightness, waveShape };
    static constexpr std::array<const char*, 3> modTargetNames { "Vibrato", "Brightness", "Wave Shape" };

    // How far the pitch wheel bends, each way, in semitones. 2 is what most synths start with.
    static constexpr std::array<int, 5> bendRanges { 1, 2, 5, 7, 12 };
    inline constexpr int defaultBendRange = 2;

    // What the mod wheel does at the top.
    inline constexpr float vibratoSemitones = 1.0f;  // pitch swings this far each way (at half way: half as far)
    inline constexpr float vibratoHz = 5.5f;         // how fast it wobbles
    inline constexpr float brightnessOctaves = 4.0f; // how far it opens the filter (only has an effect once Brightness is turned down)

    struct State
    {
        std::atomic<float> bend { 0.0f };                         // pitch wheel: -1 (all the way down) to 1 (all the way up)
        std::atomic<float> modWheel { 0.0f };                     // mod wheel: 0 to 1
        std::atomic<float> bendRange { (float) defaultBendRange }; // semitones each way
        std::atomic<float> modTarget { (float) vibrato };         // a ModTarget
    };
}
