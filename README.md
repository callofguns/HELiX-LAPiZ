# LAPiZ

An infinite analog synth plugin by HELiX for FL Studio (VST3, Windows). Click the die ("Surprise me") and
LAPiZ makes a brand-new, musical sound from scratch, so there are endless presets; 260 built-in sounds are
there to start from too. It is built on wavetables and made to be powerful but easy for beginners:
plain-English controls, hover help on everything and live visual feedback.

- **Play** (where LAPiZ opens): a preset library on the left (search, a grid of categories, Favorites, Recent and your own presets; click a sound and it plays a note, the low root of your key, so you hear it right away) and the sound itself: the wavetable you hear with **Attack** and **Release**, and a row of quick controls: Wave Shape, Half Time, Movement (the LFO), Filter (High Pass, Slope, Low Pass), Reverb and Tape.
- **Advanced**: the full synth, on five tabs:
  - **Main** tab: pick a wavetable, shape the tone with a filter (Clean; **Ladder**, a model of the classic transistor ladder filter in vintage analog synths; or **Diode**, a model of the squelchy diode ladder behind acid basslines), add analog drift and warmth with one knob, and set how notes start and end.
  - **Waves** tab: draw your own wavetables with the mouse, blend between keyframes, save them as .wav.
  - **Layers** tab: **Wave 2**, a second wave layered on the first (the same wavetable or another built-in one, with its own Wave Shape, Pitch in semitones and Fine tuning; the two together stay as loud as one); **Pitch Drop**, a pitch envelope that starts each note up to 4 octaves above or below its key and swoops in (kicks, zaps, 808 slides); **Touch**, so harder notes are brighter; **Noise**, breath and air through the filter, for the whole note or as a short chiff at its start; and **LFO 2**, a second movement for another control, in time with the song or at its own speed.
  - **Movement** tab: filter envelope ("Brightness over time"), an LFO ("Movement"), Sub and Glide, and unison ("Thickness": up to 8 detuned copies per note).
  - **Effects** tab: distortion (Soft, or **Overdrive**: the lows stay clean while the mids growl, like the classic green pedals), chorus, **phaser**, ping-pong delay, reverb (with **Shimmer**, which makes the tail ring an octave higher as it fades) and tape. Tape comes last, as if the whole sound were recorded to tape: soft saturation with a little extra low end and a softer top (Warmth), slow pitch drift like an old tape machine (Wobble) and a touch of hiss (Hiss). Along the bottom, **Half Time** plays everything at half speed (an octave lower and twice as slow) in time with the song, in stretches of 1/4, 1/2 or a bar; automate it for half-time drops.
- **Chords** (the button between Play and Advanced): a chord progression generator. **Roll a progression** for a new one every click, or pick the key (or Any key), the mood (Happy, Sad, Dreamy, Dark, Epic, Chill or Any mood) and 4 or 8 chords; the arrows go back to earlier rolls. The **Style** plays them as held chords (Block), in eighths (Pulse), strummed like a guitar (Strum) or one note at a time (Arp), or Any style for a different one each roll. Each chord shows its name, its Roman numeral and the notes on a little keyboard, and the notes are voiced so they move smoothly, with the root in the bass. **Roll a melody** (or a bassline) adds a line that fits the chords. Click a chord to hear it, or **Play** to hear them all on the current sound, a bar each at the song's tempo. Drag the chords (and the line, on its own) straight into FL Studio as MIDI, or **Save MIDI** (Documents\LAPiZ\Chords). Your project remembers its progression.
- **Safety limiter**: the very last thing in LAPiZ keeps the output from ever going over -0.5 dB, however loud a sound gets, so a wild roll can't clip or blast your speakers. Sounds that stay under it pass through untouched.
- **Piano**: a keyboard along the bottom of the window. Click or drag across the keys to play without a MIDI keyboard; notes from FL Studio light up on it. Middle C is C5, as in FL Studio.
- **Sub** (Movement tab): a pure sine one octave below each note, in the middle, for weight under basses.
- **Glide and Mono** (Movement tab): Glide makes notes slide into each other (in Poly, each new note slides in from the last; in Mono, notes slide when keys overlap, and back when you let go). Mono plays one note at a time, like a classic bass synth.
- **Pitch wheel and mod wheel**: the wheels on your MIDI keyboard work, and so do the two wheels beside the piano. The pitch wheel bends notes (by 1, 2, 5, 7 or 12 semitones; the settings menu picks how far) and springs back to the middle. The mod wheel adds vibrato, opens the filter (turn Brightness down first) or moves the wave, as chosen in the settings menu. These two choices are yours, so changing sounds doesn't change them.
- **Roll a new sound** (the big button at the top of Play, and the die in the header): every roll makes a brand-new,
  musical sound from scratch, so there are endless presets. Pick what to roll (Anything, Pads, Plucks, Keys, Bells,
  Leads, Basses, Arps or Textures), use the arrows to go back to an earlier roll (your changes to it are kept), and click the star to keep a roll:
  it's saved into your presets and starred in one click. The padlock **keeps parts of the sound** you like (the wave, envelope,
  filter, movement, thickness or effects) while the die rolls everything else.
  Rolls also use the Layers tab, the phaser and Shimmer now and then (a second wave, a pitch swoop, breath, a second movement), so two rolls of the same kind sound further apart.
  About a third of rolls **grow a wavetable of their own** (a "rolled wave" no other sound has), some start from a
  built-in sound and change it all over, and the die stays away from your last few rolls, so it doesn't repeat itself.
- **Smart die** (the Smart switch beside the big button): rolls lean toward the sounds you starred, built-in ones and your
  own. Each smart roll picks one of your stars, makes a crowd of new rolls of that kind and keeps one that sounds close to it,
  so it's still a brand-new sound; the line under the button says which star it leans toward. It starts gently and leans
  more as you star more, and some rolls always ignore your stars. The arrow beside the switch picks how close to stay (Close to my stars,
  Balanced or Adventurous). Take a star off and the die forgets that sound; turn Smart off and the die rolls as if nothing were starred.
- **Mix** (the two rings beside the die): blends the sound playing with another (a favorite, one of your last rolls, a
  built-in sound or one of your presets) into a new sound between the two, taking some parts from each and blending
  the rest, with a wave that morphs from one sound's wave to the other's. **Mix again** makes another blend of the
  same two; **Vary** changes the sound playing a little, all over.
- **Share codes** (the Share button beside the die, or the preset list): **Copy sound code** puts the whole sound on
  the clipboard as one line of text (like `LAPiZ-1-eNpj...`) to paste anywhere; **Paste sound code** loads one, exactly
  as it was made. A roll's code is a couple of hundred characters; a drawn wavetable makes it longer.
- **Presets**: 260 built-in sounds, soft and magical: pads and arps (including ten warm, tape-style pads), plucks, keys, bells, leads (some sliding, one note at a time), textures and drones, and thick reese, wobble, acid, ladder and diode basses. Among the newest, 25 show off the Layers tab, the Phaser and Shimmer, and 35 lean on vintage circuits: the Ladder and Diode filters, detuned pairs, overdrive and tape. Another 41 go further out: struck and plucked instruments, sync and folded waves, swells and odd textures. Save or load your own (Documents\LAPiZ\Presets).
  Star the ones you like to find them at the top of the list.
- **Any size**: drag the bottom-right corner, or pick 75 % to 200 % in the settings menu. LAPiZ remembers your size.
- **Smooth springy motion**: pages and tabs slide over with a soft blur, the highlight under the chosen tab stretches across to the new one, the die spins and lands on a new face, knobs and sliders glide to a new sound with the numbers counting along, the waves spring up from flat, buttons squish when pressed, and names and messages change with an iOS-style blur. Turn Animations off in the settings menu (LAPiZ also starts with them off if Windows' own animation effects are off).

## Installing

Run `LAPiZ-<version>-setup.exe`. It puts the plugin in `C:\Program Files\Common Files\VST3`
(and, if you choose, the standalone app in `Program Files\HELiX\LAPiZ`).
Then in FL Studio open **Options > Manage plugins**, click **Find installed plugins**, and star LAPiZ.

### Updates

From v1.2 on, LAPiZ keeps itself up to date. When you open its window, it checks GitHub for a new
release (at most every 6 hours). If one exists, it downloads it, checks the file's SHA-256, and
installs it in the background. The footer then says "Updated to vX. Restart FL Studio to use it."
You can turn this off, or check straight away, in the settings (gear) menu.

Updating never needs an administrator prompt: the installer lets normal users change the two
LAPiZ folders (the plugin in `Common Files\VST3\LAPiZ.vst3` and the app folder).
Installs of v1.1 or older have to install v1.2 by hand once.

## Building

Needs Visual Studio Build Tools and CMake. JUCE is a git submodule, so clone with:

    git clone --recurse-submodules <repo url>

Then:

    cmake -S . -B build
    cmake --build build --config Release

The plugin is copied to `Documents\VST3` after every build (FL Studio must be closed while building).
Run the tests with `build\LapizTests_artefacts\Release\LapizTests.exe` (exit code 0 means all passed).
To run them faster, start several copies with `--part <part> <parts>` (parts count from 0), each with its own `HOME` and `TMPDIR` on Linux.

To make the installer, install [Inno Setup 6](https://jrsoftware.org/isinfo.php), build in Release, then run:

    "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe" installer\LAPiZ.iss

The installer is written to `dist\`.

Builds on your own computer don't update themselves. Only release builds do, which are made with
`-DLAPIZ_AUTO_UPDATE=ON`. Add `-DLAPIZ_COPY_AFTER_BUILD=OFF` to skip copying to `Documents\VST3`.

## Releasing a new version

1. Bump the version: the third number for small changes and fixes (`1.2.0` → `1.2.1`), the
   second for new features (`1.2.1` → `1.3.0`). It goes in `CMakeLists.txt`, `Source/Version.h`,
   `installer/LAPiZ.iss` and the website; [CLAUDE.md](CLAUDE.md) lists exactly what to change.
2. Commit and push, then either publish a release on GitHub with a matching tag, such as `v1.2.1`
   or `v1.3` (Releases > Draft a new release), or push the tag yourself:

       git tag v1.2.1
       git push origin v1.2.1

GitHub Actions (`.github/workflows/release.yml`) then builds and tests LAPiZ, makes the installer
and the update zip, and adds them to the GitHub Release along with an `update.json`. Every
installed copy of LAPiZ picks it up from there. If a run fails, fix the problem on master, then
rebuild the same tag with **Actions > Release > Run workflow**.

## License

Copyright (C) 2026 Dhruv

This program is free software: you can redistribute it and/or modify it under the terms of the
GNU Affero General Public License as published by the Free Software Foundation, version 3.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License along with this program
(see [LICENSE](LICENSE)). If not, see <https://www.gnu.org/licenses/>.

### Third-party code and fonts

LAPiZ is built with [JUCE](https://juce.com) 9.0.4, used under the AGPLv3 (JUCE is also available
under a commercial licence), and includes the Inter font (SIL Open Font License 1.1)
and several permissively licensed libraries that come with JUCE (zlib, HarfBuzz, libpng, FLAC,
the VST3 SDK and others). Their licences are reproduced in full in
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt), which the installer also copies next to the app.

VST is a registered trademark of Steinberg Media Technologies GmbH.
