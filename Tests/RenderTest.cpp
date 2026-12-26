// Renders notes through the synth with no host and no speakers, and checks the numbers.
// Run it with: build\LapizTests_artefacts\Release\LapizTests.exe  (exit code 0 means all passed)

#include <algorithm>
#include <set>
#include <cmath>
#include <iostream>
#include <functional>
#include "PluginProcessor.h"
#include "Surprise.h"
#include "Mix.h"
#include "ShareCode.h"
#include "TableRecipes.h"
#include "Circuits.h"
#include "UpdateLogic.h"
#include "FactoryPresets.h"
#include "FactoryTables.h"
#include "WavetableFile.h"
#include "UI/LapizLookAndFeel.h"
#include "UI/WavesPage.h"
#include "PluginEditor.h"
#include "UI/Settings.h"
#include "UI/Favorites.h"

namespace
{
    constexpr double testSampleRate = 48000.0;
    constexpr int blockSize = 512;
    constexpr int noteA3 = 57;  // 220 Hz
    constexpr int noteHigh = 100; // about 2637 Hz: only 9 harmonics fit below half the sample rate

    struct Measurement
    {
        float peak = 0.0f;
        double rms = 0.0;
        double brightness = 0.0; // RMS of the sample-to-sample change / RMS: higher means more treble
        double tailRms = 0.0;    // RMS of the last 100 ms
        bool allFinite = true;
    };

    using Setting = std::pair<const char*, float>; // parameter id, real (not 0..1) value

    void setParam (LapizAudioProcessor& p, const char* id, float realValue)
    {
        auto* param = p.getState().getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (realValue));
    }

    // Plays one note (held for holdSeconds, then released) and returns the left channel.
    std::vector<float> renderSamples (std::initializer_list<Setting> settings, int note,
                                      float holdSeconds, float tailSeconds)
    {
        LapizAudioProcessor processor;
        processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
        processor.prepareToPlay (testSampleRate, blockSize);

        setParam (processor, "position", 2.0f / 3.0f); // saw wave: lots of harmonics, good for testing a filter
        for (auto& s : settings)
            setParam (processor, s.first, s.second);

        const int totalSamples = (int) ((holdSeconds + tailSeconds) * (float) testSampleRate);
        const int releaseAt = (int) (holdSeconds * (float) testSampleRate);
        std::vector<float> left;
        left.reserve ((size_t) totalSamples);

        juce::AudioBuffer<float> buffer (2, blockSize);

        for (int start = 0; start < totalSamples; start += blockSize)
        {
            juce::MidiBuffer midi;
            if (start == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            if (releaseAt >= start && releaseAt < start + blockSize)
                midi.addEvent (juce::MidiMessage::noteOff (1, note), releaseAt - start);

            buffer.clear();
            processor.processBlock (buffer, midi);

            for (int i = 0; i < blockSize; ++i)
                left.push_back (buffer.getSample (0, i));
        }

        return left;
    }

    // Plays one note while the pitch wheel and mod wheel are moved by MIDI. "midiForBlock" adds the wheel messages
    // for each block (block 0 is also where the note starts). Returns the left channel.
    using WheelScript = std::function<void (int block, juce::MidiBuffer&)>;
    std::vector<float> renderWheels (std::initializer_list<Setting> settings, int note, float seconds,
                                     int bendRangeSemitones, int modTarget, const WheelScript& midiForBlock)
    {
        LapizAudioProcessor processor;
        processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
        processor.prepareToPlay (testSampleRate, blockSize);
        processor.getWheels().bendRange.store ((float) bendRangeSemitones);
        processor.getWheels().modTarget.store ((float) modTarget);

        setParam (processor, "position", 0.0f); // a sine wave: its pitch is easy to measure
        for (auto& s : settings)
            setParam (processor, s.first, s.second);

        std::vector<float> left;
        juce::AudioBuffer<float> buffer (2, blockSize);
        const int blocks = (int) (seconds * (float) testSampleRate) / blockSize;

        for (int block = 0; block < blocks; ++block)
        {
            juce::MidiBuffer midi;
            midiForBlock (block, midi);
            if (block == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);

            buffer.clear();
            processor.processBlock (buffer, midi);
            for (int i = 0; i < blockSize; ++i)
                left.push_back (buffer.getSample (0, i));
        }
        return left;
    }

    // The pitch between two moments, from the rising zero crossings (measured to a fraction of a sample).
    double frequencyBetween (const std::vector<float>& samples, double fromSeconds, double toSeconds)
    {
        const size_t start = (size_t) (fromSeconds * testSampleRate), end = std::min (samples.size(), (size_t) (toSeconds * testSampleRate));
        double first = -1.0, last = -1.0;
        int crossings = 0;
        for (size_t i = start + 1; i < end; ++i)
            if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
            {
                const double t = (double) (i - 1) + samples[i - 1] / (samples[i - 1] - samples[i]);
                if (first < 0.0) first = t;
                last = t;
                ++crossings;
            }
        return crossings > 1 ? (crossings - 1) * testSampleRate / (last - first) : 0.0;
    }

    Measurement measure (const std::vector<float>& left, float holdSeconds)
    {
        Measurement m;
        for (float v : left)
        {
            if (! std::isfinite (v)) m.allFinite = false;
            m.peak = std::max (m.peak, std::abs (v));
        }

        // Skip the first 50 ms so the start of the note doesn't skew the measurement.
        const size_t skip = (size_t) (0.05 * testSampleRate);
        const size_t holdEnd = (size_t) (holdSeconds * (float) testSampleRate);
        double sumSq = 0.0, diffSq = 0.0;
        for (size_t i = skip + 1; i < holdEnd; ++i)
        {
            sumSq += (double) left[i] * left[i];
            const double d = (double) left[i] - left[i - 1];
            diffSq += d * d;
        }
        const double n = (double) (holdEnd - skip - 1);
        m.rms = std::sqrt (sumSq / n);
        m.brightness = m.rms > 0.0 ? std::sqrt (diffSq / n) / m.rms : 0.0;

        const size_t tailStart = left.size() - (size_t) (0.1 * testSampleRate);
        double tailSq = 0.0;
        for (size_t i = tailStart; i < left.size(); ++i)
            tailSq += (double) left[i] * left[i];
        m.tailRms = std::sqrt (tailSq / (double) (left.size() - tailStart));

        return m;
    }

    Measurement render (std::initializer_list<Setting> settings, float holdSeconds = 0.5f, float tailSeconds = 1.0f)
    {
        return measure (renderSamples (settings, noteA3, holdSeconds, tailSeconds), holdSeconds);
    }

    // The fraction of a signal's energy that is NOT at a multiple of frequencyHz.
    // For a clean note this is close to zero; aliasing puts energy between the harmonics.
    double nonHarmonicFraction (const std::vector<float>& signal, size_t start, double frequencyHz)
    {
        constexpr int order = 15;
        constexpr int n = 1 << order;

        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) n, juce::dsp::WindowingFunction<float>::hann);

        std::vector<float> data ((size_t) n * 2, 0.0f);
        std::copy (signal.begin() + (std::ptrdiff_t) start, signal.begin() + (std::ptrdiff_t) start + n, data.begin());
        window.multiplyWithWindowingTable (data.data(), (size_t) n);
        fft.performRealOnlyForwardTransform (data.data());

        // Mark the bins around DC and around every harmonic as "expected".
        std::vector<char> expected ((size_t) n / 2 + 1, 0);
        for (int b = 0; b <= 4; ++b)
            expected[(size_t) b] = 1;
        for (int h = 1; (double) h * frequencyHz < testSampleRate / 2.0; ++h)
        {
            const int centre = (int) std::lround ((double) h * frequencyHz * n / testSampleRate);
            for (int b = centre - 4; b <= centre + 4; ++b)
                if (b >= 0 && b <= n / 2)
                    expected[(size_t) b] = 1;
        }

        double total = 0.0, unexpected = 0.0;
        for (int b = 0; b <= n / 2; ++b)
        {
            const double re = data[(size_t) b * 2], im = data[(size_t) b * 2 + 1];
            const double energy = re * re + im * im;
            total += energy;
            if (! expected[(size_t) b])
                unexpected += energy;
        }
        return total > 0.0 ? unexpected / total : 0.0;
    }

    // Brightness (see Measurement) of a stretch of the signal, from startSec to endSec.
    double brightnessBetween (const std::vector<float>& s, double startSec, double endSec)
    {
        const auto a = (size_t) (startSec * testSampleRate) + 1, b = (size_t) (endSec * testSampleRate);
        double sumSq = 0.0, diffSq = 0.0;
        for (size_t i = a; i < b; ++i)
        {
            sumSq += (double) s[i] * s[i];
            const double d = (double) s[i] - s[i - 1];
            diffSq += d * d;
        }
        return sumSq > 0.0 ? std::sqrt (diffSq / sumSq) : 0.0;
    }

    double rmsBetween (const std::vector<float>& s, double startSec, double endSec)
    {
        const auto a = (size_t) (startSec * testSampleRate), b = (size_t) (endSec * testSampleRate);
        double sumSq = 0.0;
        for (size_t i = a; i < b; ++i)
            sumSq += (double) s[i] * s[i];
        return std::sqrt (sumSq / (double) (b - a));
    }

    bool allFinite (const std::vector<float>& s)
    {
        return std::all_of (s.begin(), s.end(), [] (float v) { return std::isfinite (v); });
    }

    float peakOf (const std::vector<float>& s)
    {
        float peak = 0.0f;
        for (float v : s) peak = std::max (peak, std::abs (v));
        return peak;
    }

    // Lowest and highest brightness across 25 ms slices from 0.1 s to endSec.
    std::pair<double, double> brightnessRange (const std::vector<float>& s, double endSec)
    {
        double lo = 1.0e9, hi = 0.0;
        for (double t = 0.1; t + 0.025 <= endSec; t += 0.025)
        {
            const double b = brightnessBetween (s, t, t + 0.025);
            lo = std::min (lo, b);
            hi = std::max (hi, b);
        }
        return { lo, hi };
    }

    double rmsOfWave (const Wavetable& table, float position, int level)
    {
        double sum = 0.0;
        constexpr int n = 4096;
        for (int i = 0; i < n; ++i)
        {
            const float v = table.getSample (0.9999f * (float) i / (float) n, position, level);
            sum += (double) v * v;
        }
        return std::sqrt (sum / n);
    }

    // Plays one held note for `seconds` and returns both channels.
    std::pair<std::vector<float>, std::vector<float>> renderStereo (std::initializer_list<Setting> settings, float seconds)
    {
        LapizAudioProcessor processor;
        processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
        processor.prepareToPlay (testSampleRate, blockSize);
        setParam (processor, "position", 2.0f / 3.0f);
        for (auto& s : settings)
            setParam (processor, s.first, s.second);

        std::vector<float> left, right;
        juce::AudioBuffer<float> buffer (2, blockSize);
        for (int start = 0; start < (int) (seconds * (float) testSampleRate); start += blockSize)
        {
            juce::MidiBuffer midi;
            if (start == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
            buffer.clear();
            processor.processBlock (buffer, midi);
            for (int i = 0; i < blockSize; ++i)
            {
                left.push_back (buffer.getSample (0, i));
                right.push_back (buffer.getSample (1, i));
            }
        }
        return { left, right };
    }

    // RMS of (left - right) relative to the RMS of left: 0 means mono, higher means wider.
    double sideAmount (const std::pair<std::vector<float>, std::vector<float>>& s)
    {
        double side = 0.0, mid = 0.0;
        for (size_t i = (size_t) (0.05 * testSampleRate); i < s.first.size(); ++i)
        {
            const double d = (double) s.first[i] - s.second[i];
            side += d * d;
            mid += (double) s.first[i] * s.first[i];
        }
        return mid > 0.0 ? std::sqrt (side / mid) : 0.0;
    }

    // Loads a built-in preset and plays a three-note chord for 1.5 seconds.
    // "loudest" is the level of the loudest 0.3 seconds, closer to how loud a short note sounds than the overall rms.
    struct PresetLevel { bool finite = true; float peak = 0.0f; double rms = 0.0, loudest = 0.0; juce::String loadedName;
                         std::vector<float> samples; };

    // What a chord sounds like, whatever its volume: how strong 24 bands (60 Hz to 16 kHz) are at five moments of
    // the note, in dB below the loudest. The --presets tool prints it, to find built-in sounds that are too alike.
    std::vector<double> character (const std::vector<float>& samples)
    {
        constexpr int order = 11, size = 1 << order, bands = 24;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
        const double moments[] { 0.0, 0.08, 0.25, 0.6, 1.0, 1.5 };
        std::vector<double> power;
        for (int m = 0; m < 5; ++m)
        {
            std::vector<double> sums ((size_t) bands, 1.0e-12);
            const int from = (int) (moments[m] * testSampleRate), to = (int) (moments[m + 1] * testSampleRate);
            int frames = 0;
            for (int start = from; start == from || start + size <= to; start += size / 2, ++frames)
            {
                std::vector<float> data ((size_t) (2 * size), 0.0f);
                for (int i = 0; i < size && start + i < (int) samples.size(); ++i)
                    data[(size_t) i] = samples[(size_t) (start + i)];
                window.multiplyWithWindowingTable (data.data(), (size_t) size);
                fft.performFrequencyOnlyForwardTransform (data.data());
                for (int bin = 1; bin < size / 2; ++bin)
                {
                    const double hz = bin * testSampleRate / size;
                    const int band = (int) std::floor (bands * std::log (hz / 60.0) / std::log (16000.0 / 60.0));
                    if (hz >= 60.0 && band < bands)
                        sums[(size_t) band] += (double) data[(size_t) bin] * data[(size_t) bin];
                }
            }
            for (double sum : sums)
                power.push_back (sum / frames);
        }
        const double top = *std::max_element (power.begin(), power.end());
        for (double& p : power)
            p = std::max (-50.0, 10.0 * std::log10 (p / top));
        return power;
    }

    PresetLevel playChord (const std::function<void (LapizAudioProcessor&)>& load)
    {
        LapizAudioProcessor processor;
        processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
        processor.prepareToPlay (testSampleRate, blockSize);
        load (processor);

        PresetLevel level;
        juce::AudioBuffer<float> buffer (2, blockSize);
        double sumSq = 0.0;
        const int blocks = (int) (1.5 * testSampleRate) / blockSize;
        std::vector<double> blockSumSq;
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                for (int note : { 48, 55, 60 }) // a chord, so pads and leads get a fair test
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            buffer.clear();
            processor.processBlock (buffer, midi);
            double thisBlock = 0.0;
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < blockSize; ++s)
                {
                    const float v = buffer.getSample (c, s);
                    level.finite = level.finite && std::isfinite (v);
                    level.peak = std::max (level.peak, std::abs (v));
                    thisBlock += (double) v * v;
                }
            for (int s = 0; s < blockSize; ++s)
                level.samples.push_back (0.5f * (buffer.getSample (0, s) + buffer.getSample (1, s)));
            sumSq += thisBlock;
            blockSumSq.push_back (thisBlock);
        }
        level.rms = std::sqrt (sumSq / (2.0 * blocks * blockSize));

        const int window = juce::jmax (1, (int) (0.3 * testSampleRate) / blockSize);
        for (int start = 0; start + window <= blocks; ++start)
        {
            double windowSumSq = 0.0;
            for (int b = start; b < start + window; ++b)
                windowSumSq += blockSumSq[(size_t) b];
            level.loudest = std::max (level.loudest, std::sqrt (windowSumSq / (2.0 * window * blockSize)));
        }
        level.loadedName = processor.getPresetName();
        return level;
    }

    PresetLevel playPresetChord (int index)
    {
        return playChord ([index] (LapizAudioProcessor& p) { p.loadFactoryPreset (index); });
    }

    int failures = 0;

    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "PASS  " : "FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }
}

// LapizTests.exe --snapshot <file.png>: draws the Waves tab with a drawing loaded and saves a picture of it.
static int saveWavesSnapshot (const juce::File& file)
{
    LapizAudioProcessor processor;
    std::vector<Wavetable::Frame> frames;
    for (int f = 0; f < 3; ++f)
    {
        Wavetable::Frame frame ((size_t) Wavetable::tableSize);
        for (int i = 0; i < Wavetable::tableSize; ++i)
        {
            const float p = (float) i / (float) Wavetable::tableSize;
            frame[(size_t) i] = f == 0 ? std::sin (juce::MathConstants<float>::twoPi * p)
                              : f == 1 ? (p < 0.3f ? 0.9f : p < 0.6f ? -0.4f : -0.8f + p * 0.5f)
                                       : std::round (std::sin (juce::MathConstants<float>::twoPi * p) * 4.0f) / 4.0f;
        }
        frames.push_back (std::move (frame));
    }
    processor.setDrawnTable (frames, "My drawing");

    juce::SharedResourcePointer<Theme::Fonts> fonts;
    LapizLookAndFeel lookAndFeel;
    WavesPage page (processor, [] (juce::Component&, const juce::String&) {});
    page.setLookAndFeel (&lookAndFeel);
    page.setBounds (0, 0, 900, 490);

    juce::Image image (juce::Image::ARGB, 900, 490, true);
    {
        juce::Graphics g (image);
        g.fillAll (Theme::get().ground);
        page.paintEntireComponent (g, true);
    }
    page.setLookAndFeel (nullptr);

    file.deleteFile();
    juce::FileOutputStream out (file);
    return juce::PNGImageFormat().writeImageToStream (image, out) ? 0 : 1;
}

// LapizTests.exe --window <file.png> [simple|waves|advanced|effects|play|chords] [daylight] [2x] [surprise]
//                [preset=<name>] [size=<percent>] [style=<Block|Pulse|Strum|Arp>] [line=melody|bassline] [locked] [star=<name> roll=<seed>]:
// draws the whole plugin window on one tab and saves a picture of it (the website's screenshots).
// Finds a button by its words or its title (what a screen reader says).
static juce::Button* findButton (juce::Component& root, const juce::String& name)
{
    if (auto* b = dynamic_cast<juce::Button*> (&root); b != nullptr && (b->getButtonText() == name || b->getTitle() == name))
        return b;
    for (auto* child : root.getChildren())
        if (auto* found = findButton (*child, name))
            return found;
    return nullptr;
}

// Clicks a button the way the mouse does, without needing a screen.
static void clickButton (juce::Button& b)
{
    if (b.getClickingTogglesState())
        b.setToggleState (b.getRadioGroupId() != 0 || ! b.getToggleState(), juce::dontSendNotification);
    struct Clicker : juce::Button { using juce::Button::clicked; };
    static_cast<Clicker&> (b).clicked(); // the die's spin
    if (b.onClick)
        b.onClick();
}

static int saveWindowSnapshot (const juce::File& file, const juce::StringArray& options)
{
    const bool daylight = options.contains ("daylight");
    const float scale = options.contains ("2x") ? 2.0f : 1.0f;
    juce::String page = "simple";
    for (auto name : { "waves", "layers", "advanced", "effects" })
        if (options.contains (name))
            page = name;

    LapizAudioProcessor processor;
    if (page == "waves")
    {
        // Show a drawing, like the Waves snapshot.
        std::vector<Wavetable::Frame> frames;
        for (int f = 0; f < 3; ++f)
        {
            Wavetable::Frame frame ((size_t) Wavetable::tableSize);
            for (int i = 0; i < Wavetable::tableSize; ++i)
            {
                const float p = (float) i / (float) Wavetable::tableSize;
                frame[(size_t) i] = f == 0 ? std::sin (juce::MathConstants<float>::twoPi * p)
                                  : f == 1 ? (p < 0.3f ? 0.9f : p < 0.6f ? -0.4f : -0.8f + p * 0.5f)
                                           : std::round (std::sin (juce::MathConstants<float>::twoPi * p) * 4.0f) / 4.0f;
            }
            frames.push_back (std::move (frame));
        }
        processor.setDrawnTable (frames, "My drawing");
    }
    for (auto& option : options)
        if (option.startsWith ("preset="))
            for (int i = 0; i < (int) FactoryPresets::list().size(); ++i)
                if (option.fromFirstOccurrenceOf ("preset=", false, false) == FactoryPresets::list()[(size_t) i].name)
                    processor.loadFactoryPreset (i);
    if (options.contains ("surprise"))
    {
        juce::Random random (7);
        processor.loadSurprise (random);
    }
    for (auto& option : options)
        if (option.startsWith ("star=")) // star=<preset>: the roll below leans toward it (the smart die)
            for (int i = 0; i < (int) FactoryPresets::list().size(); ++i)
                if (option.fromFirstOccurrenceOf ("=", false, false) == FactoryPresets::list()[(size_t) i].name)
                    processor.setTaste ({ processor.starOf (processor.snapshotOfFactoryPreset (i)) }, Taste::Lean::close);
    for (auto& option : options)
        if (option.startsWith ("roll=")) // roll=<seed>: the die's roll from that seed
        {
            juce::Random random (option.fromFirstOccurrenceOf ("roll=", false, false).getLargeIntValue());
            processor.loadSurprise (random);
        }
    if (options.contains ("chords"))
    {
        // A progression, with its second chord playing (lit on the piano below).
        // style=<Block|Pulse|Strum|Arp> plays it in that style; line=melody or line=bassline adds a line.
        juce::Random random (11);
        auto style = Chords::Style::block;
        for (auto& option : options)
            for (int st = 1; st < (int) Chords::styleNames.size(); ++st)
                if (option.equalsIgnoreCase (juce::String ("style=") + Chords::styleNames[(size_t) st]))
                    style = (Chords::Style) st;
        processor.rollProgression (random, Chords::Mood::dreamy, 9, 4, style);
        if (options.contains ("line=melody"))   processor.rollLine (random, Chords::Line::melody);
        if (options.contains ("line=bassline")) processor.rollLine (random, Chords::Line::bassline);
        for (int n : processor.getProgression().chords[1].notes)
            processor.getKeyboardState().noteOn (1, n, 0.8f);
    }
    else
    {
    processor.getKeyboardState().noteOn (1, 60, 0.8f); // a C major chord held on the piano
    processor.getKeyboardState().noteOn (1, 64, 0.8f);
    processor.getKeyboardState().noteOn (1, 67, 0.8f);
    }

    // The editor opens on the tab and look saved in the settings, so set those for the picture and put them back after.
    const auto previousPage = Settings::loadPage();
    const auto previousView = Settings::loadView();
    const auto previousLook = Settings::loadLook();
    const auto previousScale = Settings::loadWindowScale();
    Settings::savePage (page);
    Settings::saveView (options.contains ("play") ? "play" : options.contains ("chords") ? "chords" : "edit"); // "play" pictures the Play view
    Settings::saveLook (daylight ? Theme::Look::daylight : Theme::Look::dark);
    Settings::saveWindowScale (1.0f);
    const auto previousLocks = Settings::loadRollLocks();
    Settings::saveRollLocks (options.contains ("locked") ? (Surprise::lockWave | Surprise::lockFilter) : 0); // "locked": the padlock on

    int result = 1;
    {
        LapizAudioProcessorEditor editor (processor);
        for (auto& option : options)
            if (option.startsWith ("size="))  // e.g. size=150 opens the window at 150 %
                editor.setScale (option.fromFirstOccurrenceOf ("size=", false, false).getFloatValue() / 100.0f);

        // Animations, pictured partway through: click=<button> (Play, Chords, Advanced, Main, Waves, Movement,
        // Effects, or a die like "Roll a new sound") clicks it, then at=<seconds> moves the clock on before the picture.
        // Without these the picture shows everything at rest.
        Motion::setOn (false);
        double at = 0.0;
        for (auto& option : options)
            if (option.startsWith ("at="))
                at = option.fromFirstOccurrenceOf ("at=", false, false).getDoubleValue();
        for (auto& option : options)
            if (option.startsWith ("click="))
            {
                Motion::setOn (true);
                Motion::pretendShowing() = true;
                Motion::Driver::advanceAll (0.0);
                if (auto* button = findButton (editor, option.fromFirstOccurrenceOf ("click=", false, false)))
                    clickButton (*button);
                processor.dispatchPendingMessages(); // what the plugin's message loop would do: the pages hear about the change
            }
        Motion::Driver::advanceAll (at);
        juce::Image image (juce::Image::ARGB, juce::roundToInt ((float) editor.getWidth() * scale),
                           juce::roundToInt ((float) editor.getHeight() * scale), true);
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (scale));
            editor.paintEntireComponent (g, true);
        }
        file.deleteFile();
        juce::FileOutputStream out (file);
        result = juce::PNGImageFormat().writeImageToStream (image, out) ? 0 : 1;
    }

    Settings::saveView (previousView);
    Settings::savePage (previousPage);
    Settings::saveLook (previousLook);
    Settings::saveWindowScale (previousScale);
    Settings::saveRollLocks (previousLocks);
    Theme::currentLook() = previousLook;
    return result;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    if (argc >= 3 && juce::String (argv[1]) == "--window")
    {
        juce::StringArray options;
        for (int i = 3; i < argc; ++i)
            options.add (juce::String (argv[i]));
        return saveWindowSnapshot (juce::File (juce::String (argv[2])), options);
    }

    if (argc == 3 && juce::String (argv[1]) == "--snapshot")
        return saveWavesSnapshot (juce::File (juce::String (argv[2])));

    // LapizTests.exe --roll <seed>: prints what the die makes from that seed (for balancing rolls).
    if (argc == 3 && juce::String (argv[1]) == "--roll")
    {
        juce::Random random (juce::String (argv[2]).getLargeIntValue());
        const auto sound = Surprise::make (random);
        std::cout << sound.name << ", table " << sound.table << ", rolled wave " << (juce::int64) sound.growSeed << std::endl;
        for (auto& [id, value] : sound.settings)
            std::cout << "  " << id << " " << value << std::endl;
        return 0;
    }

    // LapizTests.exe --presets: prints how loud each built-in preset plays a chord, for balancing them, and its character.
    // With Analog up every note starts differently, so each chord is played 8 times: the highest peak
    // and the average of the other measurements are printed.
    // "--presets <part> <parts>" measures only every <parts>th one, so several can run side by side.
    if ((argc == 2 || argc == 4) && juce::String (argv[1]) == "--presets")
    {
        constexpr int tries = 8;
        const int parts = argc == 4 ? juce::jmax (1, juce::String (argv[3]).getIntValue()) : 1;
        const int part = argc == 4 ? juce::jlimit (0, parts - 1, juce::String (argv[2]).getIntValue()) : 0;
        for (int i = part; i < (int) FactoryPresets::list().size(); i += parts)
        {
            float peak = 0.0f;
            double rms = 0.0, loudest = 0.0;
            std::vector<double> sound;
            for (int t = 0; t < tries; ++t)
            {
                const auto level = playPresetChord (i);
                peak = std::max (peak, level.peak);
                rms += level.rms / tries;
                loudest += level.loudest / tries;
                const auto bands = character (level.samples);
                sound.resize (bands.size());
                for (size_t b = 0; b < bands.size(); ++b)
                    sound[b] += bands[b] / tries;
            }
            std::cout << FactoryPresets::list()[(size_t) i].name << "\t" << peak << "\t" << rms << "\t" << loudest << "\t";
            for (double band : sound)
                std::cout << juce::roundToInt (band) << " ";
            std::cout << std::endl;
        }
        return 0;
    }

    // "--part <part> <parts>" runs only every <parts>th section below, so several can run side by side (give
    // each its own HOME and TMPDIR). Without it every section runs.
    const bool inParts = argc == 4 && juce::String (argv[1]) == "--part";
    const int testParts = inParts ? juce::jmax (1, juce::String (argv[3]).getIntValue()) : 1;
    const int testPart = inParts ? juce::jlimit (0, testParts - 1, juce::String (argv[2]).getIntValue()) : 0;
    int section = 0;
    const auto inThisPart = [&] { return section++ % testParts == testPart; };

    // ---- Basic sound and filter ----
    const auto open = render ({});
    std::cout << "open filter:  peak " << open.peak << "  rms " << open.rms << "  brightness " << open.brightness << std::endl;

    check (open.allFinite, "output is finite (no NaN or infinity)");
    check (open.rms > 0.01, "a held note makes sound");
    check (open.peak < 1.0f, "output stays below full scale at default settings");
    check (open.tailRms < 1.0e-4, "note is silent after release finishes");

    const auto dark = render ({ { "cutoff", 200.0f } });
    std::cout << "low-pass 200 Hz:  rms " << dark.rms << "  brightness " << dark.brightness << std::endl;
    check (dark.allFinite && dark.rms > 0.0, "low-pass at 200 Hz still passes the note");
    check (dark.brightness < 0.5 * open.brightness, "low-pass at 200 Hz removes most treble");

    const auto thin = render ({ { "filterType", 1.0f }, { "cutoff", 5000.0f } });
    std::cout << "high-pass 5 kHz:  rms " << thin.rms << "  brightness " << thin.brightness << std::endl;
    check (thin.allFinite, "high-pass output is finite");
    check (thin.rms < 0.3 * open.rms, "high-pass at 5 kHz removes most of the energy of a low note");

    const auto band = render ({ { "filterType", 2.0f }, { "cutoff", 660.0f } });
    std::cout << "band-pass 660 Hz:  peak " << band.peak << "  rms " << band.rms << std::endl;
    check (band.allFinite && band.rms > 0.0, "band-pass output is finite and not silent");
    check (band.peak < open.peak * 2.0f, "band-pass is not much louder than the unfiltered note");

    const auto edgy = render ({ { "cutoff", 440.0f }, { "resonance", 1.0f } });
    std::cout << "low-pass 440 Hz, max emphasis:  peak " << edgy.peak << std::endl;
    check (edgy.allFinite, "maximum emphasis stays finite (filter is stable)");
    check (edgy.peak < 2.0f, "maximum emphasis does not blow up in level");

    // ---- Band-limited wavetables ----
    const Wavetable table = FactoryTables::make (0);

    double sineError = 0.0;
    for (int level = 1; level < Wavetable::numLevels; ++level)
        for (int i = 0; i < 64; ++i)
        {
            const float phase = 0.9999f * (float) i / 64.0f;
            sineError = std::max (sineError, (double) std::abs (table.getSample (phase, 0.0f, level)
                                                                - std::sin (juce::MathConstants<float>::twoPi * phase)));
        }
    std::cout << "sine frame, worst error across all levels: " << sineError << std::endl;
    check (sineError < 0.01, "the sine frame is unchanged by band-limiting at every level");

    const double sawRms0 = rmsOfWave (table, 2.0f / 3.0f, 0);
    const double sawRms3 = rmsOfWave (table, 2.0f / 3.0f, 4); // 128 harmonics
    std::cout << "saw rms, as drawn " << sawRms0 << "  with 128 harmonics " << sawRms3 << std::endl;
    check (sawRms3 > 0.98 * sawRms0 && sawRms3 < 1.001 * sawRms0, "band-limiting keeps the saw's level (rebuild is correctly scaled)");

    check (table.levelForFrequency (20.0, testSampleRate) == 1, "a 20 Hz note uses the full-detail level");
    bool allFit = true;
    for (double f = 20.0; f < 12000.0; f *= 1.05)
    {
        const int level = table.levelForFrequency (f, testSampleRate);
        if ((double) Wavetable::maxHarmonics (level) * f > testSampleRate / 2.0)
            allFit = false;
    }
    check (allFit, "for every note, the chosen level keeps all harmonics below half the sample rate");

    // ---- Aliasing, measured on a high note ----
    const double highFreq = 440.0 * std::pow (2.0, (noteHigh - 69) / 12.0);
    const auto lapizHigh = renderSamples ({}, noteHigh, 1.5f, 0.1f);

    std::vector<float> naive (lapizHigh.size());
    for (size_t i = 0; i < naive.size(); ++i)
    {
        const double phase = std::fmod (highFreq * (double) i / testSampleRate, 1.0);
        naive[i] = (float) (2.0 * phase - 1.0);
    }

    const size_t analysisStart = (size_t) (0.5 * testSampleRate);
    const double naiveFraction = nonHarmonicFraction (naive, analysisStart, highFreq);
    const double lapizFraction = nonHarmonicFraction (lapizHigh, analysisStart, highFreq);
    std::cout << "note " << noteHigh << " (" << highFreq << " Hz): energy between the harmonics -- "
              << "naive saw " << 10.0 * std::log10 (naiveFraction) << " dB, LAPiZ "
              << 10.0 * std::log10 (std::max (lapizFraction, 1.0e-12)) << " dB" << std::endl;
    check (naiveFraction > 1.0e-3, "the measurement detects aliasing in a naive saw (above -30 dB)");
    check (lapizFraction < 1.0e-5, "LAPiZ's high note has almost no energy between the harmonics (below -50 dB)");

    // The Analog saturation adds harmonics, so check it doesn't add much aliasing to the same high note.
    // (Fed straight from a clean saw, because drift would move the pitch the measurement relies on.)
    if (inThisPart())
    {
        juce::AudioBuffer<float> saw (2, (int) lapizHigh.size());
        for (int i = 0; i < saw.getNumSamples(); ++i)
        {
            float v = 0.0f;
            for (int k = 1; (double) k * highFreq < testSampleRate / 2.0; ++k)
                v -= std::sin ((float) (juce::MathConstants<double>::twoPi * k * highFreq * i / testSampleRate)) / (float) k;
            saw.setSample (0, i, 0.5f * v);
            saw.setSample (1, i, 0.5f * v);
        }
        Analog::Saturator saturator;
        saturator.prepare (testSampleRate, saw.getNumSamples());
        saturator.process (saw, 1.0f);
        const std::vector<float> saturated (saw.getReadPointer (0), saw.getReadPointer (0) + saw.getNumSamples());
        const double saturatedFraction = nonHarmonicFraction (saturated, analysisStart, highFreq);
        std::cout << "note " << noteHigh << " through Analog saturation: energy between the harmonics "
                  << 10.0 * std::log10 (std::max (saturatedFraction, 1.0e-12)) << " dB" << std::endl;
        check (saturatedFraction < 1.0e-4, "Analog saturation adds very little aliasing to a high note (below -40 dB)");
    }

    // ---- Filter envelope ----
    if (inThisPart())
    {
        const auto opening = renderSamples ({ { "cutoff", 200.0f }, { "fenvAmount", 1.0f }, { "fenvAttack", 0.001f },
                                              { "fenvDecay", 0.3f }, { "fenvSustain", 0.0f } }, noteA3, 1.0f, 0.5f);
        const double early = brightnessBetween (opening, 0.01, 0.06), late = brightnessBetween (opening, 0.8, 0.95);
        std::cout << "filter envelope, Sweep +100 %:  brightness early " << early << "  late " << late << std::endl;
        check (allFinite (opening), "filter envelope output is finite");
        check (early > 2.0 * late, "a positive Sweep makes the start of the note brighter than the held part");

        const auto closing = renderSamples ({ { "cutoff", 5000.0f }, { "fenvAmount", -1.0f }, { "fenvAttack", 0.001f },
                                              { "fenvDecay", 0.3f }, { "fenvSustain", 0.0f } }, noteA3, 1.0f, 0.5f);
        const double earlyDark = brightnessBetween (closing, 0.01, 0.06), lateDark = brightnessBetween (closing, 0.8, 0.95);
        std::cout << "filter envelope, Sweep -100 %:  brightness early " << earlyDark << "  late " << lateDark << std::endl;
        check (earlyDark < 0.5 * lateDark, "a negative Sweep makes the start of the note darker than the held part");
    }

    // ---- LFO ----
    if (inThisPart())
    {
        const auto steady = renderSamples ({ { "cutoff", 400.0f } }, noteA3, 1.0f, 0.2f);
        const auto still = brightnessRange (steady, 1.0);
        const auto wobbling = renderSamples ({ { "cutoff", 400.0f }, { "lfoAmount", 0.4f }, { "lfoSync", 0.0f },
                                               { "lfoRate", 2.0f } }, noteA3, 1.0f, 0.2f);
        const auto moving = brightnessRange (wobbling, 1.0);
        std::cout << "LFO on Brightness:  brightness range off " << still.first << " - " << still.second
                  << "   on " << moving.first << " - " << moving.second << std::endl;
        check (still.second < 1.1 * still.first, "with Wobble at 0 the brightness stays still");
        check (moving.second > 2.0 * moving.first, "with Wobble up, the LFO moves the brightness");

        // Square LFO on volume, synced to 1/4 notes. With no host the tempo is 120 BPM, so 2 cycles per second.
        const auto chopped = renderSamples ({ { "lfoTarget", (float) Lfo::volume }, { "lfoShape", (float) Lfo::square },
                                              { "lfoAmount", 1.0f }, { "lfoSync", 1.0f },
                                              { "lfoDivision", (float) Lfo::defaultDivision } }, noteA3, 2.05f, 0.2f);
        int rises = 0;
        bool wasLoud = true;
        double loudest = 0.0;
        for (double t = 0.1; t < 2.0; t += 0.01)
            loudest = std::max (loudest, rmsBetween (chopped, t, t + 0.01));
        for (double t = 0.1; t < 2.0; t += 0.01)
        {
            const bool loud = rmsBetween (chopped, t, t + 0.01) > 0.5 * loudest;
            if (loud && ! wasLoud) ++rises;
            wasLoud = loud;
        }
        std::cout << "LFO square on Volume at 1/4, 120 BPM:  " << rises << " restarts of sound in 1.9 s" << std::endl;
        // Loud from 0, quiet from 0.25 s, loud again at 0.5, 1.0 and 1.5 s.
        check (rises == 3, "tempo-synced LFO runs at the right speed (2 cycles per second at 120 BPM, 1/4)");

        const auto siren = renderSamples ({ { "lfoTarget", (float) Lfo::pitch }, { "lfoAmount", 1.0f },
                                            { "lfoSync", 0.0f }, { "lfoRate", 5.0f }, { "lfoRetrigger", 1.0f } },
                                          noteHigh, 1.0f, 0.5f);
        std::cout << "LFO on Pitch, full amount, high note:  peak " << peakOf (siren) << std::endl;
        check (allFinite (siren) && peakOf (siren) < 1.0f, "a full pitch LFO on a high note stays finite and below full scale");

        const auto shaped = renderSamples ({ { "lfoTarget", (float) Lfo::position }, { "lfoAmount", 1.0f },
                                             { "lfoShape", (float) Lfo::random } }, noteA3, 1.0f, 0.5f);
        check (allFinite (shaped) && peakOf (shaped) < 1.0f, "a random LFO on Wave Shape stays finite and below full scale");
    }

    // ---- Built-in wavetables ----
    if (inThisPart())
    {
        bool allGood = true;
        for (int t = 0; t < (int) FactoryTables::list.size(); ++t)
        {
            const auto factory = FactoryTables::make (t);
            float peak = 0.0f;
            bool finite = true;
            for (int level = 0; level < Wavetable::numLevels; ++level)
                for (int i = 0; i < 512; ++i)
                {
                    const float v = factory.getSample (0.9999f * (float) i / 512.0f, (float) (i % 7) / 6.0f, level);
                    finite = finite && std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                }
            std::cout << "table " << FactoryTables::list[(size_t) t].name << ": " << factory.getNumFrames()
                      << " waves, peak " << peak << std::endl;
            if (! finite || peak > 1.4f || peak < 0.5f)
                allGood = false;
        }
        check (allGood, "every built-in wavetable builds, is finite and has a sensible level");

        // Render a note through each built-in table (picked the way the interface does).
        bool allPlay = true;
        for (int t = 0; t < (int) FactoryTables::list.size(); ++t)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            processor.selectFactoryTable (t);
            setParam (processor, "position", 0.6f);

            juce::AudioBuffer<float> buffer (2, blockSize);
            float peak = 0.0f;
            for (int b = 0; b < 40; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                peak = std::max (peak, buffer.getMagnitude (0, 0, blockSize));
                if (buffer.getMagnitude (0, 0, blockSize) > 0.0f && ! std::isfinite (buffer.getSample (0, 0)))
                    allPlay = false;
            }
            if (! std::isfinite (peak) || peak <= 0.01f || peak >= 1.0f)
                allPlay = false;
        }
        check (allPlay, "every built-in wavetable plays a note that is audible and below full scale");
    }

    // ---- Drawn wavetables ----
    if (inThisPart())
    {
        // A wave drawn entirely above the middle line has a DC offset, which must not reach the speakers.
        const Wavetable lifted (std::vector<Wavetable::Frame> { Wavetable::Frame ((size_t) Wavetable::tableSize, 0.5f) });
        check (std::abs (lifted.getSample (0.3f, 0.0f, 1)) < 1.0e-4f, "a drawn wave's DC offset is removed from what you hear");
        check (std::abs (lifted.getSample (0.3f, 0.0f, 0) - 0.5f) < 1.0e-6f, "the display still shows the wave exactly as drawn");

        // Three keyframes to save and load in different ways.
        std::vector<Wavetable::Frame> drawn;
        for (int f = 0; f < 3; ++f)
        {
            Wavetable::Frame frame ((size_t) Wavetable::tableSize);
            for (int i = 0; i < Wavetable::tableSize; ++i)
                frame[(size_t) i] = std::sin ((float) (f + 1) * juce::MathConstants<float>::twoPi * (float) i / Wavetable::tableSize) * 0.8f;
            drawn.push_back (std::move (frame));
        }

        auto sameFrames = [] (const std::vector<Wavetable::Frame>& a, const std::vector<Wavetable::Frame>& b)
        {
            if (a.size() != b.size()) return false;
            for (size_t f = 0; f < a.size(); ++f)
                for (size_t i = 0; i < a[f].size(); ++i)
                    if (std::abs (a[f][i] - b[f][i]) > 1.0e-6f) return false;
            return true;
        };

        // .wav file
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LapizTestTable.wav");
        check (WavetableFile::save (file, drawn), "a drawing saves as a .wav file");
        const auto loaded = WavetableFile::load (file);
        check (sameFrames (loaded, drawn), "the .wav file loads back with the same 3 waves");

        // Project save and load
        juce::MemoryBlock project;
        {
            LapizAudioProcessor a;
            a.setDrawnTable (drawn, "Test drawing");
            a.getStateInformation (project);
        }
        {
            LapizAudioProcessor b;
            b.setStateInformation (project.getData(), (int) project.getSize());
            const auto choice = b.getTableChoice();
            check (choice.kind == TableChoice::Kind::drawn && choice.name == "Test drawing" && sameFrames (choice.keyframes, drawn),
                   "a drawing is saved in the project and comes back exactly");
        }

        // A file table whose file has gone missing still loads from the copy stored in the project
        {
            LapizAudioProcessor a;
            a.selectTableFile (file);
            a.getStateInformation (project);
        }
        file.deleteFile();
        {
            LapizAudioProcessor b;
            b.setStateInformation (project.getData(), (int) project.getSize());
            const auto restored = b.getTable();
            bool same = restored->getNumFrames() == 3;
            for (int f = 0; same && f < 3; ++f)
                for (int i = 0; i < Wavetable::tableSize; ++i)
                    if (std::abs (restored->getFrame (f)[i] - drawn[(size_t) f][(size_t) i]) > 1.0e-6f) { same = false; break; }
            check (b.getTableChoice().kind == TableChoice::Kind::file && same,
                   "a project using a deleted wavetable file still sounds the same");
        }

        // Switching tables while a note is playing
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            juce::AudioBuffer<float> buffer (2, blockSize);
            bool finite = true;
            for (int b = 0; b < 60; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                if (b % 10 == 5) processor.setDrawnTable (drawn, "Swap");
                if (b % 10 == 0) processor.selectFactoryTable ((b / 10) % (int) FactoryTables::list.size());
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    finite = finite && std::isfinite (buffer.getSample (0, i));
            }
            check (finite, "changing wavetables while a note plays stays finite");
        }
    }

    // Unison
    if (inThisPart())
    {
        const auto single = renderStereo ({}, 0.6f);
        const auto stack = renderStereo ({ { "unisonVoices", 7.0f }, { "unisonDetune", 0.5f }, { "unisonWidth", 1.0f } }, 0.6f);
        const auto narrow = renderStereo ({ { "unisonVoices", 7.0f }, { "unisonDetune", 0.5f }, { "unisonWidth", 0.0f } }, 0.6f);

        check (sideAmount (single) < 1.0e-6, "one copy plays the same in both speakers");
        check (sideAmount (narrow) < 1.0e-3, "unison with Width at 0 stays in the middle");
        check (sideAmount (stack) > 0.3, "unison with full Width spreads the copies left and right");
        check (allFinite (stack.first) && allFinite (stack.second) && peakOf (stack.first) < 1.0f && peakOf (stack.second) < 1.0f,
               "7 detuned copies stay finite and below full scale");

        const double singleRms = rmsBetween (single.first, 0.1, 0.6);
        const double stackRms = rmsBetween (stack.first, 0.1, 0.6);
        check (stackRms > 0.5 * singleRms && stackRms < 2.0 * singleRms, "unison keeps roughly the same loudness as one copy");

        // Detuned copies drift in and out of phase, so the level ripples: a single copy's level doesn't.
        auto ripple = [] (const std::vector<float>& s)
        {
            double lo = 1.0e9, hi = 0.0;
            const double window = 5.0 / 220.0; // exactly 5 cycles of the note, so a steady note measures the same everywhere
            for (double t = 0.3; t + window <= 0.6; t += 0.01) // after the volume envelope has settled
            {
                const double r = rmsBetween (s, t, t + window);
                lo = std::min (lo, r);
                hi = std::max (hi, r);
            }
            return hi / lo;
        };
        const auto stackMono = renderStereo ({ { "unisonVoices", 2.0f }, { "unisonDetune", 1.0f }, { "unisonWidth", 0.0f } }, 0.6f);
        std::cout << "      level ripple: one copy " << ripple (single.first) << ", two detuned copies " << ripple (stackMono.first) << std::endl;
        check (ripple (single.first) < 1.05 && ripple (stackMono.first) > 1.3, "Detune makes the copies beat against each other");
    }

    // Effects
    if (inThisPart())
    {
        const auto dry = render ({}, 0.3f, 1.0f);
        const auto echo = render ({ { "delayOn", 1.0f }, { "delayFeedback", 0.6f }, { "delayMix", 0.5f } }, 0.3f, 1.0f);
        const auto room = render ({ { "reverbOn", 1.0f }, { "reverbSize", 0.9f }, { "reverbMix", 1.0f } }, 0.3f, 1.0f);
        check (dry.tailRms < 1.0e-4 && echo.tailRms > 1.0e-3, "Echo keeps repeating after the note has ended");
        check (room.tailRms > 1.0e-3, "Space (reverb) rings on after the note has ended");

        const auto clean = render ({ { "position", 0.0f } });
        const auto gritty = render ({ { "position", 0.0f }, { "distOn", 1.0f }, { "distDrive", 1.0f }, { "distTone", 1.0f } });
        check (gritty.allFinite && gritty.brightness > 1.5 * clean.brightness, "Grit (distortion) adds harmonics to a sine wave");
        check (gritty.rms > 0.5 * clean.rms && gritty.peak < 1.0f, "Grit keeps roughly the same loudness, below full scale");

        const auto chorus = renderStereo ({ { "chorusOn", 1.0f }, { "chorusDepth", 1.0f }, { "chorusMix", 1.0f } }, 0.6f);
        check (sideAmount (chorus) > 0.05, "Chorus makes a single copy wider (left and right differ)");

        const auto everything = renderStereo ({ { "unisonVoices", 8.0f }, { "distOn", 1.0f }, { "distDrive", 1.0f }, { "chorusOn", 1.0f },
                                                { "delayOn", 1.0f }, { "delayFeedback", 0.9f }, { "delayMix", 1.0f },
                                                { "reverbOn", 1.0f }, { "reverbMix", 1.0f } }, 2.0f);
        check (allFinite (everything.first) && allFinite (everything.second) && peakOf (everything.first) < 2.0f,
               "all effects at once, turned up, stay finite and don't blow up");
    }

    // Analog
    if (inThisPart())
    {
        // With warmth at 0, LAPiZ's own filter must sound exactly like JUCE's, which it replaced.
        float worstDifference = 0.0f;
        juce::Random noise (42);
        for (int type = 0; type < 3; ++type)
        {
            Analog::WarmFilter ours;
            ours.prepare (testSampleRate);
            ours.setType (type);
            ours.setResonance (3.0f);
            ours.setCutoffFrequency (1200.0f);

            juce::dsp::StateVariableTPTFilter<float> theirs;
            theirs.prepare ({ testSampleRate, (juce::uint32) blockSize, 1u });
            theirs.setType (type == 1 ? juce::dsp::StateVariableTPTFilterType::highpass
                          : type == 2 ? juce::dsp::StateVariableTPTFilterType::bandpass
                                      : juce::dsp::StateVariableTPTFilterType::lowpass);
            theirs.setResonance (3.0f);
            theirs.setCutoffFrequency (1200.0f);

            for (int i = 0; i < 20000; ++i)
            {
                const float x = noise.nextFloat() * 2.0f - 1.0f;
                worstDifference = std::max (worstDifference, std::abs (ours.processSample (0, x) - theirs.processSample (0, x)));
            }
        }
        check (worstDifference < 1.0e-5f, "with Analog at 0 the filter is the same as before");

        // Plays the same note twice in one processor and says how different the two starts are.
        auto differenceBetweenTwoNotes = [] (float analog)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "position", 2.0f / 3.0f);
            setParam (processor, "cutoff", 3000.0f);
            setParam (processor, "release", 0.01f);
            setParam (processor, "analog", analog);

            std::vector<float> notes[2];
            juce::AudioBuffer<float> buffer (2, blockSize);
            for (auto& samples : notes)
            {
                const int blocks = (int) (0.6 * testSampleRate) / blockSize;
                for (int b = 0; b < blocks; ++b)
                {
                    juce::MidiBuffer midi;
                    if (b == 0)
                        midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                    if (b == blocks / 2)
                        midi.addEvent (juce::MidiMessage::noteOff (1, noteA3), 0);
                    buffer.clear();
                    processor.processBlock (buffer, midi);
                    for (int i = 0; i < blockSize && b < blocks / 2; ++i)
                        samples.push_back (buffer.getSample (0, i));
                }
            }

            float difference = 0.0f;
            for (size_t i = 0; i < std::min (notes[0].size(), notes[1].size()); ++i)
                difference = std::max (difference, std::abs (notes[0][i] - notes[1][i]));
            return difference;
        };
        const float sameAtZero = differenceBetweenTwoNotes (0.0f);
        const float differentAtFull = differenceBetweenTwoNotes (1.0f);
        std::cout << "same note twice:  Analog 0 difference " << sameAtZero << ", Analog 100 % difference " << differentAtFull << std::endl;
        check (sameAtZero < 1.0e-6f && differentAtFull > 0.05f, "with Analog up, every note is a little different; at 0 they are identical");

        // Drift: the pitch of a held sine wave wanders over time.
        auto pitchSpreadCents = [] (float analog)
        {
            const auto samples = renderSamples ({ { "position", 0.0f }, { "analog", analog } }, noteA3, 4.5f, 0.1f);
            auto frequencyIn = [&] (double fromSeconds)
            {
                // Counts rising zero crossings across one second, measured to a fraction of a sample.
                const size_t start = (size_t) (fromSeconds * testSampleRate), end = start + (size_t) testSampleRate;
                double first = -1.0, last = -1.0;
                int crossings = 0;
                for (size_t i = start + 1; i < end; ++i)
                    if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                    {
                        const double t = (double) (i - 1) + samples[i - 1] / (samples[i - 1] - samples[i]);
                        if (first < 0.0) first = t;
                        last = t;
                        ++crossings;
                    }
                return (crossings - 1) * testSampleRate / (last - first);
            };
            double lowest = 1.0e9, highest = 0.0;
            for (double from : { 0.3, 1.3, 2.3, 3.3 })
            {
                const double f = frequencyIn (from);
                lowest = std::min (lowest, f);
                highest = std::max (highest, f);
            }
            return 1200.0 * std::log2 (highest / lowest);
        };
        const double steadyCents = pitchSpreadCents (0.0f), driftCents = pitchSpreadCents (1.0f);
        std::cout << "pitch over 4 s:  Analog 0 moves " << steadyCents << " cents, Analog 100 % moves " << driftCents << " cents" << std::endl;
        check (steadyCents < 0.05 && driftCents > 1.0 && driftCents < 2.0 * Analog::maxDriftCents,
               "with Analog up the pitch drifts a few cents; at 0 it stays put");

        // Warm filter: strong Emphasis gets rounded off instead of whistling louder.
        const auto clean = render ({ { "cutoff", 1000.0f }, { "resonance", 1.0f } });
        const auto warm = render ({ { "cutoff", 1000.0f }, { "resonance", 1.0f }, { "analog", 1.0f } });
        std::cout << "max emphasis:  Analog 0 peak " << clean.peak << " rms " << clean.rms << ", Analog 100 % peak " << warm.peak << " rms " << warm.rms << std::endl;
        check (warm.allFinite && warm.peak < clean.peak && warm.rms > 0.5 * clean.rms,
               "the warm filter tames the peaks of maximum emphasis without losing its level");

        // How much Analog changes the level, from no emphasis to full.
        for (float resonance : { 0.0f, 0.5f, 1.0f })
        {
            const auto a0 = render ({ { "cutoff", 1000.0f }, { "resonance", resonance } });
            const auto a1 = render ({ { "cutoff", 1000.0f }, { "resonance", resonance }, { "analog", 1.0f } });
            std::cout << "      emphasis " << resonance << ": Analog 100 % changes the level by "
                      << juce::Decibels::gainToDecibels (a1.rms / a0.rms) << " dB" << std::endl;
        }

        // The lopsided saturation must not leave an offset (DC) in the output.
        const auto held = renderSamples ({ { "sustain", 1.0f }, { "analog", 1.0f } }, noteA3, 1.0f, 0.1f);
        double sum = 0.0, sumSq = 0.0;
        for (size_t i = (size_t) (0.5 * testSampleRate); i < (size_t) testSampleRate; ++i)
        {
            sum += held[i];
            sumSq += (double) held[i] * held[i];
        }
        const double count = 0.5 * testSampleRate;
        check (std::abs (sum / count) < 0.01 * std::sqrt (sumSq / count), "Analog saturation adds no offset (DC)");
    }

    // Presets
    if (inThisPart())
    {
        bool allPlay = true;
        for (int i = 0; i < (int) FactoryPresets::list().size(); ++i)
        {
            const auto level = playPresetChord (i);
            const auto& preset = FactoryPresets::list()[(size_t) i];
            const bool ok = level.finite && level.rms > 0.005 && level.peak < 1.0f && level.loadedName == preset.name;
            if (! ok)
                std::cout << "      preset " << preset.name << ": peak " << level.peak << ", rms " << level.rms << std::endl;
            allPlay = allPlay && ok;
        }
        check (allPlay, "every built-in preset loads and plays a chord that is audible and below full scale");

        juce::StringArray names;
        for (auto& preset : FactoryPresets::list())
            names.addIfNotAlreadyThere (preset.name);
        check (names.size() == (int) FactoryPresets::list().size(), "every built-in preset has its own name");

        // Every setting is a real control, and every newer control has built-in sounds that show it off.
        {
            LapizAudioProcessor processor;
            bool known = true;
            std::map<juce::String, int> uses;
            for (auto& preset : FactoryPresets::list())
                for (auto& [id, value] : preset.settings)
                {
                    known = known && processor.getState().getParameter (id) != nullptr;
                    ++uses[id];
                }
            bool shown = true;
            for (auto* id : { "osc2Level", "pitchEnvAmount", "noiseLevel", "velBright", "lfo2Amount", "phaserOn", "reverbShimmer" })
                shown = shown && uses[id] >= 5;
            check (known, "built-in presets only set controls that exist");
            check (shown, "every control on the Layers tab, the Phaser and Shimmer have built-in sounds that show them off");
        }

        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LapizTestPreset.lapiz");
        {
            LapizAudioProcessor a;
            a.loadFactoryPreset (5);
            setParam (a, "cutoff", 1234.0f);
            setParam (a, "reverbOn", 1.0f);
            check (a.savePresetFile (file), "a preset saves as a file");

            LapizAudioProcessor b;
            check (b.loadPresetFile (file), "the preset file loads back");
            const float cutoff = b.getState().getParameter ("cutoff")->convertFrom0to1 (b.getState().getParameter ("cutoff")->getValue());
            check (std::abs (cutoff - 1234.0f) < 1.0f && b.getState().getRawParameterValue ("reverbOn")->load() > 0.5f
                       && b.getPresetName() == "LapizTestPreset" && b.getTableChoice().factoryIndex == FactoryPresets::list()[5].table,
                   "the loaded preset has the same controls, wavetable and name");

            // Loading a preset resets controls it doesn't mention.
            setParam (b, "unisonVoices", 6.0f);
            b.loadFactoryPreset (0);
            check (b.getState().getRawParameterValue ("unisonVoices")->load() < 1.5f && b.getPresetName() == "Init",
                   "Init puts every control back to its default");
        }
        file.deleteFile();
    }

    // ---- Surprise me ----
    if (inThisPart())
    {
        // Plays a chord on many surprise sounds (each from its own seed, so the test is repeatable)
        // and checks every one is audible, below full scale and named like a preset.
        constexpr int count = 250;
        bool allPlay = true, namesOk = true;
        float loudestPeak = 0.0f;
        double quietestRms = 1.0;
        juce::StringArray names;
        for (int seed = 1; seed <= count; ++seed)
        {
            juce::Random random (seed);
            const auto sound = Surprise::make (random);
            for (auto& preset : FactoryPresets::list())
                namesOk = namesOk && sound.name != preset.name;
            names.addIfNotAlreadyThere (sound.name);

            const auto level = playChord ([seed] (LapizAudioProcessor& p) { juce::Random r (seed); p.loadSurprise (r); });
            const bool ok = level.finite && level.rms > 0.005 && level.peak < 1.0f && level.loadedName == sound.name;
            if (! ok)
                std::cout << "      surprise " << seed << " (" << sound.name << "): peak " << level.peak << ", rms " << level.rms << std::endl;
            allPlay = allPlay && ok;
            loudestPeak = std::max (loudestPeak, level.peak);
            quietestRms = std::min (quietestRms, level.rms);
        }
        std::cout << "      " << count << " surprises: loudest peak " << loudestPeak << ", quietest rms " << quietestRms
                  << ", " << names.size() << " different names" << std::endl;
        check (allPlay, "every surprise sound is audible and below full scale");
        check (namesOk, "a surprise sound never takes a built-in preset's name");
        check (names.size() > count / 2, "surprise sounds get lots of different names");

        LapizAudioProcessor processor;
        processor.loadSurprise();
        const auto first = processor.getPresetName();
        bool changed = false;
        for (int i = 0; i < 5 && ! changed; ++i)
        {
            processor.loadSurprise();
            changed = processor.getPresetName() != first;
        }
        check (changed && processor.getPresetFile() == juce::File(), "clicking Surprise again makes a different, unsaved sound");

        // Roll types: each kind makes that kind of sound, and plays at a good level.
        bool kindsOk = true, kindsPlay = true;
        for (int k = 1; k < (int) Surprise::kindNames.size(); ++k)
        {
            const auto kind = (Surprise::Kind) k;
            for (int seed = 1; seed <= 30; ++seed)
            {
                juce::Random random (seed * 31 + k);
                const auto sound = Surprise::make (random, kind);
                float attack = -1.0f;
                for (auto& [id, value] : sound.settings)
                    if (id == "attack")
                        attack = value;
                const bool slow = kind == Surprise::Kind::pad || kind == Surprise::Kind::texture;
                kindsOk = kindsOk && (slow ? attack >= 0.4f : attack >= 0.0f && attack <= 0.05f);

                const auto level = playChord ([seed, k, kind] (LapizAudioProcessor& p) { juce::Random r (seed * 31 + k); p.loadSurprise (r, kind); });
                const bool ok = level.finite && level.rms > 0.005 && level.peak < 1.0f;
                if (! ok)
                    std::cout << "      " << Surprise::kindNames[(size_t) k] << " roll " << seed << ": peak " << level.peak << ", rms " << level.rms << std::endl;
                kindsPlay = kindsPlay && ok;
            }
        }
        // Rolls on the Ladder play about as loud as the same roll would on Clean.
        {
            std::vector<double> differences;
            for (int seed = 1; seed <= 250 && differences.size() < 40; ++seed)
            {
                juce::Random random (seed);
                const auto sound = Surprise::make (random);
                bool onLadder = false;
                for (auto& [id, value] : sound.settings)
                    onLadder = onLadder || (id == "circuit" && value > 0.5f);
                if (! onLadder)
                    continue;
                const auto ladderLevel = playChord ([seed] (LapizAudioProcessor& p) { juce::Random r (seed); p.loadSurprise (r); });
                const auto cleanLevel = playChord ([seed] (LapizAudioProcessor& p)
                {
                    juce::Random r (seed);
                    p.loadSurprise (r);
                    setParam (p, "circuit", 0.0f);
                    setParam (p, "filterSlope", 0.0f);
                });
                differences.push_back (20.0 * std::log10 (ladderLevel.rms / cleanLevel.rms));
            }
            std::sort (differences.begin(), differences.end());
            const double median = differences[differences.size() / 2];
            std::cout << "      " << differences.size() << " Ladder rolls vs the same on Clean: " << differences.front() << " to "
                      << differences.back() << " dB, typically " << median << " dB" << std::endl;
            check (differences.size() >= 20 && std::abs (median) < 1.5, "rolls on the Ladder play about as loud as on Clean");
        }

        check (kindsOk, "a roll type makes that kind of sound (pads and textures swell in, the others start quickly)");
        check (kindsPlay, "every roll type is audible and below full scale");

        // Locks: the die keeps the locked parts exactly and rolls the rest.
        {
            auto value = [] (LapizAudioProcessor& p, const char* id) { auto* q = p.getState().getParameter (id); return q->convertFrom0to1 (q->getValue()); };
            LapizAudioProcessor processor;
            juce::Random random (404);
            processor.loadSurprise (random, Surprise::Kind::pad);
            const int table = processor.getTableChoice().factoryIndex;
            std::vector<float> kept;
            for (int lock : { 0, 2, 5 })
                for (const char* id : Surprise::lockedControls (lock))
                    kept.push_back (value (processor, id));
            const float cutoffBefore = value (processor, "cutoff");
            processor.setRollLocks (Surprise::lockWave | Surprise::lockFilter | Surprise::lockEffects);
            bool keptAll = true, rolledOthers = false;
            for (int roll = 0; roll < 8; ++roll)
            {
                processor.loadSurprise (random, Surprise::Kind::pluck);
                size_t k = 0;
                for (int lock : { 0, 2, 5 })
                    for (const char* id : Surprise::lockedControls (lock))
                        keptAll = keptAll && std::abs (value (processor, id) - kept[k++]) < 1.0e-4f;
                keptAll = keptAll && processor.getTableChoice().factoryIndex == table && processor.isOnRoll();
                rolledOthers = rolledOthers || value (processor, "attack") < 0.05f; // a pluck's envelope, not the pad's
            }
            check (keptAll && rolledOthers && std::abs (value (processor, "cutoff") - cutoffBefore) < 1.0e-3f,
                   "locked parts (here the wave, filter and effects) stay exactly as they were, and the rest is rolled");

            // A drawn wavetable stays when the Wave is locked.
            std::vector<Wavetable::Frame> frames (2, Wavetable::Frame ((size_t) Wavetable::tableSize, 0.0f));
            for (int i = 0; i < Wavetable::tableSize; ++i)
            {
                frames[0][(size_t) i] = std::sin (juce::MathConstants<float>::twoPi * (float) i / (float) Wavetable::tableSize);
                frames[1][(size_t) i] = i < Wavetable::tableSize / 2 ? 0.8f : -0.8f;
            }
            processor.setDrawnTable (frames, "Locked drawing");
            processor.setRollLocks (Surprise::lockWave);
            processor.loadSurprise (random);
            const bool drawingKept = processor.getTableChoice().kind == TableChoice::Kind::drawn
                                  && processor.getTableChoice().name == "Locked drawing";
            processor.setRollLocks (0);
            processor.loadSurprise (random);
            check (drawingKept && processor.getTableChoice().name != "Locked drawing",
                   "a drawn wavetable stays with the Wave locked, and is rolled again once it's unlocked");

            // Locked parts from one kind on a roll of another still play at a good level.
            bool lockedPlay = true;
            float loudest = 0.0f;
            double quietest = 1.0;
            for (int seed = 1; seed <= 120; ++seed)
            {
                const int locks = 1 + (seed * 37) % ((1 << Surprise::numLocks) - 1);
                const auto level = playChord ([seed, locks] (LapizAudioProcessor& p)
                {
                    juce::Random r (seed * 7919);
                    p.loadSurprise (r, (Surprise::Kind) (1 + seed % 8));
                    p.setRollLocks (locks);
                    p.loadSurprise (r, (Surprise::Kind) (1 + (seed * 5 + 3) % 8));
                });
                const bool ok = level.finite && level.rms > 0.005 && level.peak < 1.0f;
                if (! ok)
                    std::cout << "      locked roll " << seed << " (locks " << locks << "): peak " << level.peak << ", rms " << level.rms << std::endl;
                lockedPlay = lockedPlay && ok;
                loudest = std::max (loudest, level.peak);
                quietest = std::min (quietest, level.rms);
            }
            std::cout << "      120 rolls with locks: loudest peak " << loudest << ", quietest rms " << quietest << std::endl;
            check (lockedPlay, "rolls with locks are audible and below full scale, whatever they keep");
        }
    }

    // ---- Roll history: back and forward through your rolls ----
    if (inThisPart())
    {
        LapizAudioProcessor processor;
        check (! processor.canGoBackToRoll() && ! processor.canGoForwardToRoll(), "before the first roll, there's nothing to go back to");
        juce::StringArray names;
        for (int i = 0; i < 3; ++i)
        {
            juce::Random random (100 + i);
            processor.loadSurprise (random);
            names.add (processor.getPresetName());
        }
        check (processor.isOnRoll() && processor.getRollNumber() == 3 && processor.getRollCount() == 3
                   && processor.canGoBackToRoll() && ! processor.canGoForwardToRoll(),
               "after three rolls you're on the third, and can only go back");

        auto* cutoff = processor.getState().getParameter ("cutoff");
        processor.backToRoll();
        const bool backWorks = processor.getPresetName() == names[1] && processor.isOnRoll();
        cutoff->setValueNotifyingHost (0.123f); // a change to roll 2
        processor.backToRoll();
        const bool backAgain = processor.getPresetName() == names[0] && ! processor.canGoBackToRoll();
        processor.forwardToRoll();
        const bool changeKept = processor.getPresetName() == names[1] && std::abs (cutoff->getValue() - 0.123f) < 0.001f;
        check (backWorks && backAgain, "Back steps through earlier rolls");
        check (changeKept, "going forward again keeps the changes you made to a roll");

        processor.loadFactoryPreset (3);
        const bool offRoll = ! processor.isOnRoll() && processor.canGoBackToRoll() && ! processor.canGoForwardToRoll();
        processor.backToRoll();
        check (offRoll && processor.getPresetName() == names[1] && std::abs (cutoff->getValue() - 0.123f) < 0.001f,
               "after loading a preset, Back returns to the roll you were on");

        juce::Random random (200);
        processor.loadSurprise (random);
        check (processor.getRollNumber() == 4 && processor.getRollCount() == 4, "a new roll goes on the end, so no roll is lost");

        // Keeping a roll: one click saves it into your presets and stars it.
        const auto previousFavorites = Settings::loadFavorites();
        const auto name = processor.getPresetName();
        const bool kept = Favorites::toggle (processor);
        const auto file = processor.getPresetFile();
        check (kept && file.existsAsFile() && file.getFileNameWithoutExtension().startsWith (name)
                   && Settings::loadFavorites().contains ("file:" + file.getFullPathName()) && Favorites::isStarred (processor),
               "starring a roll saves it into your presets and makes it a favorite");
        check (! processor.isOnRoll() && processor.canGoBackToRoll(), "a kept roll is a preset now, and Back still reaches your rolls");
        Settings::saveFavorites (previousFavorites);
        file.deleteFile();
    }

    // ---- Rolled waves: wavetables the die grows for a sound ----
    if (inThisPart())
    {
        auto frameRms = [] (const Wavetable::Frame& f) { double s = 0; for (auto v : f) s += (double) v * v; return std::sqrt (s / (double) f.size()); };
        auto difference = [] (const Wavetable::Frame& a, const Wavetable::Frame& b)
        {
            double s = 0; for (size_t i = 0; i < a.size(); ++i) s += (double) (a[i] - b[i]) * (a[i] - b[i]);
            return std::sqrt (s / (double) a.size());
        };
        bool wellMade = true;
        int sameAsNeighbor = 0;
        for (juce::uint32 seed = 1; seed <= 60; ++seed)
        {
            const auto frames = TableRecipes::grow (seed * 2654435761u);
            wellMade = wellMade && frames.size() == 4;
            for (auto& f : frames)
            {
                float peak = 0.0f;
                for (auto v : f) { wellMade = wellMade && std::isfinite (v); peak = std::max (peak, std::abs (v)); }
                const double rms = frameRms (f);
                wellMade = wellMade && peak <= 1.0001f && rms > 0.2 && rms < 0.6;
            }
            const auto next = TableRecipes::grow ((seed + 1) * 2654435761u);
            if (difference (frames.back(), next.back()) < 0.05)
                ++sameAsNeighbor;
        }
        check (wellMade, "every rolled wave is finite, below full scale and about as loud as a saw");
        check (sameAsNeighbor == 0, "different numbers grow different rolled waves");
        check (difference (TableRecipes::grow (42)[2], TableRecipes::grow (42)[2]) == 0.0, "the same number always grows the same rolled wave");

        int grown = 0;
        for (int seed = 1; seed <= 250; ++seed)
        {
            juce::Random random (seed);
            grown += Surprise::make (random).growSeed != 0 ? 1 : 0;
        }
        std::cout << "      " << grown << " of 250 rolls grow a wave of their own" << std::endl;
        check (grown > 50 && grown < 125, "about a third of rolls grow a wavetable of their own");

        // A roll with a rolled wave saves small and comes back the same, and isn't taken for one of your drawings.
        LapizAudioProcessor processor;
        int seed = 1;
        for (;; ++seed)
        {
            juce::Random probe (seed);
            if (Surprise::make (probe).growSeed != 0)
                break;
        }
        juce::Random random (seed);
        processor.loadSurprise (random);
        const auto choice = processor.getTableChoice();
        juce::MemoryBlock state;
        processor.getStateInformation (state);
        LapizAudioProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        const auto back = reopened.getTableChoice();
        check (choice.kind == TableChoice::Kind::drawn && choice.made && choice.recipe.startsWith ("grow:")
                   && choice.name.startsWith ("Rolled wave") && processor.getLastDrawing().keyframes.empty(),
               "a roll can play a rolled wave, which isn't mistaken for one of your drawings");
        check (back.recipe == choice.recipe && back.keyframes.size() == choice.keyframes.size()
                   && difference (back.keyframes[1], choice.keyframes[1]) == 0.0 && state.getSize() < 8000,
               "a rolled wave saves as its recipe (" + juce::String ((int) state.getSize()) + " bytes) and comes back the same");
    }

    // ---- Rolls stay away from your last ones ----
    if (inThisPart())
    {
        // The same 80 rolls' wavetables and characters, with LAPiZ's memory of your last rolls and without it.
        auto signature = [] (LapizAudioProcessor& p)
        {
            auto v = [&p] (const char* id) { return juce::String (juce::roundToInt (p.getState().getRawParameterValue (id)->load() * 4.0f)); };
            return p.getTableChoice().name + "/" + v ("filterType") + v ("lfoTarget") + v ("lfoAmount") + v ("unisonVoices") + v ("mono")
                 + v ("chorusOn") + v ("delayOn") + v ("reverbOn") + v ("distOn") + v ("tapeOn") + v ("circuit");
        };
        LapizAudioProcessor remembering;
        juce::Random random (2024);
        juce::StringArray signatures;
        int sameTableTwice = 0;
        juce::String lastTable;
        for (int i = 0; i < 80; ++i)
        {
            remembering.loadSurprise (random);
            signatures.addIfNotAlreadyThere (signature (remembering));
            sameTableTwice += remembering.getTableChoice().name == lastTable ? 1 : 0;
            lastTable = remembering.getTableChoice().name;
        }
        int forgetfulSameTable = 0;
        lastTable = {};
        for (int i = 0; i < 80; ++i)
        {
            LapizAudioProcessor forgetful; // a new one each time: no memory
            juce::Random r (5000 + i);
            forgetful.loadSurprise (r);
            forgetfulSameTable += forgetful.getTableChoice().name == lastTable ? 1 : 0;
            lastTable = forgetful.getTableChoice().name;
        }
        std::cout << "      80 rolls: " << signatures.size() << " different characters; the same wavetable twice in a row "
                  << sameTableTwice << " times (" << forgetfulSameTable << " without the memory)" << std::endl;
        check (signatures.size() >= 76, "80 rolls in a row are (almost) all different in character");
        check (sameTableTwice <= 2 && sameTableTwice < forgetfulSameTable, "rolls rarely play the same wavetable twice in a row");
    }

    // ---- The smart die: rolls lean toward your stars ----
    auto presetIndex = [] (const juce::String& name)
    {
        for (int i = 0; i < (int) FactoryPresets::list().size(); ++i)
            if (name == FactoryPresets::list()[(size_t) i].name)
                return i;
        return -1;
    };
    auto starsNamed = [&presetIndex] (const LapizAudioProcessor& p, const juce::StringArray& names)
    {
        std::vector<Taste::Star> stars;
        for (auto& name : names)
            stars.push_back (p.starOf (p.snapshotOfFactoryPreset (presetIndex (name))));
        return stars;
    };
    const auto everything = LapizAudioProcessor().tasteWeights();
    struct SmartRun { double toStars = 0.0, spread = 0.0, toOwn = 0.0; int leaning = 0, characters = 0, sameTwice = 0; std::set<juce::String> starsUsed; };
    constexpr int smartCount = 120;
    auto smartRun = [&] (const juce::StringArray& names, bool smart, Taste::Lean lean, Surprise::Kind kind)
    {
        LapizAudioProcessor p;
        const auto stars = starsNamed (p, names);
        p.setTaste (smart ? stars : std::vector<Taste::Star>(), lean);
        juce::Random random (77);
        SmartRun r;
        std::vector<std::vector<float>> prints;
        juce::StringArray characters;
        juce::String last;
        for (int i = 0; i < smartCount; ++i)
        {
            p.loadSurprise (random, kind);
            const auto print = p.starOf (p.snapshot()).print;
            float toStar = 1.0e9f, toRecent = 1.0e9f;
            for (auto& star : stars)
                toStar = std::min (toStar, Taste::distance (print, star.print, everything));
            for (int k = juce::jmax (0, i - 12); k < i; ++k)
                toRecent = std::min (toRecent, Taste::distance (print, prints[(size_t) k], everything));
            r.toStars += toStar / smartCount;
            if (i > 0)
                r.spread += toRecent / (smartCount - 1);
            prints.push_back (print);
            auto character = p.snapshot().recipe + " "; // a rolled wave is its own, however alike the rest
            for (float f : print)
                character << juce::roundToInt (f * 6.0f) << " ";
            characters.addIfNotAlreadyThere (character);
            const auto leaning = p.getRollLeaning();
            if (leaning.isNotEmpty())
            {
                ++r.leaning;
                for (auto& star : stars)
                    if (star.name == leaning)
                        r.toOwn += Taste::distance (print, star.print, everything);
                r.sameTwice += leaning == last ? 1 : 0;
                r.starsUsed.insert (leaning);
            }
            last = leaning;
        }
        r.toOwn /= juce::jmax (1, r.leaning);
        r.characters = characters.size();
        return r;
    };
    auto saySmart = [&] (const char* what, const SmartRun& r)
    {
        std::cout << "      " << what << ": " << r.toStars << " from the nearest star, " << r.spread << " from the last 12 rolls, "
                  << r.leaning << " of " << smartCount << " lean on " << r.starsUsed.size() << " stars, " << r.characters << " characters; "
                  << r.toOwn << " from its own star" << std::endl;
    };
    using Surprise::Kind;
    using Taste::Lean;
    if (inThisPart())
    {
        const juce::StringArray taste { "Warm Pad", "Glass Cathedral", "Ladder Strings", "Fairy Bells", "Acid Squelch" };
        const auto off = smartRun (taste, false, Lean::balanced, Kind::anything);
        const auto adventurous = smartRun (taste, true, Lean::adventurous, Kind::anything);
        const auto balanced = smartRun (taste, true, Lean::balanced, Kind::anything);
        const auto close = smartRun (taste, true, Lean::close, Kind::anything);
        saySmart ("off", off); saySmart ("adventurous", adventurous); saySmart ("balanced", balanced); saySmart ("close", close);
        check (off.leaning == 0, "with the smart die off, or nothing starred, no roll leans toward anything");
        check (adventurous.toStars < off.toStars && balanced.toStars < adventurous.toStars && close.toStars < balanced.toStars
                   && close.toStars < off.toStars * 0.75,
               "smart rolls are more like the sounds you starred, and Close to my stars the most");
        check (adventurous.leaning < balanced.leaning && balanced.leaning < close.leaning && close.leaning < smartCount,
               "some rolls still ignore your stars, more of them when Adventurous");
        check (close.starsUsed.size() == 5 && balanced.starsUsed.size() == 5 && close.sameTwice == 0,
               "rolls lean toward every star, never the same one twice in a row");
        check (balanced.characters >= smartCount - 2 && close.characters >= smartCount - 2, "smart rolls are (almost) all different sounds");
        check (close.spread > off.spread * 0.6, "smart rolls keep their distance from your last ones");
    }
    if (inThisPart())
    {
        const auto oneStar = smartRun ({ "Warm Pad" }, true, Lean::balanced, Kind::anything);
        saySmart ("one star", oneStar);
        check (oneStar.leaning > smartCount / 5 && oneStar.leaning < smartCount / 2, "with one star the die only leans a little");

        const juce::StringArray pads { "Warm Pad", "Glass Cathedral", "Ladder Strings" };
        const auto bassesFromPads = smartRun (pads, true, Lean::close, Kind::bass), padsFromPads = smartRun (pads, true, Lean::close, Kind::pad);
        saySmart ("basses, with only pads starred", bassesFromPads); saySmart ("pads, with only pads starred", padsFromPads);
        check (bassesFromPads.leaning <= smartCount / 20 && padsFromPads.leaning > smartCount / 2, "starred pads shape the pads you roll, not the basses");
    }
    if (inThisPart())
    {
        // Off, it's exactly the die it was: the same seeds make the same sounds.
        LapizAudioProcessor plain, off;
        off.setTaste ({}, Taste::Lean::close);
        juce::Random a (5), b (5);
        bool same = true;
        for (int i = 0; i < 6; ++i)
        {
            plain.loadSurprise (a);
            off.loadSurprise (b);
            same = same && plain.getPresetName() == off.getPresetName() && plain.snapshot().values == off.snapshot().values;
        }
        check (same, "with the smart die off, the same seeds make the same rolls");

        // Locked parts are kept, and only the rest is compared with your stars.
        LapizAudioProcessor locked;
        locked.setTaste (starsNamed (locked, { "Warm Pad", "Moonlit Haze", "Rust Choir" }), Taste::Lean::close);
        locked.loadFactoryPreset (presetIndex ("Glass Pad"));
        const auto before = locked.snapshot();
        locked.setRollLocks (Surprise::lockWave | Surprise::lockEnvelope);
        bool kept = true;
        for (int i = 0; i < 6; ++i)
        {
            locked.loadSurprise (a);
            for (int lock : { 0, 1 })
                for (const char* id : Surprise::lockedControls (lock))
                    kept = kept && std::abs (locked.snapshot().get (id) - before.get (id)) < 1.0e-4f;
            kept = kept && locked.snapshot().recipe == before.recipe;
        }
        check (kept, "smart rolls keep the parts you locked");
        locked.setRollLocks ((1 << Surprise::numLocks) - 1);
        locked.loadSurprise (a);
        check (locked.isOnRoll(), "with everything locked, a smart roll still works");

        // Smart rolls play at a sensible level, like any roll.
        bool levelsOk = true;
        for (int seed = 0; seed < 24; ++seed)
        {
            const auto level = playChord ([&] (LapizAudioProcessor& p)
            {
                p.setTaste (starsNamed (p, { "Warm Pad", "Acid Squelch", "Laser Harp", "Fairy Bells", "Vintage Lead", "Deep Space" }), Taste::Lean::close);
                juce::Random r (seed);
                p.loadSurprise (r);
            });
            levelsOk = levelsOk && level.finite && level.peak < 1.0f && level.rms > 0.004;
        }
        check (levelsOk, "smart rolls are audible and below full scale");
    }

    // ---- The smart die: your stars, its switch and its settings ----
    if (inThisPart())
    {
        const auto previousFavorites = Settings::loadFavorites();
        const bool previousSmart = Settings::loadSmartDie();
        const int previousLean = Settings::loadSmartLean(), previousKind = Settings::loadRollKind();
        Settings::saveRollKind (0);
        Settings::saveFavorites ({});
        Settings::saveSmartDie (true);
        Settings::saveSmartLean ((int) Taste::Lean::close);
        check (Settings::loadSmartDie() && Settings::loadSmartLean() == 0, "the smart die's settings are remembered");

        LapizAudioProcessor processor;
        Favorites::roll (processor);
        check (Favorites::taste (processor).empty() && processor.isOnRoll() && processor.getRollLeaning().isEmpty(),
               "with nothing starred, the smart die is an ordinary die");

        // A starred roll and a starred built-in sound both count, and a roll says which one it leans toward.
        const auto roll = processor.starOf (processor.snapshot());
        const bool starred = Favorites::toggle (processor);
        const auto file = processor.getPresetFile();
        auto favorites = Settings::loadFavorites();
        favorites.add ("factory:Warm Pad");
        favorites.add ("file:" + file.getSiblingFile ("Not there.lapiz").getFullPathName());
        Settings::saveFavorites (favorites);
        const auto stars = Favorites::taste (processor);
        double worst = 0.0;
        if (stars.size() == 2)
            for (size_t i = 0; i + 1 < roll.print.size(); ++i)
                worst = std::max (worst, (double) std::abs (roll.print[i] - stars[0].print[i]));
        check (starred && stars.size() == 2 && stars[1].name == "Warm Pad" && worst < 0.01,
               "the die learns from starred rolls and built-in sounds, and skips a preset that's gone");

        RollBar bar (processor);
        bar.setSize (RollBar::rowWidth, 38);
        auto leaningRolls = [&]
        {
            int leaning = 0;
            for (int i = 0; i < 30; ++i)
            {
                clickButton (bar.getRollButton());
                const auto toward = processor.getRollLeaning();
                leaning += toward == "Warm Pad" || toward == file.getFileNameWithoutExtension() ? 1 : 0;
            }
            return leaning;
        };
        const int on = leaningRolls();
        clickButton (bar.getSmartButton());
        const bool savedOff = ! Settings::loadSmartDie();
        const int whenOff = leaningRolls();
        clickButton (bar.getSmartButton());
        check (on >= 10 && savedOff && whenOff == 0 && Settings::loadSmartDie(), "the Smart switch turns the smart die off and on again");

        // Unstarring everything makes it forget.
        Settings::saveFavorites ({});
        check (leaningRolls() == 0, "take the stars off and the die forgets those sounds");

        Settings::saveSmartLean (99);
        check (Settings::loadSmartLean() == 2, "a saved closeness is kept in range");
        file.deleteFile();
        Settings::saveFavorites (previousFavorites);
        Settings::saveSmartDie (previousSmart);
        Settings::saveSmartLean (previousLean);
        Settings::saveRollKind (previousKind);
    }

    // ---- Mixing two sounds ----
    if (inThisPart())
    {
        LapizAudioProcessor processor;
        const auto defaults = processor.defaults();
        int padIndex = -1, bassIndex = -1, pluckIndex = -1;
        for (int i = 0; i < (int) FactoryPresets::list().size(); ++i)
        {
            const juce::String category (FactoryPresets::list()[(size_t) i].category);
            if (category == "Pad" && padIndex < 0) padIndex = i;
            if (category == "Bass" && bassIndex < 0) bassIndex = i;
            if (category == "Pluck" && pluckIndex < 0) pluckIndex = i;
        }

        // Every control in the mix is one of the two sounds' (a choice) or between them (a knob).
        bool between = true, namesOk = true, someMorph = false, someWhole = false;
        const auto pad = processor.snapshotOfFactoryPreset (padIndex), bass = processor.snapshotOfFactoryPreset (bassIndex);
        for (int s = 0; s < 40; ++s)
        {
            juce::Random random (s);
            const auto mix = Mix::blend (random, pad, bass, defaults);
            for (auto& [id, value] : mix.values)
            {
                const float a = pad.get (id), b = bass.get (id);
                if (id == "position" || id == "volume")
                    continue;
                if (Mix::choices().count (id) != 0)
                    between = between && (value == a || value == b);
                else
                    between = between && value >= std::min (a, b) - 1.0e-5f && value <= std::max (a, b) + 1.0e-5f;
            }
            between = between && mix.get ("volume") <= std::max (pad.get ("volume"), bass.get ("volume")) + 1.0e-5f;
            namesOk = namesOk && mix.name != pad.name && mix.name != bass.name && ! Surprise::isTaken (mix.name) && mix.name.isNotEmpty();
            someMorph = someMorph || mix.recipe.startsWith ("morph:");
            someWhole = someWhole || mix.recipe == pad.recipe || mix.recipe == bass.recipe;
        }
        check (between, "a mix takes every switch and choice from one sound, and every knob from between the two");
        check (namesOk, "a mix gets a name of its own (never a built-in preset's, or either sound's)");
        check (someMorph && someWhole, "a mix plays a wave blended from both sounds' waves, or sometimes one sound's wavetable");

        // In the plugin: a mix is a new sound among your rolls, Mix again makes another, and both play well.
        processor.loadFactoryPreset (padIndex);
        juce::Random random (77);
        processor.mixWith (random, processor.snapshotOfFactoryPreset (pluckIndex));
        const auto first = processor.getPresetName();
        const bool onRoll = processor.isOnRoll() && processor.canMixAgain() && Favorites::canStar (processor);
        processor.mixAgain (random);
        check (onRoll && processor.getPresetName() != first && processor.getRollCount() == 2 && processor.canGoBackToRoll(),
               "a mix joins your rolls (so you can star it or go back), and Mix again makes another mix of the same two");
        juce::MemoryBlock state;
        processor.getStateInformation (state);
        LapizAudioProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        check (reopened.getTableChoice().name == processor.getTableChoice().name
                   && reopened.getTableChoice().keyframes.size() == processor.getTableChoice().keyframes.size(),
               "a mix's wavetable saves and comes back");

        // Mixes of all kinds of sounds play at a good level.
        bool allPlay = true;
        float loudest = 0.0f;
        double quietest = 1.0;
        const int presetCount = (int) FactoryPresets::list().size();
        for (int s = 0; s < 120; ++s)
        {
            const int a = 1 + (s * 37) % (presetCount - 1), b = 1 + (s * 101 + 13) % (presetCount - 1);
            const auto level = playChord ([a, b, s] (LapizAudioProcessor& p)
            {
                juce::Random r (s);
                p.loadFactoryPreset (a);
                if (s % 4 == 3)
                    p.varySound (r);
                else
                    p.mixWith (r, p.snapshotOfFactoryPreset (b));
            });
            const bool ok = level.finite && level.rms > 0.005 && level.peak < 1.0f;
            if (! ok)
                std::cout << "      mix " << s << " (" << FactoryPresets::list()[(size_t) a].name << " + "
                          << FactoryPresets::list()[(size_t) b].name << "): peak " << level.peak << ", rms " << level.rms << std::endl;
            allPlay = allPlay && ok;
            loudest = std::max (loudest, level.peak);
            quietest = std::min (quietest, level.rms);
        }
        std::cout << "      120 mixes and variations: loudest peak " << loudest << ", quietest rms " << quietest << std::endl;
        check (allPlay, "every mix and variation is audible and below full scale");

        // Vary: small changes, the same switches and wavetable, a new name.
        processor.loadFactoryPreset (padIndex);
        const auto before = processor.snapshot();
        processor.varySound (random);
        const auto after = processor.snapshot();
        bool small = true, changed = false;
        for (auto& [id, value] : after.values)
        {
            const float was = before.get (id);
            if (Mix::choices().count (id) != 0)
                small = small && value == was;
            else
                small = small && std::abs (value - was) <= 0.125f;
            changed = changed || std::abs (value - was) > 1.0e-3f;
        }
        check (small && changed && after.recipe == before.recipe && after.name != before.name && processor.isOnRoll(),
               "Vary changes the sound a little (its knobs, never its switches or wavetable) as a new sound");
    }

    // ---- Share codes ----
    if (inThisPart())
    {
        LapizAudioProcessor processor;
        const auto defaults = processor.defaults();
        bool listed = true, choicesListed = true;
        for (auto* param : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            {
                const auto id = ranged->getParameterID();
                listed = listed && ShareCode::order().contains (id);
                const bool isChoice = dynamic_cast<juce::AudioParameterChoice*> (param) != nullptr
                                   || dynamic_cast<juce::AudioParameterBool*> (param) != nullptr;
                const bool steps = dynamic_cast<juce::AudioParameterInt*> (param) != nullptr; // whole numbers, like Wave 2's Pitch
                const bool listedAsChoice = Mix::choices().count (id) != 0;
                choicesListed = choicesListed && (isChoice ? listedAsChoice : (! listedAsChoice || steps));
            }
        check (listed && ShareCode::order().size() == (int) defaults.size(), "share codes number every control (add new ones to the end of the list)");
        check (choicesListed, "mixing knows which controls are choices or switches");

        // Each kind of sound comes back exactly from its code, in another LAPiZ.
        auto sameSound = [] (const Snapshot& a, const Snapshot& b, float frameTolerance)
        {
            bool same = a.name == b.name && a.recipe == b.recipe && a.frames.size() == b.frames.size();
            for (auto& [id, value] : a.values)
                same = same && std::abs (value - b.get (id, -1.0f)) < 2.0e-5f;
            for (size_t f = 0; same && f < a.frames.size(); ++f)
            {
                double err = 0.0;
                for (size_t i = 0; i < a.frames[f].size(); ++i)
                    err += (double) (a.frames[f][i] - b.frames[f][i]) * (a.frames[f][i] - b.frames[f][i]);
                same = std::sqrt (err / (double) a.frames[f].size()) < frameTolerance;
            }
            return same;
        };
        bool allBack = true;
        juce::String lengths;
        auto roundTrip = [&] (const juce::String& what, float frameTolerance)
        {
            const auto code = processor.getShareCode();
            LapizAudioProcessor other;
            const bool loaded = other.loadShareCode (code);
            const bool same = loaded && sameSound (processor.snapshot(), other.snapshot(), frameTolerance)
                           && other.getTableChoice().name == processor.getTableChoice().name && other.isOnRoll();
            if (! same)
                std::cout << "      " << what << " didn't come back from its code" << std::endl;
            allBack = allBack && same;
            lengths << what << " " << code.length() << ", ";
            return code;
        };
        processor.loadFactoryPreset (5);
        roundTrip ("built-in", 0.0f);
        juce::Random random (3);
        for (int i = 0; i < 6; ++i)
            processor.loadSurprise (random);
        const auto rollCode = roundTrip ("roll", 0.0f);
        processor.mixWith (random, processor.snapshotOfFactoryPreset (40));
        roundTrip ("mix", 0.0f);

        // A drawing: a smooth one comes back almost exactly; a square (with harmonics past the 128 a code keeps) closely.
        std::vector<Wavetable::Frame> frames (2, Wavetable::Frame ((size_t) Wavetable::tableSize));
        for (int i = 0; i < Wavetable::tableSize; ++i)
        {
            const float p = juce::MathConstants<float>::twoPi * (float) i / (float) Wavetable::tableSize;
            frames[0][(size_t) i] = 0.7f * std::sin (p) + 0.2f * std::sin (3.0f * p + 0.4f) + 0.1f * std::cos (17.0f * p);
            frames[1][(size_t) i] = i < Wavetable::tableSize / 2 ? 0.8f : -0.8f;
        }
        frames[1] = frames[0];
        processor.setDrawnTable (frames, "Shared drawing");
        roundTrip ("drawing", 1.0e-3f);
        frames[1].assign ((size_t) Wavetable::tableSize, 0.0f);
        for (int i = 0; i < Wavetable::tableSize; ++i)
            frames[1][(size_t) i] = i < Wavetable::tableSize / 2 ? 0.8f : -0.8f;
        processor.setDrawnTable (frames, "Square drawing");
        roundTrip ("square drawing", 0.05f);
        std::cout << "      code lengths: " << lengths << std::endl;
        check (allBack, "a share code brings back the exact sound (built-in, roll, mix or drawing) in another LAPiZ");
        check (rollCode.length() < 260, "a roll's share code is short (" + juce::String (rollCode.length()) + " characters)");

        // Codes in a message still read; damaged or cut-short ones are refused and change nothing.
        LapizAudioProcessor other;
        check (other.loadShareCode ("Try this one: " + rollCode + " (it's great)"), "a code reads with other words around it");
        const auto nameBefore = other.getPresetName();
        juce::String flipped = rollCode;
        const int at = flipped.length() - 12;
        flipped = flipped.substring (0, at) + (flipped[at] == 'A' ? "B" : "A") + flipped.substring (at + 1);
        bool refused = ! other.loadShareCode ("hello") && ! other.loadShareCode (ShareCode::prefix)
                    && ! other.loadShareCode (juce::String (ShareCode::prefix) + "not-a-real-code")
                    && ! other.loadShareCode (rollCode.dropLastCharacters (10)) && ! other.loadShareCode (flipped);
        check (refused && other.getPresetName() == nameBefore, "damaged, cut-short and made-up codes are refused and change nothing");
    }

    // ---- Favorites and window size (saved settings) ----
    if (inThisPart())
    {
        const auto savedFavorites = Settings::loadFavorites();
        const auto savedScale = Settings::loadWindowScale();

        Settings::saveFavorites ({ "factory:Warm Pad", "file:C:\\Presets\\Mine.lapiz" });
        const auto loaded = Settings::loadFavorites();
        check (loaded.size() == 2 && loaded[0] == "factory:Warm Pad" && loaded[1] == "file:C:\\Presets\\Mine.lapiz",
               "favorites are saved and read back in order");
        Settings::saveFavorites ({});
        check (Settings::loadFavorites().isEmpty(), "with no favorites, the list is empty");

        Settings::saveWindowScale (1.5f);
        check (std::abs (Settings::loadWindowScale() - 1.5f) < 1.0e-4f, "the window size is remembered");
        Settings::saveWindowScale (9.0f);
        check (std::abs (Settings::loadWindowScale() - 2.0f) < 1.0e-4f, "a saved window size is kept between 75 % and 200 %");

        {
            Settings::saveWindowScale (1.0f);
            LapizAudioProcessor processor;
            LapizAudioProcessorEditor editor (processor);
            check (editor.getWidth() == 1000 && editor.getHeight() == 684, "the window opens at 1000 x 684 at 100 %");
            editor.setScale (1.5f);
            check (editor.getWidth() == 1500 && editor.getHeight() == 1026, "at 150 % the window is 1500 x 1026");
            editor.setScale (5.0f);
            check (editor.getWidth() == 2000 && editor.getHeight() == 1368, "the window is never bigger than 200 %");
            editor.setScale (0.1f);
            check (editor.getWidth() == 750 && editor.getHeight() == 513, "the window is never smaller than 75 %");
        }

        Settings::saveFavorites (savedFavorites);
        Settings::saveWindowScale (savedScale);
    }

    // ---- On-screen piano ----
    if (inThisPart())
    {
        LapizAudioProcessor processor;
        processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
        processor.prepareToPlay (testSampleRate, blockSize);

        auto play = [&processor] (int blocks)
        {
            double sumSq = 0.0;
            juce::AudioBuffer<float> buffer (2, blockSize);
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi; // nothing from the host
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    sumSq += buffer.getSample (0, i) * buffer.getSample (0, i);
            }
            return std::sqrt (sumSq / (blocks * blockSize));
        };

        const double silent = play (20);
        processor.getKeyboardState().noteOn (1, noteA3, 0.8f);
        const double playing = play (20);
        check (silent < 1.0e-6 && playing > 0.01, "a key pressed on the on-screen piano plays a note");

        processor.getKeyboardState().noteOff (1, noteA3, 0.0f);
        play (200); // let the release finish
        check (play (20) < 1.0e-4, "letting go of the key on the on-screen piano ends the note");

        juce::MidiBuffer fromHost;
        fromHost.addEvent (juce::MidiMessage::noteOn (1, 72, 0.8f), 0);
        juce::AudioBuffer<float> buffer (2, blockSize);
        processor.processBlock (buffer, fromHost);
        check (processor.getKeyboardState().isNoteOn (1, 72), "a note from the host lights up on the on-screen piano");
    }

    // ---- Pitch wheel and mod wheel ----
    if (inThisPart())
    {
        const auto noMidi = [] (int, juce::MidiBuffer&) {};
        auto at = [] (int block, int when) { return block == when; };
        const double baseHz = 220.0;
        auto cents = [] (double hz, double reference) { return 1200.0 * std::log2 (hz / reference); };

        // Pitch wheel, all the way up: 2 semitones with the default range.
        const auto bentUp = renderWheels ({}, noteA3, 1.2f, 2, Wheels::vibrato,
                                          [&] (int b, juce::MidiBuffer& m) { if (at (b, 20)) m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); });
        const double before = frequencyBetween (bentUp, 0.03, 0.2), after = frequencyBetween (bentUp, 0.8, 1.15);
        std::cout << "pitch wheel up (2 semitones): " << before << " Hz -> " << after << " Hz" << std::endl;
        check (std::abs (cents (before, baseHz)) < 2.0, "before the wheel moves, the note plays at its own pitch");
        check (std::abs (cents (after, baseHz) - 200.0) < 3.0, "the pitch wheel all the way up bends the note up 2 semitones");

        // A host clearing its controls (FL Studio can, after a MIDI file is dropped in) leaves the note in tune.
        const auto cleared = renderWheels ({}, noteA3, 1.2f, 2, Wheels::vibrato, [&] (int b, juce::MidiBuffer& m)
        {
            if (at (b, 20))
                for (int channel = 1; channel <= 16; ++channel)
                    m.addEvent (juce::MidiMessage::pitchWheel (channel, 0), 0);
        });
        const auto resetFirst = renderWheels ({}, noteA3, 1.2f, 2, Wheels::vibrato, [&] (int b, juce::MidiBuffer& m)
        {
            if (at (b, 20))
            {
                m.addEvent (juce::MidiMessage::controllerEvent (1, 121, 0), 0);
                m.addEvent (juce::MidiMessage::pitchWheel (1, 0), 0);
            }
        });
        check (std::abs (cents (frequencyBetween (cleared, 0.8, 1.15), baseHz)) < 2.0
                   && std::abs (cents (frequencyBetween (resetFirst, 0.8, 1.15), baseHz)) < 2.0,
               "a host clearing every control doesn't leave notes 2 semitones flat");

        const auto bentDown = renderWheels ({}, noteA3, 1.2f, 2, Wheels::vibrato,
                                            [&] (int b, juce::MidiBuffer& m) { if (at (b, 20)) m.addEvent (juce::MidiMessage::pitchWheel (1, 0), 0); });
        check (std::abs (cents (frequencyBetween (bentDown, 0.8, 1.15), baseHz) + 200.0) < 3.0, "the pitch wheel all the way down bends the note down 2 semitones");

        const auto octave = renderWheels ({}, noteA3, 1.2f, 12, Wheels::vibrato,
                                          [&] (int b, juce::MidiBuffer& m) { if (at (b, 20)) m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); });
        check (std::abs (cents (frequencyBetween (octave, 0.8, 1.15), baseHz) - 1200.0) < 6.0, "with a range of 12, the pitch wheel bends a full octave");

        const auto half = renderWheels ({}, noteA3, 1.2f, 12, Wheels::vibrato,
                                        [&] (int b, juce::MidiBuffer& m) { if (at (b, 20)) m.addEvent (juce::MidiMessage::pitchWheel (1, 8192 + 4096), 0); });
        check (std::abs (cents (frequencyBetween (half, 0.8, 1.15), baseHz) - 600.0) < 6.0, "the pitch wheel half way up bends half as far");

        const auto returned = renderWheels ({}, noteA3, 1.6f, 2, Wheels::vibrato,
                                            [&] (int b, juce::MidiBuffer& m)
                                            {
                                                if (at (b, 20)) m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0);
                                                if (at (b, 60)) m.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0);
                                            });
        check (std::abs (cents (frequencyBetween (returned, 1.3, 1.55), baseHz)) < 2.0, "the pitch comes back when the wheel returns to the middle");

        const auto onOtherChannel = renderWheels ({}, noteA3, 1.0f, 2, Wheels::vibrato,
                                                  [&] (int b, juce::MidiBuffer& m) { if (at (b, 5)) m.addEvent (juce::MidiMessage::pitchWheel (7, 16383), 0); });
        check (std::abs (cents (frequencyBetween (onOtherChannel, 0.7, 0.95), baseHz) - 200.0) < 3.0, "the pitch wheel works on any MIDI channel");

        // A note that starts while the wheel is already up comes out bent, with no slide.
        const auto heldUp = renderWheels ({}, noteA3, 0.6f, 2, Wheels::vibrato,
                                          [&] (int b, juce::MidiBuffer& m) { if (at (b, 0)) m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); });
        check (std::abs (cents (frequencyBetween (heldUp, 0.02, 0.2), baseHz) - 200.0) < 3.0, "a note that starts while the wheel is up is already bent");

        const auto reset = renderWheels ({}, noteA3, 1.6f, 2, Wheels::vibrato,
                                         [&] (int b, juce::MidiBuffer& m)
                                         {
                                             if (at (b, 20)) m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0);
                                             if (at (b, 60)) m.addEvent (juce::MidiMessage::controllerEvent (1, 121, 0), 0); // reset all controllers
                                         });
        check (std::abs (cents (frequencyBetween (reset, 1.3, 1.55), baseHz)) < 2.0, "\"reset all controllers\" puts the pitch wheel back in the middle");

        // The wheels are smooth: a step in the wheel never makes a click.
        float biggestStep = 0.0f;
        for (size_t i = 1; i < bentUp.size(); ++i)
            biggestStep = std::max (biggestStep, std::abs (bentUp[i] - bentUp[i - 1]));
        check (biggestStep < 0.1f, "moving the pitch wheel suddenly does not click");

        // Wheels at rest leave the sound exactly as it was.
        const auto plain = renderWheels ({}, noteA3, 0.5f, 2, Wheels::vibrato, noMidi);
        const auto atRest = renderWheels ({}, noteA3, 0.5f, 2, Wheels::vibrato,
                                          [&] (int b, juce::MidiBuffer& m)
                                          {
                                              if (at (b, 3)) { m.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0); m.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0); }
                                          });
        float restDifference = 0.0f;
        for (size_t i = 0; i < plain.size(); ++i)
            restDifference = std::max (restDifference, std::abs (plain[i] - atRest[i]));
        check (restDifference < 1.0e-6f, "with both wheels at rest the sound is unchanged");

        // Mod wheel: vibrato swings the pitch up and down; a half-way wheel swings it half as far.
        auto vibratoCents = [&] (int cc)
        {
            const auto samples = renderWheels ({}, noteA3, 1.5f, 2, Wheels::vibrato,
                                               [&] (int b, juce::MidiBuffer& m) { if (at (b, 0)) m.addEvent (juce::MidiMessage::controllerEvent (1, 1, cc), 0); });
            double low = 1.0e9, high = 0.0;
            for (double from = 0.3; from < 1.3; from += 0.04)
            {
                const double f = frequencyBetween (samples, from, from + 0.04);
                if (f > 0.0) { low = std::min (low, f); high = std::max (high, f); }
            }
            return cents (high, low);
        };
        const double still = vibratoCents (0), full = vibratoCents (127), halfWheel = vibratoCents (64);
        std::cout << "vibrato swing: wheel 0 = " << still << " cents, half = " << halfWheel << " cents, full = " << full << " cents" << std::endl;
        check (still < 3.0, "with the mod wheel down there is no vibrato");
        check (full > 120.0 && full < 260.0, "the mod wheel all the way up swings the pitch about a semitone each way");
        check (halfWheel > 0.3 * full && halfWheel < 0.7 * full, "the mod wheel half way up gives about half the vibrato");

        // Mod wheel on Brightness: it opens the filter (when Brightness is turned down).
        auto trebleFor = [&] (int cc)
        {
            const auto samples = renderWheels ({ { "position", 2.0f / 3.0f }, { "cutoff", 400.0f } }, noteA3, 1.0f, 2, Wheels::brightness,
                                               [&] (int b, juce::MidiBuffer& m) { if (at (b, 0)) m.addEvent (juce::MidiMessage::controllerEvent (1, 1, cc), 0); });
            return measure (samples, 1.0f).brightness;
        };
        const double dull = trebleFor (0), bright = trebleFor (127);
        std::cout << "treble with Brightness at 400 Hz: wheel down = " << dull << ", wheel up = " << bright << std::endl;
        check (bright > 2.0 * dull, "the mod wheel set to Brightness opens the filter");

        // Mod wheel on Wave Shape: all the way up plays the last wave, as if the Wave Shape knob were at the end.
        const auto wheelShape = renderWheels ({}, noteA3, 0.5f, 2, Wheels::waveShape,
                                              [&] (int b, juce::MidiBuffer& m) { if (at (b, 0)) m.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0); });
        const auto knobShape = renderWheels ({ { "position", 1.0f } }, noteA3, 0.5f, 2, Wheels::waveShape, noMidi);
        float shapeDifference = 0.0f;
        for (size_t i = 0; i < wheelShape.size(); ++i)
            shapeDifference = std::max (shapeDifference, std::abs (wheelShape[i] - knobShape[i]));
        check (shapeDifference < 1.0e-5f, "the mod wheel set to Wave Shape moves the wave all the way to the end");

        // The extremes stay clean: a high note, a full octave bend, vibrato and a pitch LFO together.
        const auto extreme = renderWheels ({ { "position", 2.0f / 3.0f }, { "lfoTarget", 3.0f }, { "lfoAmount", 1.0f }, { "unisonVoices", 4.0f } },
                                           noteHigh, 1.0f, 12, Wheels::vibrato,
                                           [&] (int b, juce::MidiBuffer& m)
                                           {
                                               if (at (b, 0)) { m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); m.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0); }
                                           });
        check (allFinite (extreme) && peakOf (extreme) < 1.0f, "a high note with an octave bend, vibrato and a pitch LFO stays finite and below full scale");

        // The wheel settings belong to you, not to a sound.
        {
            LapizAudioProcessor processor;
            processor.getWheels().bendRange.store (5.0f);
            processor.getWheels().modTarget.store ((float) Wheels::brightness);
            processor.loadFactoryPreset (3);
            processor.loadSurprise();
            check (processor.getWheels().bendRange.load() == 5.0f && (int) processor.getWheels().modTarget.load() == Wheels::brightness,
                   "choosing a preset doesn't change the wheel settings");
        }

        // Saved settings: remembered, and a bad value falls back to the default.
        {
            const auto oldRange = Settings::loadBendRange();
            const auto oldTarget = Settings::loadModTarget();
            Settings::saveBendRange (7);
            Settings::saveModTarget (Wheels::waveShape);
            check (Settings::loadBendRange() == 7.0f && Settings::loadModTarget() == Wheels::waveShape, "the wheel settings are remembered");
            {
                LapizAudioProcessor processor;
                check (processor.getWheels().bendRange.load() == 7.0f && (int) processor.getWheels().modTarget.load() == Wheels::waveShape,
                       "a new LAPiZ starts with the saved wheel settings");
            }
            Settings::saveBendRange (3);
            Settings::saveModTarget (99);
            check (Settings::loadBendRange() == (float) Wheels::defaultBendRange && Settings::loadModTarget() == (int) Wheels::modTargetNames.size() - 1,
                   "a bad saved wheel setting falls back to something sensible");
            Settings::saveBendRange ((int) oldRange);
            Settings::saveModTarget (oldTarget);
        }

        // The on-screen wheels.
        {
            std::atomic<float> bend { 0.0f }, mod { 0.0f };
            WheelControl bendWheel (bend, true, "Pitch bend wheel", "test"), modWheel (mod, false, "Mod wheel", "test");
            bendWheel.setBounds (0, 0, 26, 60);
            modWheel.setBounds (0, 0, 26, 60);

            bendWheel.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
            modWheel.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
            check (std::abs (bend.load() - 0.1f) < 1.0e-5f && std::abs (mod.load() - 0.05f) < 1.0e-5f, "the wheels move with the up arrow key");
            modWheel.keyPressed (juce::KeyPress (juce::KeyPress::downKey));
            modWheel.keyPressed (juce::KeyPress (juce::KeyPress::downKey));
            check (mod.load() == 0.0f, "the mod wheel stops at the bottom");
            bendWheel.keyPressed (juce::KeyPress (juce::KeyPress::homeKey));
            check (bend.load() == 0.0f, "the Home key puts a wheel back at rest");
        }
    }

    // ---- Tape ----
    if (inThisPart())
    {
        // How loud one frequency is in a stretch of samples (a whole number of cycles, so it reads cleanly).
        auto amplitudeAt = [] (const std::vector<float>& samples, double hz, double fromSeconds, double toSeconds)
        {
            const size_t start = (size_t) (fromSeconds * testSampleRate), end = (size_t) (toSeconds * testSampleRate);
            double re = 0.0, im = 0.0;
            for (size_t i = start; i < end; ++i)
            {
                const double phase = juce::MathConstants<double>::twoPi * hz * (double) i / testSampleRate;
                re += samples[i] * std::cos (phase);
                im -= samples[i] * std::sin (phase);
            }
            return 2.0 * std::sqrt (re * re + im * im) / (double) (end - start);
        };

        const Setting tapeClean[] = { { "tapeOn", 1.0f }, { "tapeWarmth", 0.0f }, { "tapeWobble", 0.0f }, { "tapeHiss", 0.0f } };
        auto sineWith = [&] (std::initializer_list<Setting> extra)
        {
            std::vector<Setting> all { { "position", 0.0f } };
            all.insert (all.end(), extra.begin(), extra.end());
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            for (auto& s : all)
                setParam (processor, s.first, s.second);

            std::vector<float> left;
            juce::AudioBuffer<float> buffer (2, blockSize);
            for (int block = 0; block < (int) (4.0 * testSampleRate) / blockSize; ++block)
            {
                juce::MidiBuffer midi;
                if (block == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    left.push_back (buffer.getSample (0, i));
            }
            return left;
        };

        {
            LapizAudioProcessor processor;
            check (processor.getState().getRawParameterValue ("tapeOn")->load() < 0.5f, "Tape is off by default, so no preset changes");
        }

        const auto off = sineWith ({});
        const auto clean = sineWith ({ tapeClean[0], tapeClean[1], tapeClean[2], tapeClean[3] });
        const double offRms = measure (off, 4.0f).rms, cleanRms = measure (clean, 4.0f).rms;
        std::cout << "tape with every knob at 0: " << cleanRms / offRms << " x the level" << std::endl;
        check (cleanRms > 0.97 * offRms && cleanRms < 1.03 * offRms, "Tape with Warmth, Wobble and Hiss at 0 leaves the sound as it was");
        check (amplitudeAt (clean, 660.0, 0.2, 1.0) < 0.001, "Tape with its knobs at 0 adds no harmonics");

        // Warmth: saturation adds harmonics and keeps the level, and the top end gets softer.
        const auto warm = sineWith ({ { "tapeOn", 1.0f }, { "tapeWarmth", 1.0f }, { "tapeWobble", 0.0f }, { "tapeHiss", 0.0f } });
        const double third = amplitudeAt (warm, 660.0, 0.2, 1.0) / amplitudeAt (warm, 220.0, 0.2, 1.0);
        const double warmRms = measure (warm, 4.0f).rms;
        std::cout << "tape Warmth 100 %: 3rd harmonic is " << 100.0 * third << " % of the note, level " << warmRms / offRms << " x" << std::endl;
        const double halfWarmRms = measure (sineWith ({ { "tapeOn", 1.0f }, { "tapeWarmth", 0.5f }, { "tapeWobble", 0.0f }, { "tapeHiss", 0.0f } }), 4.0f).rms;
        std::cout << "tape level: Warmth 50 % = " << halfWarmRms / offRms << " x, 100 % = " << warmRms / offRms << " x" << std::endl;
        check (third > 0.01, "Warmth adds harmonics to a sine wave (tape saturation)");
        check (warmRms > 0.9 * offRms && warmRms < 1.1 * offRms && halfWarmRms > 0.9 * offRms && halfWarmRms < 1.1 * offRms,
               "Warmth keeps the same loudness, within about 1 dB");

        auto sawTreble = [&] (bool tapeOn, float warmth)
        {
            const auto samples = renderSamples ({ { "position", 2.0f / 3.0f }, { "tapeOn", tapeOn ? 1.0f : 0.0f }, { "tapeWarmth", warmth },
                                                  { "tapeWobble", 0.0f }, { "tapeHiss", 0.0f } }, noteA3, 1.0f, 0.1f);
            return measure (samples, 1.0f).brightness;
        };
        const double sawOff = sawTreble (false, 0.0f), sawWarm = sawTreble (true, 1.0f);
        std::cout << "saw treble: tape off " << sawOff << ", Warmth 100 % " << sawWarm << std::endl;
        check (sawWarm < 0.8 * sawOff, "Warmth softens the top end");

        // Wobble: the pitch sways a little over a few seconds, like a tape machine's wow and flutter.
        auto pitchSwingCents = [&] (const std::vector<float>& samples)
        {
            double low = 1.0e9, high = 0.0;
            for (double from = 0.5; from < 3.5; from += 0.1)
            {
                const double f = frequencyBetween (samples, from, from + 0.1);
                if (f > 0.0) { low = std::min (low, f); high = std::max (high, f); }
            }
            return 1200.0 * std::log2 (high / low);
        };
        const double steadyCents = pitchSwingCents (clean);
        const double wobbleCents = pitchSwingCents (sineWith ({ { "tapeOn", 1.0f }, { "tapeWarmth", 0.0f }, { "tapeWobble", 1.0f }, { "tapeHiss", 0.0f } }));
        const double halfWobbleCents = pitchSwingCents (sineWith ({ { "tapeOn", 1.0f }, { "tapeWarmth", 0.0f }, { "tapeWobble", 0.5f }, { "tapeHiss", 0.0f } }));
        std::cout << "tape pitch swing: Wobble 0 = " << steadyCents << " cents, 50 % = " << halfWobbleCents << " cents, 100 % = " << wobbleCents << " cents" << std::endl;
        check (steadyCents < 1.0, "with Wobble at 0 the pitch stays put");
        check (wobbleCents > 5.0 && wobbleCents < 40.0, "Wobble sways the pitch by a few cents, never wildly");
        check (halfWobbleCents > 0.2 * wobbleCents && halfWobbleCents < 0.8 * wobbleCents, "half Wobble sways it about half as much");

        // Hiss: steady quiet noise, even with no notes. Silent at 0.
        auto hissRms = [&] (float hiss, bool tapeOn)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "tapeOn", tapeOn ? 1.0f : 0.0f);
            setParam (processor, "tapeWarmth", 0.0f);
            setParam (processor, "tapeWobble", 0.0f);
            setParam (processor, "tapeHiss", hiss);

            double sumSq = 0.0;
            juce::AudioBuffer<float> buffer (2, blockSize);
            const int blocks = (int) testSampleRate / blockSize;
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < blockSize; ++i)
                        sumSq += buffer.getSample (c, i) * buffer.getSample (c, i);
            }
            return std::sqrt (sumSq / (2.0 * blocks * blockSize));
        };
        const double silentRms = hissRms (0.0f, true), quietRms = hissRms (0.2f, true), fullRms = hissRms (1.0f, true), offHiss = hissRms (1.0f, false);
        std::cout << "tape hiss level: 0 = " << silentRms << ", 20 % = " << quietRms << ", 100 % = " << fullRms << std::endl;
        check (silentRms == 0.0 && offHiss == 0.0, "no hiss with Hiss at 0, or with Tape off");
        check (fullRms > 0.0005 && fullRms < 0.003, "full Hiss is a quiet noise (about -55 dB at the default Volume)");
        check (quietRms > 0.1 * fullRms && quietRms < 0.4 * fullRms, "less Hiss is quieter");

        // Everything on at once, at the extremes, on a high note: still clean.
        const auto all = renderSamples ({ { "position", 2.0f / 3.0f }, { "distOn", 1.0f }, { "chorusOn", 1.0f }, { "delayOn", 1.0f }, { "reverbOn", 1.0f },
                                          { "tapeOn", 1.0f }, { "tapeWarmth", 1.0f }, { "tapeWobble", 1.0f }, { "tapeHiss", 1.0f } }, noteHigh, 1.0f, 1.0f);
        check (allFinite (all) && peakOf (all) < 2.0f, "all five effects at full, with Tape last, stay finite and under control");

        // Turning Tape off and on again starts clean.
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "tapeWobble", 1.0f);
            juce::AudioBuffer<float> buffer (2, blockSize);
            bool finite = true;
            for (int b = 0; b < 200; ++b)
            {
                setParam (processor, "tapeOn", (b / 10) % 2 == 0 ? 1.0f : 0.0f); // flipping it on and off every 10 blocks
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    finite = finite && std::isfinite (buffer.getSample (0, i)) && std::abs (buffer.getSample (0, i)) < 1.0f;
            }
            check (finite, "switching Tape on and off while a note plays stays finite and below full scale");
        }
    }

    // ---- Half Time ----
    if (inThisPart())
    {
        // A host that is playing, from a given song position (in beats), at 120 BPM.
        struct PlayingHost : juce::AudioPlayHead
        {
            double beats = 0.0;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setBpm (120.0);
                info.setPpqPosition (beats);
                info.setIsPlaying (true);
                return info;
            }
        };

        // A held A3 sine with Half Time set up by `settings`; optionally flips Half Time on at block `switchOnAt`.
        auto halfTimeRender = [] (std::initializer_list<Setting> settings, float seconds, PlayingHost* host = nullptr,
                                  std::function<void (LapizAudioProcessor&, int)> eachBlock = {})
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "position", 0.0f);
            for (auto& s : settings)
                setParam (processor, s.first, s.second);
            if (host != nullptr)
                processor.setPlayHead (host);

            const double startBeats = host != nullptr ? host->beats : 0.0;
            std::vector<float> left;
            juce::AudioBuffer<float> buffer (2, blockSize);
            const int blocks = (int) (seconds * (float) testSampleRate) / blockSize;
            for (int b = 0; b < blocks; ++b)
            {
                if (host != nullptr)
                    host->beats = startBeats + (double) (b * blockSize) / testSampleRate * 2.0; // 120 BPM: 2 beats a second
                if (eachBlock)
                    eachBlock (processor, b);
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    left.push_back (buffer.getSample (0, i));
            }
            return left;
        };
        auto cents = [] (double hz, double reference) { return 1200.0 * std::log2 (hz / reference); };
        auto biggestJump = [] (const std::vector<float>& s)
        {
            float jump = 0.0f;
            for (size_t i = 1; i < s.size(); ++i)
                jump = std::max (jump, std::abs (s[i] - s[i - 1]));
            return jump;
        };

        {
            LapizAudioProcessor processor;
            check (processor.getState().getRawParameterValue ("halfTimeOn")->load() < 0.5f
                       && juce::roundToInt (processor.getState().getRawParameterValue ("halfTimeLength")->load()) == Effects::defaultHalfTimeLength,
                   "Half Time is off by default, with a Length of 1/2");
        }

        const auto plain = halfTimeRender ({}, 2.5f);
        const auto offAgain = halfTimeRender ({ { "halfTimeOn", 0.0f }, { "halfTimeLength", 2.0f } }, 2.5f);
        float offDifference = 0.0f;
        for (size_t i = 0; i < plain.size(); ++i)
            offDifference = std::max (offDifference, std::abs (plain[i] - offAgain[i]));
        check (offDifference == 0.0f, "with Half Time off the sound is untouched");

        // 120 BPM with no song playing: 1/2 = stretches of one second. In the middle of each, the note is an octave down.
        const auto half = halfTimeRender ({ { "halfTimeOn", 1.0f } }, 3.0f);
        const double halfHz1 = frequencyBetween (half, 1.1, 1.45), halfHz2 = frequencyBetween (half, 2.1, 2.45);
        std::cout << "Half Time (1/2) on a 220 Hz note: " << halfHz1 << " Hz and " << halfHz2 << " Hz" << std::endl;
        check (std::abs (cents (halfHz1, 110.0)) < 5.0 && std::abs (cents (halfHz2, 110.0)) < 5.0, "Half Time plays the note an octave lower (half speed)");
        check (allFinite (half) && biggestJump (half) < 0.1f, "Half Time hands over between stretches without a click");

        const auto quarter = halfTimeRender ({ { "halfTimeOn", 1.0f }, { "halfTimeLength", 0.0f } }, 2.0f);
        const auto bar = halfTimeRender ({ { "halfTimeOn", 1.0f }, { "halfTimeLength", 2.0f } }, 5.0f);
        check (std::abs (cents (frequencyBetween (quarter, 0.6, 0.85), 110.0)) < 5.0
                   && std::abs (cents (frequencyBetween (bar, 2.2, 3.6), 110.0)) < 5.0,
               "Half Time works with every Length (1/4 and 1 bar)");

        // Switching it on and off while a note plays fades, so it never clicks.
        const auto flipping = halfTimeRender ({}, 3.0f, nullptr,
                                              [] (LapizAudioProcessor& p, int b) { setParam (p, "halfTimeOn", (b / 23) % 2 == 1 ? 1.0f : 0.0f); });
        check (allFinite (flipping) && biggestJump (flipping) < 0.1f, "switching Half Time on and off while a note plays doesn't click");

        // In time with the song: starting half way into a 1/2 stretch (beat 1), the first half second only has what came
        // before the note (silence); from the next stretch (beat 2, half a second in) the note plays, an octave down.
        PlayingHost host;
        host.beats = 1.0;
        const auto synced = halfTimeRender ({ { "halfTimeOn", 1.0f } }, 1.2f, &host);
        double early = 0.0;
        for (size_t i = (size_t) (0.05 * testSampleRate); i < (size_t) (0.45 * testSampleRate); ++i)
            early = std::max (early, (double) std::abs (synced[i]));
        std::cout << "Half Time following the song: loudest before the next stretch " << early
                  << ", then " << frequencyBetween (synced, 0.6, 0.95) << " Hz" << std::endl;
        check (early < 1.0e-3 && std::abs (cents (frequencyBetween (synced, 0.6, 0.95), 110.0)) < 5.0,
               "Half Time's stretches line up with the song's beats");

        const auto everything = renderSamples ({ { "position", 2.0f / 3.0f }, { "distOn", 1.0f }, { "chorusOn", 1.0f }, { "delayOn", 1.0f },
                                                 { "reverbOn", 1.0f }, { "tapeOn", 1.0f }, { "halfTimeOn", 1.0f }, { "halfTimeLength", 2.0f } },
                                               noteHigh, 1.5f, 1.5f);
        check (allFinite (everything) && peakOf (everything) < 2.0f, "Half Time with every effect on stays finite and under control");
    }

    // ---- Bass presets: the low end stays in the middle ----
    if (inThisPart())
    {
        // Plays a low C (C2 in FL Studio's naming) for 3 seconds and compares the left/right difference to the sum, below
        // about 150 Hz. Long enough that slowly beating copies are measured across their beat, not at one moment.
        auto lowSideRatio = [] (int presetIndex)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            processor.loadFactoryPreset (presetIndex);

            const float coeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 150.0f / (float) testSampleRate);
            float lowL = 0.0f, lowR = 0.0f;
            double mid = 0.0, side = 0.0;
            juce::AudioBuffer<float> buffer (2, blockSize);
            for (int b = 0; b < (int) (3.0 * testSampleRate) / blockSize; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 36, 0.8f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                {
                    lowL += coeff * (buffer.getSample (0, i) - lowL);
                    lowR += coeff * (buffer.getSample (1, i) - lowR);
                    mid += (double) (lowL + lowR) * (lowL + lowR);
                    side += (double) (lowL - lowR) * (lowL - lowR);
                }
            }
            return mid > 0.0 ? std::sqrt (side / mid) : 1.0;
        };

        double worst = 0.0;
        juce::String worstName;
        const auto& presets = FactoryPresets::list();
        for (int i = 0; i < (int) presets.size(); ++i)
            if (juce::String (presets[(size_t) i].category) == "Bass")
            {
                const double ratio = lowSideRatio (i);
                if (ratio > worst) { worst = ratio; worstName = presets[(size_t) i].name; }
            }
        std::cout << "bass presets: widest low end is " << worstName << " (side/mid " << worst << ")" << std::endl;
        check (worst < 0.25, "every bass preset keeps its low end in the middle, so it stays solid in mono");
    }

    // ---- Glide and Mono ----
    if (inThisPart())
    {
        struct Event { double seconds; bool on; int note; };
        // A sine wave played with timed key presses; returns the left channel.
        auto playEvents = [] (std::initializer_list<Setting> settings, std::vector<Event> events, float seconds)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "position", 0.0f);
            for (auto& s : settings)
                setParam (processor, s.first, s.second);

            std::vector<float> left;
            juce::AudioBuffer<float> buffer (2, blockSize);
            const int blocks = (int) (seconds * (float) testSampleRate) / blockSize;
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                for (auto& e : events)
                {
                    const int at = (int) (e.seconds * testSampleRate) - b * blockSize;
                    if (at >= 0 && at < blockSize)
                        midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, 0.8f) : juce::MidiMessage::noteOff (1, e.note), at);
                }
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    left.push_back (buffer.getSample (0, i));
            }
            return left;
        };
        auto cents = [] (double hz, double reference) { return 1200.0 * std::log2 (hz / reference); };
        auto biggestJump = [] (const std::vector<float>& s, double from, double to)
        {
            float jump = 0.0f;
            for (size_t i = (size_t) (from * testSampleRate) + 1; i < (size_t) (to * testSampleRate); ++i)
                jump = std::max (jump, std::abs (s[i] - s[i - 1]));
            return jump;
        };
        const int a3 = noteA3, a4 = noteA3 + 12; // 220 Hz and 440 Hz

        {
            LapizAudioProcessor processor;
            check (processor.getState().getRawParameterValue ("glide")->load() == 0.0f
                       && processor.getState().getRawParameterValue ("mono")->load() < 0.5f,
                   "Glide is off and Mono is off by default");
        }

        // Mono, Glide 0.3 s: hold A3, then press A4 while still holding it: the note slides up an octave without restarting.
        const std::vector<Event> overlap { { 0.0, true, a3 }, { 0.5, true, a4 }, { 1.2, false, a4 }, { 1.9, false, a3 } };
        const auto slide = playEvents ({ { "mono", 1.0f }, { "glide", 0.3f } }, overlap, 2.6f);
        const double startHz = frequencyBetween (slide, 0.2, 0.45), midHz = frequencyBetween (slide, 0.6, 0.66);
        const double upHz = frequencyBetween (slide, 0.95, 1.15), backHz = frequencyBetween (slide, 1.65, 1.85);
        std::cout << "Mono glide: " << startHz << " Hz, sliding " << midHz << " Hz, then " << upHz << " Hz, back to " << backHz << " Hz" << std::endl;
        check (std::abs (cents (startHz, 220.0)) < 3.0 && midHz > 240.0 && midHz < 420.0 && std::abs (cents (upHz, 440.0)) < 3.0,
               "in Mono, pressing a key while another is held slides the note to it");
        check (std::abs (cents (backHz, 220.0)) < 3.0, "letting go of the newer key slides back to the one still held");
        check (biggestJump (slide, 0.45, 1.9) < 0.05f, "the slide is smooth: the note doesn't restart or click");
        double tail = 0.0;
        for (size_t i = (size_t) (2.4 * testSampleRate); i < slide.size(); ++i)
            tail = std::max (tail, (double) std::abs (slide[i]));
        check (tail < 1.0e-3, "letting go of every key ends the note");

        // Mono: only one note sounds, even for a chord (the last key pressed).
        const auto chord = playEvents ({ { "mono", 1.0f } }, { { 0.0, true, a3 }, { 0.0, true, a3 + 7 }, { 0.0, true, a4 } }, 0.6f);
        check (std::abs (cents (frequencyBetween (chord, 0.2, 0.55), 440.0)) < 3.0, "in Mono a chord plays just its last note");

        // Mono, separate notes (the first let go before the next): no slide, the new note starts on its own pitch.
        const auto separate = playEvents ({ { "mono", 1.0f }, { "glide", 0.3f }, { "release", 0.01f } },
                                          { { 0.0, true, a3 }, { 0.4, false, a3 }, { 0.5, true, a4 } }, 1.0f);
        check (std::abs (cents (frequencyBetween (separate, 0.51, 0.56), 440.0)) < 5.0, "in Mono, separate notes don't slide");

        // Poly with Glide: each new note slides in from the last one played.
        const auto poly = playEvents ({ { "glide", 0.3f }, { "release", 0.01f } },
                                      { { 0.0, true, a3 }, { 0.4, false, a3 }, { 0.5, true, a4 } }, 1.2f);
        const double polyEarly = frequencyBetween (poly, 0.6, 0.66), polyLate = frequencyBetween (poly, 0.95, 1.15);
        std::cout << "Poly glide: " << polyEarly << " Hz half way, then " << polyLate << " Hz" << std::endl;
        check (polyEarly > 240.0 && polyEarly < 420.0 && std::abs (cents (polyLate, 440.0)) < 3.0,
               "in Poly with Glide, a new note slides in from the last one played");

        // Glide 0 and Mono off: exactly the same as before (no slides at all).
        const auto plain = playEvents ({}, { { 0.0, true, a3 }, { 0.4, false, a3 }, { 0.5, true, a4 } }, 1.0f);
        const auto zeroGlide = playEvents ({ { "glide", 0.0f }, { "mono", 0.0f } }, { { 0.0, true, a3 }, { 0.4, false, a3 }, { 0.5, true, a4 } }, 1.0f);
        float difference = 0.0f;
        for (size_t i = 0; i < plain.size(); ++i)
            difference = std::max (difference, std::abs (plain[i] - zeroGlide[i]));
        check (difference == 0.0f && std::abs (cents (frequencyBetween (plain, 0.51, 0.56), 440.0)) < 5.0, "with Glide off, notes don't slide");

        // Mono with Glide 0: legato jumps straight to the new key, without restarting.
        const auto jump = playEvents ({ { "mono", 1.0f } }, overlap, 1.2f);
        check (std::abs (cents (frequencyBetween (jump, 0.51, 0.56), 440.0)) < 5.0, "in Mono with Glide off, overlapping notes jump without restarting");

        // A long slide down from a high note, with everything moving, stays clean; switching Mono while notes ring doesn't hang.
        const auto wild = playEvents ({ { "mono", 1.0f }, { "glide", 2.0f }, { "position", 2.0f / 3.0f }, { "unisonVoices", 6.0f }, { "analog", 1.0f } },
                                      { { 0.0, true, noteHigh }, { 0.3, true, 36 }, { 1.5, false, 36 }, { 1.6, false, noteHigh } }, 2.5f);
        check (allFinite (wild) && peakOf (wild) < 1.0f, "a 2-second slide down five octaves stays finite and below full scale");
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "release", 0.05f);
            juce::AudioBuffer<float> buffer (2, blockSize);
            auto run = [&] (juce::MidiBuffer midi, int blocks)
            {
                double loudest = 0.0;
                for (int b = 0; b < blocks; ++b)
                {
                    buffer.clear();
                    processor.processBlock (buffer, midi);
                    midi.clear();
                    for (int i = 0; i < blockSize; ++i)
                        loudest = std::max (loudest, (double) std::abs (buffer.getSample (0, i)));
                }
                return loudest;
            };
            juce::MidiBuffer chordOn;
            for (int n : { 48, 52, 55 })
                chordOn.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
            run (chordOn, 10);
            setParam (processor, "mono", 1.0f); // switch while the chord rings
            juce::MidiBuffer slideOn;
            slideOn.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
            slideOn.addEvent (juce::MidiMessage::noteOn (1, 64, 0.8f), 100);
            run (slideOn, 10);
            setParam (processor, "mono", 0.0f); // and back, while the mono note slides
            juce::MidiBuffer allUp;
            for (int n : { 48, 52, 55, 60, 64 })
                allUp.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            run (allUp, 40);
            check (run ({}, 5) < 1.0e-4, "switching Mono on and off while notes play leaves no note stuck");
        }
    }

    // ---- Sub ----
    if (inThisPart())
    {
        auto amplitudeAt = [] (const std::vector<float>& samples, double hz, double fromSeconds, double toSeconds)
        {
            const size_t start = (size_t) (fromSeconds * testSampleRate), end = (size_t) (toSeconds * testSampleRate);
            double re = 0.0, im = 0.0;
            for (size_t i = start; i < end; ++i)
            {
                const double phase = juce::MathConstants<double>::twoPi * hz * (double) i / testSampleRate;
                re += samples[i] * std::cos (phase);
                im -= samples[i] * std::sin (phase);
            }
            return 2.0 * std::sqrt (re * re + im * im) / (double) (end - start);
        };
        // Both channels of a held A3 sine.
        auto stereo = [] (std::initializer_list<Setting> settings)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "position", 0.0f);
            for (auto& s : settings)
                setParam (processor, s.first, s.second);
            std::pair<std::vector<float>, std::vector<float>> out;
            juce::AudioBuffer<float> buffer (2, blockSize);
            for (int b = 0; b < (int) testSampleRate / blockSize; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                {
                    out.first.push_back (buffer.getSample (0, i));
                    out.second.push_back (buffer.getSample (1, i));
                }
            }
            return out;
        };

        {
            LapizAudioProcessor processor;
            check (processor.getState().getRawParameterValue ("sub")->load() == 0.0f, "Sub is off by default");
        }

        const auto noSub = stereo ({}), withSub = stereo ({ { "sub", 1.0f } });
        const double below = amplitudeAt (withSub.first, 110.0, 0.2, 0.8), note = amplitudeAt (withSub.first, 220.0, 0.2, 0.8);
        std::cout << "Sub at 100 % on a 220 Hz note: 110 Hz is " << below / note << " x the note" << std::endl;
        check (amplitudeAt (noSub.first, 110.0, 0.2, 0.8) < 0.001 && below > 0.5 * note && below < 1.0 * note,
               "Sub adds a tone one octave below the note");

        // The sub is the same in both speakers: under a wide unison stack, the sub's tone (110 Hz) is in the
        // middle (left + right) and missing from the difference between the speakers (left - right).
        const auto spreadSub = stereo ({ { "unisonVoices", 4.0f }, { "unisonWidth", 1.0f }, { "sub", 1.0f } });
        std::vector<float> sum, difference;
        for (size_t i = 0; i < spreadSub.first.size(); ++i)
        {
            sum.push_back (spreadSub.first[i] + spreadSub.second[i]);
            difference.push_back (spreadSub.first[i] - spreadSub.second[i]);
        }
        const double subMiddle = amplitudeAt (sum, 110.0, 0.2, 0.8), subSides = amplitudeAt (difference, 110.0, 0.2, 0.8);
        std::cout << "Sub under a wide stack: middle " << subMiddle << ", sides " << subSides << std::endl;
        check (subMiddle > 0.1 && subSides < 0.01 * subMiddle, "Sub sits in the middle, even under a wide unison stack");

        // The sub follows the pitch wheel: bent up an octave, it lands where the note used to be.
        const auto bent = renderWheels ({ { "sub", 1.0f } }, noteA3, 1.0f, 12, Wheels::vibrato,
                                        [] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); });
        check (amplitudeAt (bent, 220.0, 0.2, 0.8) > 0.5 * amplitudeAt (bent, 440.0, 0.2, 0.8) && amplitudeAt (bent, 110.0, 0.2, 0.8) < 0.01,
               "Sub follows the pitch wheel (bent up an octave, it moves up an octave too)");

        const auto loud = renderSamples ({ { "sub", 1.0f }, { "unisonVoices", 8.0f }, { "analog", 1.0f } }, 36, 1.0f, 0.3f);
        check (allFinite (loud) && peakOf (loud) < 1.0f, "a low note with full Sub and eight copies stays below full scale");
    }

    // ---- The Play view: library, Play page, High Pass and Slope ----
    if (inThisPart())
    {
        // The library.
        {
            const auto previousFavorites = Settings::loadFavorites();
            const auto previousRecent = juce::PropertiesFile (Settings::fileOptions()).getValue ("recent");
            LapizAudioProcessor processor;
            PresetLibrary library (processor);
            library.setBounds (0, 0, 226, 526);

            library.setCategory (9); // Bass
            bool allBass = ! library.getItems().empty();
            for (auto& item : library.getItems())
                allBass = allBass && item.category == "Bass";
            const auto basses = (size_t) std::count_if (FactoryPresets::list().begin(), FactoryPresets::list().end(),
                                                        [] (const FactoryPresets::Preset& p) { return juce::String (p.category) == "Bass"; });
            check (allBass && basses >= 17 && library.getItems().size() == basses, "the Bass category lists every bass");

            bool everyCategory = true;
            for (int c = 3; c <= 10; ++c)
            {
                library.setCategory (c);
                everyCategory = everyCategory && ! library.getItems().empty();
            }
            check (everyCategory, "every sound category in the grid has sounds in it");

            library.setCategory (PresetLibrary::all);
            library.setSearchText ("reese");
            check (library.getItems().size() == 8, "searching \"reese\" finds the eight reese basses");
            library.setSearchText ("no such sound");
            check (library.getItems().empty(), "a search with no matches shows nothing");
            library.setSearchText ("");

            library.setCategory (9);
            library.loadItem (4);
            check (processor.getPresetName() == library.getItems()[4].name, "clicking a sound in the list loads it");
            {
                const int note = PresetLibrary::previewNote (processor);
                const bool held = library.getPreviewNote() == note && processor.getKeyboardState().isNoteOn (1, note);
                library.loadItem (5); // a quick second pick lets go of the first note and plays again
                const bool once = library.getPreviewNote() == note && processor.getKeyboardState().isNoteOn (1, note);
                juce::Random random (11);
                processor.rollProgression (random, Chords::Mood::dreamy, 9, 4); // A minor
                const bool inKey = PresetLibrary::previewNote (processor) == 36 + 9;
                check (held && once && note >= 36 && note < 48 && inKey,
                       "picking a sound plays the low root of your key on the piano, like clicking that key");
            }

            library.toggleFavoriteItem (4);
            const bool starred = Settings::loadFavorites().contains (library.getItems()[4].key());
            library.toggleFavoriteItem (4);
            check (starred && ! Settings::loadFavorites().contains (library.getItems()[4].key()), "the star in the list adds and removes a favorite");

            Settings::addRecent ("factory:Thick Reese");
            Settings::addRecent ("factory:Warm Pad");
            Settings::addRecent ("factory:Thick Reese");
            library.setCategory (PresetLibrary::recent);
            check (library.getItems().size() >= 2 && library.getItems()[0].name == "Thick Reese" && library.getItems()[1].name == "Warm Pad",
                   "Recent lists the sounds you loaded last, newest first, without repeats");

            Settings::saveFavorites (previousFavorites);
            juce::PropertiesFile file (Settings::fileOptions());
            file.setValue ("recent", previousRecent);
            file.saveIfNeeded();
        }

        // Play or Edit is remembered.
        {
            const auto previous = Settings::loadView();
            Settings::saveView ("edit");
            const bool edit = Settings::loadView() == "edit";
            Settings::saveView ("banana");
            check (edit && Settings::loadView() == "play", "LAPiZ remembers Play or Edit, and opens on Play otherwise");
            Settings::saveView (previous);
        }

        // The Play page's controls are the same controls as in Edit.
        {
            LapizAudioProcessor processor;
            PlayPage page (processor, [] (juce::Component&, const juce::String&) {});
            page.setBounds (0, 0, 740, 526);
            std::function<juce::Slider* (juce::Component&, const juce::String&)> find = [&find] (juce::Component& c, const juce::String& title) -> juce::Slider*
            {
                for (auto* child : c.getChildren())
                {
                    if (auto* slider = dynamic_cast<juce::Slider*> (child); slider != nullptr && slider->getTitle() == title)
                        return slider;
                    if (auto* found = find (*child, title))
                        return found;
                }
                return nullptr;
            };
            auto value = [&processor] (const char* id) { return processor.getState().getRawParameterValue (id)->load(); };

            bool allThere = true;
            for (auto* title : { "Attack", "Release", "Wave Position", "LFO Amount", "High Pass", "Cutoff", "Reverb Mix", "Reverb Size",
                                 "Reverb Tone", "Tape Warmth", "Tape Wobble", "Tape Hiss" })
                allThere = allThere && find (page, title) != nullptr;
            check (allThere, "the Play page has Attack, Release and every quick control");

            if (allThere)
            {
                find (page, "Attack")->setValue (1.5, juce::sendNotificationSync);
                find (page, "High Pass")->setValue (500.0, juce::sendNotificationSync);
                find (page, "Tape Warmth")->setValue (0.9, juce::sendNotificationSync);
                check (std::abs (value ("attack") - 1.5f) < 0.01f && std::abs (value ("lowCut") - 500.0f) < 1.0f && std::abs (value ("tapeWarmth") - 0.9f) < 0.001f,
                       "moving a Play page control moves the same setting as in Edit");
                find (page, "Reverb Tone")->setValue (0.8, juce::sendNotificationSync);
                check (std::abs (value ("reverbDamping") - 0.2f) < 0.001f, "Reverb Tone is Darkness turned around (up is brighter)");
            }
        }

        // High Pass (low cut): off at its lowest; up, it takes the lows out and leaves the highs.
        const auto plainLow = renderSamples ({ { "position", 0.0f } }, 36, 0.6f, 0.1f);
        const auto offLow = renderSamples ({ { "position", 0.0f }, { "lowCut", 20.0f } }, 36, 0.6f, 0.1f);
        float lowDifference = 0.0f;
        for (size_t i = 0; i < plainLow.size(); ++i)
            lowDifference = std::max (lowDifference, std::abs (plainLow[i] - offLow[i]));
        check (lowDifference == 0.0f, "High Pass at its lowest leaves the sound untouched");
        const double lowRms = measure (renderSamples ({ { "position", 0.0f }, { "lowCut", 600.0f } }, 36, 0.6f, 0.1f), 0.6f).rms;
        const double highRms = measure (renderSamples ({ { "position", 0.0f }, { "lowCut", 600.0f } }, noteHigh, 0.6f, 0.1f), 0.6f).rms;
        const double highPlain = measure (renderSamples ({ { "position", 0.0f } }, noteHigh, 0.6f, 0.1f), 0.6f).rms;
        std::cout << "High Pass at 600 Hz: a low C keeps " << lowRms / measure (plainLow, 0.6f).rms << " x its level, a high note " << highRms / highPlain << " x" << std::endl;
        check (lowRms < 0.2 * measure (plainLow, 0.6f).rms && highRms > 0.9 * highPlain, "High Pass takes the lows out and leaves the highs");

        // Slope: steep cuts more above the cutoff than gentle; gentle is the filter as it always was.
        // The 12th harmonic of a 220 Hz saw (2640 Hz), well above an 800 Hz cutoff: 12 dB per octave cuts it about 20 dB,
        // 24 dB per octave about twice as much. Measured against the note itself, over a whole number of cycles.
        auto harmonicRatio = [] (const std::vector<float>& s)
        {
            auto amplitude = [&s] (double hz)
            {
                double re = 0.0, im = 0.0;
                for (size_t i = (size_t) (0.2 * testSampleRate); i < (size_t) (0.45 * testSampleRate); ++i)
                {
                    const double phase = juce::MathConstants<double>::twoPi * hz * (double) i / testSampleRate;
                    re += s[i] * std::cos (phase);
                    im -= s[i] * std::sin (phase);
                }
                return std::sqrt (re * re + im * im);
            };
            return amplitude (2640.0) / amplitude (220.0);
        };
        const auto gentle = renderSamples ({ { "position", 2.0f / 3.0f }, { "cutoff", 800.0f } }, noteA3, 0.5f, 0.1f);
        const auto steep = renderSamples ({ { "position", 2.0f / 3.0f }, { "cutoff", 800.0f }, { "filterSlope", 1.0f } }, noteA3, 0.5f, 0.1f);
        const double gentleDb = 20.0 * std::log10 (harmonicRatio (gentle)), steepDb = 20.0 * std::log10 (harmonicRatio (steep));
        std::cout << "Slope at 800 Hz: the 12th harmonic sits " << gentleDb << " dB (gentle) and " << steepDb << " dB (steep) below the note" << std::endl;
        check (allFinite (steep) && steepDb < gentleDb - 12.0, "a steep Slope cuts the highs much harder than a gentle one");
        const auto steepEdgy = render ({ { "cutoff", 1000.0f }, { "filterSlope", 1.0f }, { "resonance", 1.0f } });
        check (steepEdgy.allFinite && steepEdgy.peak < 2.0f, "a steep Slope with full Emphasis stays stable");
    }

    // ---- Filter circuits: the Ladder ----
    if (inThisPart())
    {
        constexpr float ladder = (float) Circuits::ladder;
        auto amplitudeAt = [] (const std::vector<float>& samples, double hz, double fromSeconds, double toSeconds)
        {
            const size_t start = (size_t) (fromSeconds * testSampleRate), end = (size_t) (toSeconds * testSampleRate);
            double re = 0.0, im = 0.0;
            for (size_t i = start; i < end; ++i)
            {
                const double phase = juce::MathConstants<double>::twoPi * hz * (double) i / testSampleRate;
                re += samples[i] * std::cos (phase);
                im -= samples[i] * std::sin (phase);
            }
            return 2.0 * std::sqrt (re * re + im * im) / (double) (end - start);
        };
        auto db = [] (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); };

        // Clean is the default, so every existing sound plays exactly as before.
        check ((int) LapizAudioProcessor().getState().getRawParameterValue ("circuit")->load() == Circuits::clean,
               "the Clean circuit is the default");

        // Stable everywhere: every type and slope, full Emphasis, full Analog, low and high notes, open and closed.
        bool stable = true;
        float worstPeak = 0.0f;
        for (float type : { 0.0f, 1.0f, 2.0f })
            for (float steep : { 0.0f, 1.0f })
                for (float cutoff : { 60.0f, 700.0f, 5000.0f, 20000.0f })
                    for (int note : { 24, noteA3, noteHigh })
                    {
                        const auto m = measure (renderSamples ({ { "circuit", ladder }, { "filterType", type }, { "filterSlope", steep },
                                                                 { "cutoff", cutoff }, { "resonance", 1.0f }, { "analog", 1.0f } },
                                                               note, 0.3f, 0.2f), 0.3f);
                        stable = stable && m.allFinite;
                        worstPeak = std::max (worstPeak, m.peak);
                    }
        std::cout << "Ladder at full Emphasis and Analog: loudest peak " << worstPeak << std::endl;
        check (stable && worstPeak < 1.5f, "the Ladder stays stable and in bounds at every setting");

        // With Emphasis at 0 and the filter open, the Ladder plays about as loud as Clean.
        const double cleanRms = render ({ { "cutoff", 3000.0f } }).rms;
        const double ladderRms = render ({ { "circuit", ladder }, { "cutoff", 3000.0f } }).rms;
        std::cout << "Ladder vs Clean at 3 kHz: " << db (ladderRms / cleanRms) << " dB" << std::endl;
        check (std::abs (db (ladderRms / cleanRms)) < 2.0, "the Ladder plays about as loud as Clean");
        {
            // Analog drives the Ladder harder; that changes its tone, not how loud it is. Also with a sub underneath.
            bool even = true;
            for (float analog : { 0.5f, 1.0f })
                for (float sub : { 0.0f, 0.5f })
                {
                    const double c = render ({ { "cutoff", 3000.0f }, { "analog", analog }, { "sub", sub } }).rms;
                    const double l = render ({ { "circuit", ladder }, { "cutoff", 3000.0f }, { "analog", analog }, { "sub", sub } }).rms;
                    std::cout << "Ladder vs Clean, Analog " << analog << ", Sub " << sub << ": " << db (l / c) << " dB" << std::endl;
                    even = even && std::abs (db (l / c)) < 2.0;
                }
            check (even, "turning up Analog on the Ladder doesn't make it quieter");
        }

        // Steep is the full four-stage ladder, 24 dB per octave: the 12th harmonic of 220 Hz (2640 Hz) above an
        // 800 Hz cutoff is cut far more than with the two-stage output.
        const auto two = renderSamples ({ { "circuit", ladder }, { "cutoff", 800.0f } }, noteA3, 0.5f, 0.1f);
        const auto four = renderSamples ({ { "circuit", ladder }, { "cutoff", 800.0f }, { "filterSlope", 1.0f } }, noteA3, 0.5f, 0.1f);
        const double twoDb = db (amplitudeAt (two, 2640.0, 0.2, 0.45) / amplitudeAt (two, 220.0, 0.2, 0.45));
        const double fourDb = db (amplitudeAt (four, 2640.0, 0.2, 0.45) / amplitudeAt (four, 220.0, 0.2, 0.45));
        std::cout << "Ladder at 800 Hz: the 12th harmonic sits " << twoDb << " dB (gentle) and " << fourDb << " dB (steep) below the note" << std::endl;
        check (fourDb < twoDb - 15.0, "the steep Ladder is the full 24 dB per octave");

        // The curve on screen matches what it plays: a quiet note (so it barely saturates), harmonics around the cutoff.
        {
            const float cutoff = 1500.0f;
            const auto quiet = renderSamples ({ { "circuit", ladder }, { "cutoff", cutoff }, { "filterSlope", 1.0f },
                                                { "resonance", 0.5f }, { "position", 0.0f } }, noteA3, 0.5f, 0.1f);
            const auto open = renderSamples ({ { "position", 0.0f } }, noteA3, 0.5f, 0.1f);
            const float k = Circuits::ladderFeedback (0.5f);
            const double heard = amplitudeAt (quiet, 220.0, 0.2, 0.45) / amplitudeAt (open, 220.0, 0.2, 0.45);
            const double drawn = FilterMath::ladderMagnitudeAt (FilterMath::lowPass, true, 220.0f, cutoff, k,
                                                                Circuits::Ladder::outputGain (FilterMath::lowPass, k), testSampleRate);
            std::cout << "Ladder curve at 220 Hz: plays " << db (heard) << " dB, drawn " << db (drawn) << " dB" << std::endl;
            check (std::abs (db (heard) - db (drawn)) < 1.0, "the Ladder's curve on screen matches what it plays");
        }

        // Its famous traits: Emphasis thins the lows (the note itself drops) and rings at the cutoff.
        {
            const auto plain = renderSamples ({ { "circuit", ladder }, { "cutoff", 1760.0f }, { "filterSlope", 1.0f } }, noteA3, 0.5f, 0.1f);
            const auto strong = renderSamples ({ { "circuit", ladder }, { "cutoff", 1760.0f }, { "filterSlope", 1.0f }, { "resonance", 0.9f } }, noteA3, 0.5f, 0.1f);
            const double lows = db (amplitudeAt (strong, 220.0, 0.2, 0.45) / amplitudeAt (plain, 220.0, 0.2, 0.45));
            const double ring = db (amplitudeAt (strong, 1760.0, 0.2, 0.45) / amplitudeAt (plain, 1760.0, 0.2, 0.45));
            std::cout << "Ladder Emphasis 90 %: the note " << lows << " dB, the harmonic at the cutoff " << ring << " dB" << std::endl;
            check (lows < -1.0 && ring > 10.0, "Emphasis on the Ladder thins the lows and rings at the cutoff");
        }

        // It saturates like the circuit: a pure sine through the open ladder picks up harmonics, more with Analog.
        {
            auto harmonics = [&] (float analog)
            {
                const auto s = renderSamples ({ { "circuit", ladder }, { "cutoff", 20000.0f }, { "position", 0.0f },
                                                { "analog", analog } }, noteA3, 0.5f, 0.1f);
                return amplitudeAt (s, 660.0, 0.2, 0.45) / amplitudeAt (s, 220.0, 0.2, 0.45);
            };
            const auto cleanSine = renderSamples ({ { "cutoff", 20000.0f }, { "position", 0.0f } }, noteA3, 0.5f, 0.1f);
            const double clean = amplitudeAt (cleanSine, 660.0, 0.2, 0.45) / amplitudeAt (cleanSine, 220.0, 0.2, 0.45);
            const double low = harmonics (0.0f), high = harmonics (1.0f);
            std::cout << "Third harmonic on a sine: Clean " << db (clean) << " dB, Ladder " << db (low) << " dB, Ladder at full Analog "
                      << db (high) << " dB" << std::endl;
            check (low > clean * 10.0 && high > low * 2.0, "the Ladder saturates, and more with Analog");
        }

        // Saturation on a high note doesn't fold back as out-of-tune tones (it runs at twice the sample rate).
        // At Analog 0, since Analog also lets the pitch drift, which would smear the harmonics.
        {
            const double hz = juce::MidiMessage::getMidiNoteInHertz (noteHigh);
            auto outOfTuneDb = [hz] (const std::vector<float>& s)
            {
                return 10.0 * std::log10 (std::max (nonHarmonicFraction (s, (size_t) (0.2 * testSampleRate), hz), 1.0e-15));
            };
            const double clean = outOfTuneDb (renderSamples ({ { "cutoff", 20000.0f } }, noteHigh, 1.0f, 0.1f));
            const double ladderDb = outOfTuneDb (renderSamples ({ { "circuit", ladder }, { "cutoff", 20000.0f } }, noteHigh, 1.0f, 0.1f));
            std::cout << "High saw, out-of-tune energy: Clean " << clean << " dB, Ladder " << ladderDb << " dB" << std::endl;
            check (ladderDb < -40.0 && ladderDb < clean + 1.0, "the Ladder's saturation adds no aliasing (no more than Clean)");

            // The oversampling on its own gives back what went in (a little later), at the same level.
            Circuits::HalfBand halfBand;
            double inEnergy = 0.0, outEnergy = 0.0;
            for (int i = 0; i < 48000; ++i)
            {
                const float x = std::sin (juce::MathConstants<float>::twoPi * 5000.0f * (float) i / 48000.0f);
                float a, b;
                halfBand.upsample (x, a, b);
                const float y = halfBand.downsample (a, b);
                if (i >= 1000)
                {
                    inEnergy += (double) x * x;
                    outEnergy += (double) y * y;
                }
            }
            std::cout << "Oversampling round trip at 5 kHz: " << 10.0 * std::log10 (outEnergy / inEnergy) << " dB" << std::endl;
            check (std::abs (10.0 * std::log10 (outEnergy / inEnergy)) < 0.1, "the oversampling keeps the level");
        }

        // How much work the Ladder is: an 8-note chord of 8 unison copies for 4 seconds, timed against Clean.
        {
            auto timeChord = [] (float circuit)
            {
                LapizAudioProcessor processor;
                processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
                processor.prepareToPlay (testSampleRate, blockSize);
                setParam (processor, "circuit", circuit);
                setParam (processor, "unisonVoices", 8.0f);
                setParam (processor, "cutoff", 2000.0f);
                juce::AudioBuffer<float> buffer (2, blockSize);
                const auto start = juce::Time::getMillisecondCounterHiRes();
                for (int block = 0; block < (int) (4.0 * testSampleRate) / blockSize; ++block)
                {
                    juce::MidiBuffer midi;
                    if (block == 0)
                        for (int note : { 48, 52, 55, 59, 60, 64, 67, 71 })
                            midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.6f), 0);
                    buffer.clear();
                    processor.processBlock (buffer, midi);
                }
                return (juce::Time::getMillisecondCounterHiRes() - start) / 4000.0 * 100.0; // percent of real time
            };
            const double clean = timeChord (0.0f), ladderLoad = timeChord (ladder);
            std::cout << "8-note chord, 8 copies: Clean uses " << clean << " % of one core, Ladder " << ladderLoad << " %" << std::endl;
        }

        // Switching circuits while a note plays doesn't blow up.
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "position", 2.0f / 3.0f);
            setParam (processor, "resonance", 0.8f);
            setParam (processor, "cutoff", 900.0f);
            juce::AudioBuffer<float> buffer (2, blockSize);
            float peak = 0.0f;
            for (int block = 0; block < 60; ++block)
            {
                juce::MidiBuffer midi;
                if (block == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, noteA3, 0.8f), 0);
                if (block % 10 == 5)
                    setParam (processor, "circuit", (block / 10) % 2 == 0 ? ladder : 0.0f);
                buffer.clear();
                processor.processBlock (buffer, midi);
                peak = std::max (peak, buffer.getMagnitude (0, blockSize));
            }
            check (std::isfinite (peak) && peak < 1.0f, "switching circuits during a note is smooth");
        }
    }

    // ---- Filter circuits: the Diode ----
    if (inThisPart())
    {
        constexpr float diode = (float) Circuits::diode;
        auto amplitudeAt = [] (const std::vector<float>& samples, double hz, double fromSeconds, double toSeconds)
        {
            const size_t start = (size_t) (fromSeconds * testSampleRate), end = (size_t) (toSeconds * testSampleRate);
            double re = 0.0, im = 0.0;
            for (size_t i = start; i < end; ++i)
            {
                const double phase = juce::MathConstants<double>::twoPi * hz * (double) i / testSampleRate;
                re += samples[i] * std::cos (phase);
                im -= samples[i] * std::sin (phase);
            }
            return 2.0 * std::sqrt (re * re + im * im) / (double) (end - start);
        };
        auto db = [] (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); };

        bool stable = true;
        float worstPeak = 0.0f;
        for (float type : { 0.0f, 1.0f, 2.0f })
            for (float steep : { 0.0f, 1.0f })
                for (float cutoff : { 60.0f, 700.0f, 5000.0f, 20000.0f })
                    for (int note : { 24, noteA3, noteHigh })
                    {
                        const auto m = measure (renderSamples ({ { "circuit", diode }, { "filterType", type }, { "filterSlope", steep },
                                                                 { "cutoff", cutoff }, { "resonance", 1.0f }, { "analog", 1.0f } },
                                                               note, 0.3f, 0.2f), 0.3f);
                        stable = stable && m.allFinite;
                        worstPeak = std::max (worstPeak, m.peak);
                    }
        std::cout << "Diode at full Emphasis and Analog: loudest peak " << worstPeak << std::endl;
        check (stable && worstPeak < 1.5f, "the Diode stays stable and in bounds at every setting");

        const double cleanRms = render ({ { "cutoff", 3000.0f } }).rms;
        const double diodeRms = render ({ { "circuit", diode }, { "cutoff", 3000.0f } }).rms;
        std::cout << "Diode vs Clean at 3 kHz: " << db (diodeRms / cleanRms) << " dB" << std::endl;
        check (std::abs (db (diodeRms / cleanRms)) < 3.0, "the Diode plays about as loud as Clean");

        // The curve on screen matches what it plays, below, around and above the cutoff.
        {
            const float cutoff = 1500.0f;
            const auto quiet = renderSamples ({ { "circuit", diode }, { "cutoff", cutoff }, { "filterSlope", 1.0f },
                                                { "resonance", 0.5f }, { "position", 2.0f / 3.0f } }, noteA3, 0.5f, 0.1f);
            const auto open = renderSamples ({ { "position", 2.0f / 3.0f } }, noteA3, 0.5f, 0.1f);
            const float k = Circuits::diodeFeedback (0.5f);
            // Close up to the resonance; far above it the stages saturate a little even on a quiet note (the drawing
            // leaves that out, as the Ladder's does), so a few dB more is cut there than drawn.
            double worst = 0.0, worstFar = 0.0;
            for (double hz : { 220.0, 1320.0, 2200.0, 4400.0 })
            {
                const double heard = amplitudeAt (quiet, hz, 0.2, 0.45) / amplitudeAt (open, hz, 0.2, 0.45);
                const double drawn = FilterMath::diodeMagnitudeAt (FilterMath::lowPass, true, (float) hz, cutoff, k,
                                                                   Circuits::Ladder::diodeOutputGain (FilterMath::lowPass, true, k),
                                                                   Circuits::diodeCoupling, Circuits::diodeCutoffScale, testSampleRate);
                std::cout << "Diode curve at " << hz << " Hz: plays " << db (heard) << " dB, drawn " << db (drawn) << " dB" << std::endl;
                (hz > 3000.0 ? worstFar : worst) = std::max (hz > 3000.0 ? worstFar : worst, std::abs (db (heard) - db (drawn)));
            }
            check (worst < 1.5 && worstFar < 5.0, "the Diode's curve on screen matches what it plays");
        }

        // Its character: Emphasis rings, and it's a different sound from the Ladder at the same settings.
        {
            const auto plain = renderSamples ({ { "circuit", diode }, { "cutoff", 1200.0f }, { "filterSlope", 1.0f } }, noteA3, 0.5f, 0.1f);
            const auto strong = renderSamples ({ { "circuit", diode }, { "cutoff", 1200.0f }, { "filterSlope", 1.0f }, { "resonance", 0.9f } }, noteA3, 0.5f, 0.1f);
            const auto ladder = renderSamples ({ { "circuit", (float) Circuits::ladder }, { "cutoff", 1200.0f }, { "filterSlope", 1.0f }, { "resonance", 0.9f } }, noteA3, 0.5f, 0.1f);
            double ringBest = -100.0, differs = 0.0;
            for (int h = 5; h <= 10; ++h)
            {
                const double hz = 220.0 * h;
                ringBest = std::max (ringBest, db (amplitudeAt (strong, hz, 0.2, 0.45) / amplitudeAt (plain, hz, 0.2, 0.45)));
                differs = std::max (differs, std::abs (db (amplitudeAt (strong, hz, 0.2, 0.45) / amplitudeAt (ladder, hz, 0.2, 0.45))));
            }
            std::cout << "Diode Emphasis 90 %: rings up to " << ringBest << " dB; differs from the Ladder by up to " << differs << " dB" << std::endl;
            check (ringBest > 8.0 && differs > 3.0, "Emphasis on the Diode rings, with its own sound, not the Ladder's");
        }

        // Switching between all three circuits while a note plays stays smooth.
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            setParam (processor, "resonance", 0.8f);
            setParam (processor, "cutoff", 900.0f);
            juce::AudioBuffer<float> buffer (2, blockSize);
            float peak = 0.0f;
            for (int block = 0; block < 300; ++block)
            {
                juce::MidiBuffer midi;
                if (block == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 45, 0.8f), 0);
                if (block % 10 == 5)
                    setParam (processor, "circuit", (float) ((block / 10) % 3));
                buffer.clear();
                processor.processBlock (buffer, midi);
                peak = std::max (peak, buffer.getMagnitude (0, blockSize));
            }
            check (std::isfinite (peak) && peak < 1.0f, "switching between Clean, Ladder and Diode during a note is smooth");
        }
    }

    // ---- Distortion: Soft and Overdrive ----
    if (inThisPart())
    {
        auto amplitudeAt = [] (const std::vector<float>& samples, double hz)
        {
            const size_t start = (size_t) (0.2 * testSampleRate), end = (size_t) (0.45 * testSampleRate);
            double re = 0.0, im = 0.0;
            for (size_t i = start; i < end; ++i)
            {
                const double phase = juce::MathConstants<double>::twoPi * hz * (double) i / testSampleRate;
                re += samples[i] * std::cos (phase);
                im -= samples[i] * std::sin (phase);
            }
            return 2.0 * std::sqrt (re * re + im * im) / (double) (end - start);
        };
        check ((int) LapizAudioProcessor().getState().getRawParameterValue ("distCircuit")->load() == Effects::softClip,
               "the distortion's Soft circuit is the default");

        // Overdrive keeps the lows clean: a low sine plus a mid sine, driven hard. Soft crushes the low one into
        // harmonics; Overdrive passes it with far less, while the mids still break up.
        auto drive = [] (float circuit)
        {
            const auto low = renderSamples ({ { "position", 0.0f }, { "distOn", 1.0f }, { "distCircuit", circuit }, { "distDrive", 0.8f },
                                              { "distTone", 1.0f }, { "distMix", 1.0f } }, 33, 0.5f, 0.1f); // 55 Hz
            return low;
        };
        const auto soft = drive (0.0f), pedal = drive (1.0f);
        const double softThird = amplitudeAt (soft, 165.0) / amplitudeAt (soft, 55.0);
        const double pedalThird = amplitudeAt (pedal, 165.0) / amplitudeAt (pedal, 55.0);
        const auto mid = renderSamples ({ { "position", 0.0f }, { "distOn", 1.0f }, { "distCircuit", 1.0f }, { "distDrive", 0.8f },
                                          { "distTone", 1.0f }, { "distMix", 1.0f } }, 81, 0.5f, 0.1f); // 880 Hz
        const double midThird = amplitudeAt (mid, 2640.0) / amplitudeAt (mid, 880.0);
        std::cout << "Distortion on a 55 Hz sine, third harmonic: Soft " << 20.0 * std::log10 (softThird) << " dB, Overdrive "
                  << 20.0 * std::log10 (pedalThird) << " dB; Overdrive at 880 Hz " << 20.0 * std::log10 (midThird) << " dB" << std::endl;
        check (pedalThird < softThird * 0.3 && midThird > pedalThird * 3.0, "Overdrive leaves the lows clean and breaks up the mids");

        bool levelsOk = true;
        for (float driveAmount : { 0.0f, 0.5f, 1.0f })
        {
            const auto s = measure (renderSamples ({ { "distOn", 1.0f }, { "distCircuit", 1.0f }, { "distDrive", driveAmount } }, noteA3, 0.5f, 0.2f), 0.5f);
            const auto c = measure (renderSamples ({ { "distOn", 1.0f }, { "distCircuit", 0.0f }, { "distDrive", driveAmount } }, noteA3, 0.5f, 0.2f), 0.5f);
            std::cout << "Overdrive vs Soft at Drive " << driveAmount << ": " << 20.0 * std::log10 (s.rms / c.rms) << " dB, peak " << s.peak << std::endl;
            levelsOk = levelsOk && s.allFinite && s.peak < 1.0f && std::abs (20.0 * std::log10 (s.rms / c.rms)) < 4.0;
        }
        check (levelsOk, "Overdrive plays about as loud as Soft at any Drive");
    }

    // ---- Chords: the chord progression generator ----
    if (inThisPart())
    {
        using namespace Chords;

        // Every mood, both lengths, many seeds: the right number of chords, each one's notes are its own,
        // the bass is its root and lowest, and everything sits in a sensible range.
        bool shapesOk = true, moveSmoothly = true;
        int worstJump = 0;
        double totalMove = 0.0;
        int moves = 0;
        for (int m = 1; m < (int) moodNames.size(); ++m)
            for (int length : lengths)
                for (int seed = 1; seed <= 40; ++seed)
                {
                    juce::Random random (seed * 13 + m);
                    const auto p = make (random, (Mood) m, anyKey, length);
                    shapesOk = shapesOk && (int) p.chords.size() == length && p.mood == (Mood) m;
                    for (size_t i = 0; i < p.chords.size(); ++i)
                    {
                        const auto& c = p.chords[i];
                        std::vector<int> pcs;
                        for (int interval : info (c.quality).intervals)
                            pcs.push_back ((c.root + interval) % 12);
                        shapesOk = shapesOk && c.notes.size() >= 4 && c.notes.front() % 12 == c.root
                                   && c.notes.front() >= 28 && c.notes.front() <= 39 && chordName (c, p).isNotEmpty();
                        for (size_t n = 1; n < c.notes.size(); ++n)
                            shapesOk = shapesOk && c.notes[n] >= 48 && c.notes[n] <= 79 && c.notes[n] > c.notes.front()
                                       && std::find (pcs.begin(), pcs.end(), c.notes[n] % 12) != pcs.end();
                        if (i > 0)
                        {
                            // Each note of this chord, against the nearest note of the last one.
                            const auto& before = p.chords[i - 1].notes;
                            for (size_t n = 1; n < c.notes.size(); ++n)
                            {
                                int nearest = 99;
                                for (size_t b = 1; b < before.size(); ++b)
                                    nearest = std::min (nearest, std::abs (c.notes[n] - before[b]));
                                worstJump = std::max (worstJump, nearest);
                                totalMove += nearest;
                                ++moves;
                            }
                        }
                    }
                }
        // Most notes stay or step; an added color note (a 9th, say) can enter up to a 7th or so away.
        moveSmoothly = worstJump <= 10 && totalMove / moves < 1.6;
        std::cout << "Chords: notes move " << totalMove / moves << " semitones on average from one chord to the next, at most " << worstJump << std::endl;
        check (shapesOk, "every rolled chord has the right notes, its root in the bass, in a good range");
        check (moveSmoothly, "the chords are voiced so the notes move smoothly from one to the next");

        // Rolls vary, and Any mood and Any key reach every mood and many keys.
        {
            juce::StringArray sequences;
            std::set<int> moodsSeen, keysSeen;
            juce::Random rolls (2024); // one generator for every roll, as the plugin keeps
            for (int roll = 0; roll < 100; ++roll)
            {
                const auto p = make (rolls);
                juce::String names;
                for (const auto& c : p.chords)
                    names << chordName (c, p) << " ";
                sequences.addIfNotAlreadyThere (names);
                moodsSeen.insert ((int) p.mood);
                keysSeen.insert (p.key);
            }
            std::cout << "Chords: 100 rolls gave " << sequences.size() << " different progressions, moods " << moodsSeen.size() << " keys " << keysSeen.size() << std::endl;
            check (sequences.size() >= 80 && moodsSeen.size() == moodNames.size() - 1 && keysSeen.size() == 12,
                   "rolled progressions vary, across every mood and key");

            juce::Random random (5);
            const auto inD = make (random, Mood::sad, 2, 8);
            check (inD.key == 2 && inD.mood == Mood::sad && inD.chords.size() == 8, "a chosen key, mood and length are kept");
        }

        // Names and numerals, spelled for the key.
        {
            Progression p;
            p.key = 0;
            for (auto [degree, quality] : { std::pair { 0, Quality::major }, { 7, Quality::major }, { 9, Quality::minor }, { 5, Quality::major7 } })
            {
                Chord c;
                c.degree = degree;
                c.root = degree;
                c.quality = quality;
                p.chords.push_back (c);
            }
            const bool popOk = chordName (p.chords[0], p) == "C" && chordName (p.chords[1], p) == "G" && chordName (p.chords[2], p) == "Am"
                               && chordName (p.chords[3], p) == "Fmaj7" && numeral (p.chords[2], p) == "vi" && numeral (p.chords[3], p) == "IVmaj7";
            Progression fMinor;
            fMinor.key = 5;
            fMinor.minor = true;
            Chord six;
            six.degree = 8;
            six.root = 1;
            fMinor.chords.push_back (six);
            check (popOk && chordName (six, fMinor) == "Db" && numeral (six, fMinor) == "VI" && keyName (fMinor) == "F minor",
                   "chords are named and numbered the way musicians write them");
        }

        // The MIDI file: every note, a bar per chord, the song's tempo, and it reads back.
        {
            juce::Random random (3);
            const auto p = make (random, Mood::chill, 7, 4);
            size_t total = 0;
            for (const auto& c : p.chords)
                total += c.notes.size();
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LapizTestChords.mid");
            check (writeMidi (p, 90.0, file), "a progression saves as a MIDI file");
            juce::MidiFile back;
            juce::FileInputStream in (file);
            const bool read = in.openedOk() && back.readFrom (in);
            int noteOns = 0;
            double lastOff = 0.0, tempo = 0.0;
            if (read && back.getNumTracks() == 1)
                for (const auto* e : *back.getTrack (0))
                {
                    if (e->message.isNoteOn())
                        ++noteOns;
                    if (e->message.isNoteOff())
                        lastOff = std::max (lastOff, e->message.getTimeStamp());
                    if (e->message.isTempoMetaEvent())
                        tempo = 60.0 / e->message.getTempoSecondsPerQuarterNote();
                }
            file.deleteFile();
            check (read && noteOns == (int) total && std::abs (lastOff - 4.0 * beatsPerChord * ticksPerBeat) < 0.5 && std::abs (tempo - 90.0) < 0.1
                       && back.getTimeFormat() == ticksPerBeat,
                   "the MIDI file has every note, a bar per chord, at the song's tempo");
            check (fileName (p).endsWith (".mid") && fileName (p).contains ("Chill"), "the MIDI file is named after the key and mood");
        }

        // Kept with the project, untouched by presets; history goes back and forward.
        {
            LapizAudioProcessor a;
            check (! a.hasProgression(), "there are no chords until you roll");
            juce::Random random (21);
            a.rollProgression (random, Mood::epic, 4, 4);
            const auto first = title (a.getProgression());
            a.rollProgression (random, Mood::dreamy, anyKey, 8);
            const auto second = Chords::toXml (a.getProgression())->toString();
            a.backToProgression();
            const bool backOk = title (a.getProgression()) == first && a.canGoForwardToProgression() && a.getProgressionNumber() == 1;
            a.forwardToProgression();
            check (backOk && Chords::toXml (a.getProgression())->toString() == second && a.getProgressionCount() == 2,
                   "back and forward go through the progressions you rolled");

            a.loadFactoryPreset (3);
            check (Chords::toXml (a.getProgression())->toString() == second, "loading a preset doesn't change your chords");

            juce::MemoryBlock project;
            a.getStateInformation (project);
            LapizAudioProcessor b;
            b.setStateInformation (project.getData(), (int) project.getSize());
            check (b.hasProgression() && Chords::toXml (b.getProgression())->toString() == second && b.getPresetName() == a.getPresetName(),
                   "the progression is saved with the project, alongside the sound");

            Progression untouched = a.getProgression();
            juce::XmlElement junk ("Chords");
            check (! fromXml (junk, untouched) && Chords::toXml (untouched)->toString() == second, "a broken saved progression is ignored");
        }

        // ---- Animations ----
        {
            auto settle = [] (Motion::Tuning tuning, float& peak)
            {
                Motion::Spring spring;
                spring.snap (0.0f);
                spring.target = 1.0f;
                float t = 0.0f;
                peak = 0.0f;
                while (spring.step (1.0f / 60.0f, tuning) && t < 5.0f)
                {
                    peak = std::max (peak, spring.value);
                    t += 1.0f / 60.0f;
                }
                return spring.value == 1.0f ? t : 99.0f;
            };
            float quickPeak = 0.0f, slidePeak = 0.0f, squishPeak = 0.0f, glidePeak = 0.0f;
            const float quickTime = settle (Motion::quick, quickPeak), slideTime = settle (Motion::slide, slidePeak);
            const float squishTime = settle (Motion::squish, squishPeak), glideTime = settle (Motion::glide, glidePeak);
            std::cout << "springs: quick " << quickTime << " s, peak " << quickPeak << "; slide " << slideTime << " s, peak " << slidePeak
                      << "; squish " << squishTime << " s, peak " << squishPeak << "; glide " << glideTime << " s, peak " << glidePeak << std::endl;
            check (quickTime < 0.8f && quickPeak > 1.08f && quickPeak < 1.25f, "the main spring is quick and fun: settles in under 0.8 s, overshooting 8-25 %");
            check (slideTime < 0.6f && slidePeak < 1.1f, "pages slide in quickly, with only a small overshoot");
            check (squishTime < 1.0f && glideTime < 0.8f && glidePeak < 1.12f, "presses spring back and knobs glide within a second, knobs barely overshooting");
            check (Motion::springIn (0.0f) == 0.0f && std::abs (Motion::springIn (3.0f) - 1.0f) < 0.001f && Motion::springIn (0.15f) > 0.9f,
                   "pop-ins start at nothing, arrive fast and end exactly in place");

            // A change mid-way carries on from where the spring is, with its speed, so nothing jumps.
            Motion::Spring spring;
            spring.snap (0.0f);
            spring.target = 1.0f;
            spring.step (0.1f, Motion::quick);
            const float before = spring.value, speed = spring.velocity;
            spring.target = -1.0f;
            check (spring.value == before && spring.velocity == speed && speed > 0.0f, "a new target never makes the spring jump");

            // In the window: knobs glide to a new sound and land exactly on it; pages slide and the overlay goes away.
            LapizAudioProcessor processor;
            const auto previousView = Settings::loadView();
            Settings::saveView ("edit");
            {
                LapizAudioProcessorEditor editor (processor);
                Motion::setOn (true);
                Motion::pretendShowing() = true;
                Motion::Driver::advanceAll (0.0);

                std::vector<juce::Slider*> sliders;
                std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
                {
                    if (auto* sl = dynamic_cast<juce::Slider*> (&c)) sliders.push_back (sl);
                    for (auto* child : c.getChildren()) collect (*child);
                };
                collect (editor);
                auto gliding = [&] { int n = 0; for (auto* sl : sliders) if (sl->getProperties().contains ("motionShown")) ++n; return n; };

                processor.loadFactoryPreset (5);
                const int glidingNow = gliding();
                Motion::Driver::advanceAll (0.12);
                bool between = false;
                for (auto* sl : sliders)
                    if (sl->getProperties().contains ("motionShown"))
                        between = between || std::abs (Motion::SliderGlide::shownProportion (*sl, 0.0f) - Motion::SliderGlide::proportion (*sl)) > 0.01f;
                Motion::Driver::advanceAll (2.0);
                check (glidingNow > 3 && between && gliding() == 0, "a new sound's knobs glide there (" + juce::String (glidingNow) + " of "
                                                                     + juce::String ((int) sliders.size()) + " moved) and land exactly on it");

                std::function<Motion::Transition* (juce::Component&)> findTransition = [&] (juce::Component& c) -> Motion::Transition*
                {
                    if (auto* t = dynamic_cast<Motion::Transition*> (&c)) return t;
                    for (auto* child : c.getChildren()) if (auto* t = findTransition (*child)) return t;
                    return nullptr;
                };
                auto* transition = findTransition (editor);
                auto* chords = findButton (editor, "Chords");
                if (chords != nullptr) clickButton (*chords);
                Motion::Driver::advanceAll (0.08);
                const bool sliding = transition != nullptr && transition->isVisible();
                Motion::Driver::advanceAll (1.5);
                check (sliding && ! transition->isVisible(), "switching views slides the pages over, then gets out of the way");

                Motion::setOn (false);
                processor.loadFactoryPreset (9);
                check (gliding() == 0, "with Animations off, knobs jump straight to a new sound");
            }
            Motion::pretendShowing() = false;
            Settings::saveView (previousView);
        }

        // The tests (and some hosts) make processors on the stack, and Windows gives a thread only 1 MB of it:
        // a 72 KB processor crashed the Windows test run of 1.11 before it printed a word.
        check (sizeof (LapizAudioProcessor) < 16 * 1024,
               "The processor is small enough to make on the stack (" + juce::String ((int) sizeof (LapizAudioProcessor)) + " bytes)");

        // The player: a bar per chord at the song's tempo (120 with no host), on LAPiZ's sound, lit on the piano.
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            juce::Random random (8);
            processor.rollProgression (random, Mood::happy, 0, 4);
            const auto& chords = processor.getProgression().chords;
            auto& player = processor.getChordPlayer();
            juce::AudioBuffer<float> buffer (2, blockSize);

            auto runFor = [&] (double seconds)
            {
                double sumSq = 0.0;
                const int blocks = (int) (seconds * testSampleRate) / blockSize;
                for (int b = 0; b < blocks; ++b)
                {
                    juce::MidiBuffer midi;
                    buffer.clear();
                    processor.processBlock (buffer, midi);
                    for (int i = 0; i < blockSize; ++i)
                        sumSq += (double) buffer.getSample (0, i) * buffer.getSample (0, i);
                }
                return std::sqrt (sumSq / std::max (1, blocks * blockSize));
            };

            player.playAll();
            const double sound = runFor (0.5);
            const bool firstOk = player.getPlayingChord() == 0 && player.isPlayingAll()
                                 && processor.getKeyboardState().isNoteOn (1, chords[0].notes.front());
            // A note of the first chord that the second doesn't share must have stopped.
            int leftBehind = -1;
            for (int note : chords[0].notes)
                if (std::find (chords[1].notes.begin(), chords[1].notes.end(), note) == chords[1].notes.end())
                    leftBehind = note;
            runFor (1.7); // 2.2 s in: a bar at 120 is 2 s
            const bool secondOk = player.getPlayingChord() == 1 && processor.getKeyboardState().isNoteOn (1, chords[1].notes.front())
                                  && leftBehind >= 0 && ! processor.getKeyboardState().isNoteOn (1, leftBehind);
            runFor (6.0); // past the end of 4 bars
            bool allOff = true;
            for (int n = 0; n < 128; ++n)
                allOff = allOff && ! processor.getKeyboardState().isNoteOn (1, n);
            check (sound > 0.01 && firstOk && secondOk && player.getPlayingChord() == -1 && allOff,
                   "Play plays the chords on LAPiZ's sound, a bar each at the song's tempo, then stops");

            player.playOne (2);
            runFor (0.3);
            const bool oneOk = player.getPlayingChord() == 2 && ! player.isPlayingAll();
            player.stop();
            runFor (0.05);
            bool stopped = player.getPlayingChord() == -1;
            for (int n = 0; n < 128; ++n)
                stopped = stopped && ! processor.getKeyboardState().isNoteOn (1, n);
            check (oneOk && stopped, "clicking a chord plays just that chord, and Stop lets go of every note");

            // Rolling again while it plays: the old notes stop and nothing is left hanging.
            player.playAll();
            runFor (0.3);
            processor.rollProgression (random, Mood::sad, 0, 4);
            runFor (0.3);
            player.stop();
            runFor (0.05);
            bool clean = true;
            for (int n = 0; n < 128; ++n)
                clean = clean && ! processor.getKeyboardState().isNoteOn (1, n);
            check (clean, "rolling new chords while they play leaves no notes stuck");
        }

        // ---- Styles ----
        {
            juce::Random random (31);
            bool blockOk = true, pulseOk = true, strumOk = true, arpOk = true, inChordOk = true, inBarOk = true;
            for (int roll = 0; roll < 40; ++roll)
            {
                auto p = make (random, Mood::any, anyKey, roll % 2 == 0 ? 4 : 8);
                for (int st = 1; st < (int) styleNames.size(); ++st)
                {
                    p.style = (Style) st;
                    const auto notes = chordNotes (p);
                    for (size_t i = 0; i < p.chords.size(); ++i)
                    {
                        const auto& c = p.chords[i];
                        const double bar = 4.0 * (double) i;
                        std::vector<Note> mine;
                        for (const auto& n : notes)
                            if (n.start >= bar && n.start < bar + 4.0)
                                mine.push_back (n);
                        std::set<double> onsets;
                        for (const auto& n : mine)
                        {
                            onsets.insert (std::round (n.start * 1000.0) / 1000.0);
                            inChordOk = inChordOk && std::find (c.notes.begin(), c.notes.end(), n.note) != c.notes.end();
                            inBarOk = inBarOk && n.length > 0.0 && n.end() <= bar + 4.0 + 1.0e-9 && n.velocity >= 1 && n.velocity <= 127;
                        }
                        if (p.style == Style::block)
                            blockOk = blockOk && mine.size() == c.notes.size() && onsets.size() == 1;
                        if (p.style == Style::pulse)
                            pulseOk = pulseOk && onsets.size() == 8;
                        if (p.style == Style::strum)
                            strumOk = strumOk && onsets.size() > (size_t) 6; // six strums, each rolled across its notes
                        if (p.style == Style::arp)
                        {
                            // One note at a time above the bass, and every note of the chord gets its turn.
                            std::vector<Note> upper;
                            for (const auto& n : mine)
                                if (n.note != c.notes.front())
                                    upper.push_back (n);
                            std::sort (upper.begin(), upper.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
                            for (size_t k = 1; k < upper.size(); ++k)
                                arpOk = arpOk && upper[k - 1].end() <= upper[k].start + 1.0e-9;
                            std::set<int> played;
                            for (const auto& n : upper)
                                played.insert (n.note);
                            arpOk = arpOk && played.size() == c.notes.size() - 1;
                        }
                    }
                }
            }
            check (blockOk, "Block holds each chord for its bar");
            check (pulseOk, "Pulse plays each chord in eighths");
            check (strumOk, "Strum rolls through each chord's notes, six strums a bar");
            check (arpOk, "Arp plays the notes above the bass one at a time, and every one of them");
            check (inChordOk && inBarOk, "every style plays only the chord's own notes, inside its bar");

            // Any style picks every style over many rolls; a specific one is kept.
            std::set<int> stylesSeen;
            for (int roll = 0; roll < 60; ++roll)
                stylesSeen.insert ((int) make (random, Mood::any, anyKey, 4, Style::any).style);
            check (stylesSeen.size() == styleNames.size() - 1 && make (random, Mood::any, anyKey, 4, Style::arp).style == Style::arp,
                   "Any style picks among all the styles, and a picked style is kept");

            // The MIDI file has every note of the style, in time.
            auto p = make (random, Mood::happy, 2, 4, Style::strum);
            const auto expected = chordNotes (p);
            const auto midi = toMidi (p, 120.0);
            int ons = 0;
            bool timesOk = true;
            const auto* track = midi.getTrack (0);
            for (int e = 0; track != nullptr && e < track->getNumEvents(); ++e)
            {
                const auto& m = track->getEventPointer (e)->message;
                if (! m.isNoteOn())
                    continue;
                bool found = false;
                for (const auto& n : expected)
                    found = found || (n.note == m.getNoteNumber() && std::abs (n.start * ticksPerBeat - m.getTimeStamp()) < 1.0);
                timesOk = timesOk && found;
                ++ons;
            }
            check (ons == (int) expected.size() && timesOk, "the MIDI file plays the chords in their style, every note in its place");
        }

        // ---- The dragged file plays what LAPiZ plays ----
        {
            // Every key, mood and style: the file is written, read back and compared with the notes the player sends.
            juce::Random random (113);
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("LapizDragTest.mid");
            using Hit = std::pair<int, int>; // when (in ticks) and which note
            auto readHits = [&file] (std::vector<Hit>& hits)
            {
                juce::FileInputStream in (file);
                juce::MidiFile midi;
                if (! in.openedOk() || ! midi.readFrom (in) || midi.getNumTracks() != 1)
                    return false;
                for (const auto* event : *midi.getTrack (0))
                {
                    if (event->message.isPitchWheel() || event->message.isController())
                        return false; // nothing that could bend or change the instrument it's dropped on
                    if (event->message.isNoteOn())
                        hits.push_back ({ juce::roundToInt (event->message.getTimeStamp()), event->message.getNoteNumber() });
                }
                return true;
            };
            bool same = true;
            for (int roll = 0; roll < 96; ++roll)
            {
                auto p = make (random, Mood::any, roll % 12, 4, Style::any);
                rollLine (random, p, roll % 2 == 0 ? Line::melody : Line::bassline);
                std::vector<Hit> dragged, played;
                same = same && writeMidi (toMidi (p, 120.0), file) && readHits (dragged)
                            && writeMidi (lineToMidi (p, 120.0), file) && readHits (dragged);

                ChordPlayer player;
                player.setProgression (p);
                player.playAll();
                constexpr double rate = 9600.0; // 120 beats a minute: 4800 samples a beat, 50 a tick
                for (int block = 0; block < (int) (totalBeats (p) * 4800.0) / 480 + 2; ++block)
                {
                    juce::MidiBuffer out;
                    player.process (out, 480, rate, 120.0);
                    for (const auto metadata : out)
                        if (metadata.getMessage().isNoteOn())
                            played.push_back ({ juce::roundToInt ((block * 480 + metadata.samplePosition) / 50.0), metadata.getMessage().getNoteNumber() });
                }
                auto byNote = [] (const Hit& a, const Hit& b) { return std::pair (a.second, a.first) < std::pair (b.second, b.first); };
                std::sort (dragged.begin(), dragged.end(), byNote);
                std::sort (played.begin(), played.end(), byNote);
                same = same && ! dragged.empty() && dragged.size() == played.size();
                for (size_t n = 0; same && n < dragged.size(); ++n)
                    same = dragged[n].second == played[n].second && std::abs (dragged[n].first - played[n].first) <= 1;
            }
            file.deleteFile();
            check (same, "the MIDI you drag out has the same notes LAPiZ plays, in every key");
        }

        // ---- Melodies and basslines ----
        {
            juce::Random random (57);
            bool rangeOk = true, monoOk = true, strongOk = true, endOk = true, scaleOk = true, timeOk = true;
            int scaleNotes = 0, allNotes = 0;
            for (int roll = 0; roll < 60; ++roll)
            {
                auto p = make (random, Mood::any, anyKey, roll % 3 == 0 ? 8 : 4);
                rollLine (random, p, Line::melody);
                const auto& m = p.lineNotes;
                if (m.empty())
                {
                    rangeOk = false;
                    continue;
                }
                for (size_t k = 0; k < m.size(); ++k)
                {
                    const auto& n = m[k];
                    const auto& chord = p.chords[(size_t) juce::jlimit (0, (int) p.chords.size() - 1, (int) (n.start / 4.0))];
                    rangeOk = rangeOk && n.note >= melodyLow && n.note <= melodyHigh;
                    timeOk = timeOk && n.start >= 0.0 && n.end() <= totalBeats (p) + 1.0e-9;
                    if (k > 0)
                        monoOk = monoOk && m[k - 1].end() <= n.start + 1.0e-9;
                    const double inBar = std::fmod (n.start, 4.0);
                    if (inBar == 0.0 || inBar == 2.0)
                        strongOk = strongOk && inChord (n.note, chord);
                    ++allNotes;
                    if (inScale (n.note, p) || inChord (n.note, chord))
                        ++scaleNotes;
                }
                endOk = endOk && inChord (m.back().note, p.chords.back()) && m.back().end() > totalBeats (p) - 1.0;
            }
            scaleOk = scaleNotes == allNotes;
            check (rangeOk && timeOk, "melodies sit above the chords, inside the progression");
            check (monoOk, "a melody plays one note at a time");
            check (strongOk, "melodies land on a note of the chord on beats 1 and 3");
            check (scaleOk, "every melody note is in the key or in its chord");
            check (endOk, "melodies end on a note of the last chord, held");

            // Basslines: low, one note at a time, the chord's root on every downbeat.
            bool bassRange = true, bassMono = true, bassRoots = true;
            for (int roll = 0; roll < 60; ++roll)
            {
                auto p = make (random, Mood::any, anyKey, 4);
                rollLine (random, p, Line::bassline);
                const auto& b = p.lineNotes;
                for (size_t k = 0; k < b.size(); ++k)
                {
                    bassRange = bassRange && b[k].note >= bassLow && b[k].note <= bassHigh;
                    if (k > 0)
                        bassMono = bassMono && b[k - 1].end() <= b[k].start + 1.0e-9;
                    if (std::fmod (b[k].start, 4.0) == 0.0)
                        bassRoots = bassRoots && b[k].note % 12 == p.chords[(size_t) (b[k].start / 4.0)].root;
                }
                bassRoots = bassRoots && b.size() >= p.chords.size();
            }
            check (bassRange && bassMono, "basslines are low and play one note at a time");
            check (bassRoots, "basslines play each chord's root on its downbeat");

            // With a bassline the chords leave the low root to it; with a melody they keep it.
            auto p = make (random, Mood::happy, 0, 4);
            rollLine (random, p, Line::bassline);
            bool noLowRoot = true;
            for (const auto& n : chordNotes (p))
                noLowRoot = noLowRoot && n.note >= 48;
            rollLine (random, p, Line::melody);
            bool lowRoot = false;
            for (const auto& n : chordNotes (p))
                lowRoot = lowRoot || n.note < 48;
            check (noLowRoot && lowRoot, "a bassline takes over the low end from the chords; a melody doesn't");

            // Lines vary, and the line's MIDI file holds just the line.
            juce::StringArray lines;
            for (int roll = 0; roll < 20; ++roll)
            {
                rollLine (random, p, Line::melody);
                juce::String text;
                for (const auto& n : p.lineNotes)
                    text << n.note << "@" << n.start << " ";
                lines.addIfNotAlreadyThere (text);
            }
            const auto lineMidi = lineToMidi (p, 100.0);
            int lineOns = 0;
            for (int e = 0; lineMidi.getTrack (0) != nullptr && e < lineMidi.getTrack (0)->getNumEvents(); ++e)
                lineOns += lineMidi.getTrack (0)->getEventPointer (e)->message.isNoteOn() ? 1 : 0;
            check (lines.size() >= 18 && lineOns == (int) p.lineNotes.size() && fileName (p, true).startsWith ("LAPiZ Melody"),
                   "every melody roll is different, and the melody saves as a MIDI file of its own");

            // Style and line come back with the project; Remove takes the line away.
            p.style = Style::pulse;
            Progression back;
            const bool read = fromXml (*toXml (p), back);
            bool same = read && back.style == Style::pulse && back.line == Line::melody && back.lineNotes.size() == p.lineNotes.size();
            for (size_t k = 0; same && k < p.lineNotes.size(); ++k)
                same = back.lineNotes[k].note == p.lineNotes[k].note && std::abs (back.lineNotes[k].start - p.lineNotes[k].start) < 1.0e-6;
            rollLine (random, p, Line::none);
            check (same && p.lineNotes.empty() && p.line == Line::none, "the style and the line are saved with the project, and the line can be removed");

            // Older projects (no style, no line) open as held chords.
            auto old = toXml (make (random));
            old->removeAttribute ("style");
            old->removeAttribute ("line");
            Progression oldBack;
            check (fromXml (*old, oldBack) && oldBack.style == Style::block && oldBack.line == Line::none,
                   "projects from before styles open as held chords");
        }

        // The processor: a new roll keeps the line, the style menu restyles what you have, and Play plays the line
        // on channel 2 so it never cuts a chord note short.
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            juce::Random random (91);
            processor.rollProgression (random, Mood::chill, 4, 4, Style::block);
            processor.rollLine (random, Line::melody);
            const auto firstChords = processor.getProgression().chords.size();
            processor.setProgressionStyle (Style::arp);
            const bool restyled = processor.getProgression().style == Style::arp && processor.getProgression().chords.size() == firstChords
                                  && processor.getProgressionCount() == 1;
            processor.rollProgression (random, Mood::chill, 4, 4, Style::pulse);
            const bool keptLine = processor.getProgression().line == Line::melody && ! processor.getProgression().lineNotes.empty()
                                  && processor.getProgression().style == Style::pulse;
            processor.backToProgression();
            const bool historyOk = processor.getProgression().style == Style::arp && processor.getProgression().line == Line::melody;
            check (restyled && keptLine && historyOk, "a new style changes the progression you have; new rolls keep your melody");

            auto& player = processor.getChordPlayer();
            juce::AudioBuffer<float> buffer (2, blockSize);
            int chordOns = 0, lineOns = 0;
            bool lineOnLineChannel = true;
            player.playAll();
            const int blocks = (int) (8.5 * testSampleRate) / blockSize; // 4 bars at 120 is 8 s
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (const auto meta : midi)
                {
                    const auto m = meta.getMessage();
                    if (m.isNoteOn())
                        (m.getChannel() == 2 ? lineOns : chordOns)++;
                }
            }
            int expectedLine = 0;
            for (const auto& n : processor.getProgression().lineNotes)
                expectedLine += n.start < 16.0 ? 1 : 0;
            bool allOff = true;
            for (int n = 0; n < 128; ++n)
                allOff = allOff && ! processor.getKeyboardState().isNoteOnForChannels (0xffff, n);
            lineOnLineChannel = lineOns == expectedLine;
            check (chordOns == (int) chordNotes (processor.getProgression()).size() && lineOnLineChannel && allOff && player.getPlayingChord() == -1,
                   "Play plays every note of the style and the melody, on time, and lets go of them all at the end");
        }
    }

    // ---- 1.12: Wave 2, Pitch Drop, Noise, Touch, LFO 2, Phaser, Shimmer and the safety limiter ----
    if (inThisPart())
    {
        using Settings = std::vector<Setting>;
        // Plays one note at the given velocity and returns the left channel.
        auto play = [] (const Settings& settings, int note, float velocity, float hold, float tail)
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            for (auto& s : settings)
                setParam (processor, s.first, s.second);
            std::vector<float> left;
            juce::AudioBuffer<float> buffer (2, blockSize);
            const int total = (int) ((hold + tail) * (float) testSampleRate), releaseAt = (int) (hold * (float) testSampleRate);
            for (int start = 0; start < total; start += blockSize)
            {
                juce::MidiBuffer midi;
                if (start == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, velocity), 0);
                if (releaseAt >= start && releaseAt < start + blockSize)
                    midi.addEvent (juce::MidiMessage::noteOff (1, note), releaseAt - start);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int i = 0; i < blockSize; ++i)
                    left.push_back (buffer.getSample (0, i));
            }
            return left;
        };
        auto rmsBetween = [] (const std::vector<float>& s, double from, double to)
        {
            double sum = 0.0;
            const size_t a = (size_t) (from * testSampleRate), b = std::min (s.size(), (size_t) (to * testSampleRate));
            for (size_t i = a; i < b; ++i)
                sum += (double) s[i] * s[i];
            return b > a ? std::sqrt (sum / (double) (b - a)) : 0.0;
        };
        auto differenceBetween = [] (const std::vector<float>& x, const std::vector<float>& y, double from, double to)
        {
            double sum = 0.0;
            const size_t a = (size_t) (from * testSampleRate), b = std::min (x.size(), (size_t) (to * testSampleRate));
            for (size_t i = a; i < b; ++i)
                sum += ((double) x[i] - y[i]) * ((double) x[i] - y[i]);
            return b > a ? std::sqrt (sum / (double) (b - a)) : 0.0;
        };
        auto finiteAndUnder = [] (const std::vector<float>& s)
        {
            bool ok = true;
            for (float v : s)
                ok = ok && std::isfinite (v) && std::abs (v) <= LapizAudioProcessor::outputCeiling + 1.0e-5f;
            return ok;
        };
        auto brightnessOf = [] (const std::vector<float>& s, double from, double to)
        {
            double sumSq = 0.0, diffSq = 0.0;
            const size_t a = (size_t) (from * testSampleRate) + 1, b = std::min (s.size(), (size_t) (to * testSampleRate));
            for (size_t i = a; i < b; ++i)
            {
                sumSq += (double) s[i] * s[i];
                diffSq += ((double) s[i] - s[i - 1]) * ((double) s[i] - s[i - 1]);
            }
            return sumSq > 0.0 ? std::sqrt (diffSq / sumSq) : 0.0;
        };

        // Off means off: their other knobs moved, but each one switched off, the sound is exactly as before 1.12.
        {
            const Settings base { { "position", 0.66f }, { "reverbOn", 1.0f }, { "chorusOn", 1.0f } };
            auto moved = base;
            for (Setting s : { Setting { "osc2Table", 5.0f }, Setting { "osc2Position", 0.7f }, Setting { "osc2Pitch", 7.0f },
                               Setting { "osc2Fine", 20.0f }, Setting { "pitchEnvTime", 0.5f }, Setting { "noiseColor", 0.1f },
                               Setting { "noiseFade", 0.3f }, Setting { "lfo2Target", 3.0f }, Setting { "lfo2Rate", 5.0f },
                               Setting { "phaserRate", 2.0f }, Setting { "phaserDepth", 1.0f }, Setting { "phaserMix", 1.0f } })
                moved.push_back (s);
            const auto plain = play (base, noteA3, 0.8f, 0.5f, 0.5f), withKnobs = play (moved, noteA3, 0.8f, 0.5f, 0.5f);
            check (plain == withKnobs, "with Wave 2, Pitch Drop, Noise, Touch, LFO 2, Phaser and Shimmer off, a sound plays exactly as before");
        }

        // Wave 2
        {
            const Settings sine { { "position", 0.0f } };
            const auto alone = play (sine, noteA3, 0.8f, 0.6f, 0.2f);
            const auto octave = play ({ { "position", 0.0f }, { "osc2Level", 1.0f }, { "osc2Pitch", 12.0f } }, noteA3, 0.8f, 0.6f, 0.2f);
            const auto crushed = play ({ { "position", 0.0f }, { "osc2Level", 1.0f }, { "osc2Table", 7.0f }, { "osc2Position", 1.0f } },
                                       noteA3, 0.8f, 0.6f, 0.2f);
            const double level = rmsBetween (octave, 0.1, 0.5) / rmsBetween (alone, 0.1, 0.5);
            check (finiteAndUnder (octave) && level > 0.7 && level < 1.4,
                   "Wave 2 layers a second wave, and the two together are about as loud as one (" + juce::String (level, 2) + "x)");
            const double lift = brightnessOf (octave, 0.1, 0.5) / brightnessOf (alone, 0.1, 0.5);
            check (lift > 1.4, "Wave 2 an octave up adds the higher pitch (" + juce::String (lift, 2) + "x as bright; 1.58x expected)");
            check (brightnessOf (crushed, 0.1, 0.5) > 2.0 * brightnessOf (alone, 0.1, 0.5), "Wave 2 can play another built-in table");
        }

        // Pitch Drop: starts an octave up and lands on the key.
        {
            const auto drop = renderWheels ({ { "pitchEnvAmount", 12.0f }, { "pitchEnvTime", 0.4f } }, noteA3, 0.8f, 2, 0,
                                            [] (int, juce::MidiBuffer&) {});
            const double early = frequencyBetween (drop, 0.0, 0.03), late = frequencyBetween (drop, 0.5, 0.75);
            check (early > 380.0 && std::abs (late - 220.0) < 2.0,
                   "Pitch Drop starts the note higher and lands on its key (" + juce::String (early, 0) + " Hz, then "
                       + juce::String (late, 1) + " Hz)");
        }

        // Noise
        {
            const Settings sine { { "position", 0.0f } };
            const auto plain = play (sine, noteA3, 0.8f, 0.6f, 0.2f);
            const auto held = play ({ { "position", 0.0f }, { "noiseLevel", 0.5f } }, noteA3, 0.8f, 0.6f, 0.2f);
            const auto chiff = play ({ { "position", 0.0f }, { "noiseLevel", 0.5f }, { "noiseFade", 0.05f } }, noteA3, 0.8f, 0.6f, 0.2f);
            check (finiteAndUnder (held) && brightnessOf (held, 0.1, 0.5) > 2.0 * brightnessOf (plain, 0.1, 0.5),
                   "Noise adds breath and air to the note");
            const double start = differenceBetween (chiff, plain, 0.0, 0.03), later = differenceBetween (chiff, plain, 0.2, 0.5);
            check (start > 0.003 && later < 1.0e-4, "Noise with a short Fade is only a chiff at the start of the note (" + juce::String (start, 4)
                                                       + " at the start, " + juce::String (later, 6) + " later)");
        }

        // Touch
        {
            const Settings touchy { { "position", 0.66f }, { "cutoff", 800.0f }, { "velBright", 1.0f } },
                           plain { { "position", 0.66f }, { "cutoff", 800.0f } };
            const double hard = brightnessOf (play (touchy, noteA3, 1.0f, 0.5f, 0.1f), 0.1, 0.45);
            const double soft = brightnessOf (play (touchy, noteA3, 0.3f, 0.5f, 0.1f), 0.1, 0.45);
            const double hardPlain = brightnessOf (play (plain, noteA3, 1.0f, 0.5f, 0.1f), 0.1, 0.45);
            const double softPlain = brightnessOf (play (plain, noteA3, 0.3f, 0.5f, 0.1f), 0.1, 0.45);
            check (hard > 1.3 * soft && std::abs (hardPlain - softPlain) < 0.02 * hardPlain,
                   "Touch makes harder notes brighter, and does nothing when it's off (" + juce::String (hard / soft, 2) + "x; off "
                       + juce::String (hardPlain / softPlain, 3) + "x)");
        }

        // LFO 2: a tremolo, even with LFO 1 busy elsewhere.
        {
            const auto wobbly = play ({ { "position", 0.0f }, { "lfo2Target", 2.0f }, { "lfo2Amount", 1.0f }, { "lfo2Sync", 0.0f },
                                        { "lfo2Rate", 4.0f }, { "lfoTarget", 1.0f }, { "lfoAmount", 0.3f } },
                                      noteA3, 0.8f, 1.2f, 0.1f);
            double quietest = 1.0e9, loudest = 0.0;
            for (double t = 0.2; t < 1.1; t += 0.02)
            {
                const double r = rmsBetween (wobbly, t, t + 0.02);
                quietest = std::min (quietest, r);
                loudest = std::max (loudest, r);
            }
            check (loudest > 3.0 * quietest, "LFO 2 moves its own control (a tremolo here), next to LFO 1");
        }

        // Phaser
        {
            const Settings saw { { "position", 0.66f } };
            const auto dry = play (saw, noteA3, 0.8f, 0.8f, 0.2f);
            const auto phased = play ({ { "position", 0.66f }, { "phaserOn", 1.0f } }, noteA3, 0.8f, 0.8f, 0.2f);
            const double level = rmsBetween (phased, 0.1, 0.7) / rmsBetween (dry, 0.1, 0.7);
            check (finiteAndUnder (phased) && differenceBetween (phased, dry, 0.1, 0.7) > 0.02 && level > 0.5 && level < 1.5,
                   "the Phaser sweeps the sound without making it much louder or quieter (" + juce::String (level, 2) + "x)");
        }

        // Shimmer: a brighter tail that still dies away.
        {
            const Settings hall { { "position", 0.0f }, { "reverbOn", 1.0f }, { "reverbSize", 0.95f }, { "reverbMix", 0.6f } };
            auto shimmering = hall;
            shimmering.push_back ({ "reverbShimmer", 1.0f });
            const auto plain = play (hall, noteA3, 0.5f, 0.5f, 9.0f), shimmer = play (shimmering, noteA3, 0.5f, 0.5f, 9.0f);
            const double tailBright = brightnessOf (shimmer, 1.0, 2.0), plainBright = brightnessOf (plain, 1.0, 2.0);
            const double soon = rmsBetween (shimmer, 1.0, 1.5), last = rmsBetween (shimmer, 9.0, 9.5);
            check (finiteAndUnder (shimmer) && tailBright > 1.3 * plainBright,
                   "Shimmer makes the reverb's tail ring an octave higher (" + juce::String (tailBright / plainBright, 2) + "x as bright)");
            check (last < 0.25 * soon, "a shimmering tail dies away instead of building up (" + juce::String (last / juce::jmax (1.0e-9, soon), 3) + ")");
        }

        // The safety limiter: the loudest sound LAPiZ can make stays under the ceiling.
        {
            LapizAudioProcessor processor;
            processor.setPlayConfigDetails (0, 2, testSampleRate, blockSize);
            processor.prepareToPlay (testSampleRate, blockSize);
            for (Setting s : { Setting { "volume", 1.0f }, Setting { "unisonVoices", 8.0f }, Setting { "osc2Level", 1.0f },
                               Setting { "sub", 1.0f }, Setting { "position", 0.66f },
                               Setting { "noiseLevel", 1.0f },
                               Setting { "pitchEnvAmount", 48.0f }, Setting { "reverbOn", 1.0f }, Setting { "reverbMix", 1.0f },
                               Setting { "reverbShimmer", 1.0f }, Setting { "delayOn", 1.0f }, Setting { "delayFeedback", 0.9f },
                               Setting { "delayMix", 1.0f } })
                setParam (processor, s.first, s.second);
            juce::AudioBuffer<float> buffer (2, blockSize);
            float peak = 0.0f;
            bool finite = true;
            for (int b = 0; b < (int) (3.0 * testSampleRate) / blockSize; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0)
                    for (int note : { 36, 43, 48, 52, 55, 60, 64, 67 })
                        midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
                buffer.clear();
                processor.processBlock (buffer, midi);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < blockSize; ++i)
                    {
                        const float v = buffer.getSample (c, i);
                        finite = finite && std::isfinite (v);
                        peak = std::max (peak, std::abs (v));
                    }
            }
            // (Without the limiter this goes well over 1: the peak landing right at the ceiling shows it was needed.)
            check (finite && peak <= LapizAudioProcessor::outputCeiling + 1.0e-5f && peak > 0.9f,
                   "the safety limiter keeps even the loudest sound under " + juce::String (LapizAudioProcessor::outputCeiling, 3)
                       + " (peak " + juce::String (peak, 3) + ")");
        }

        // The die uses all of it, and every roll still plays safely.
        {
            int layered = 0, dropped = 0, noisy = 0, touched = 0, lfo2 = 0, phased = 0, shimmered = 0;
            for (int seed = 1; seed <= 400; ++seed)
            {
                juce::Random random (seed);
                const auto sound = Surprise::make (random);
                for (auto& [id, value] : sound.settings)
                {
                    layered += id == "osc2Level" ? 1 : 0;
                    dropped += id == "pitchEnvAmount" ? 1 : 0;
                    noisy += id == "noiseLevel" ? 1 : 0;
                    touched += id == "velBright" ? 1 : 0;
                    lfo2 += id == "lfo2Amount" ? 1 : 0;
                    phased += id == "phaserOn" ? 1 : 0;
                    shimmered += id == "reverbShimmer" ? 1 : 0;
                }
            }
            check (layered > 40 && dropped > 15 && noisy > 40 && touched > 30 && lfo2 > 30 && phased > 20 && shimmered > 30,
                   "the die uses the new sounds in its rolls (of 400: " + juce::String (layered) + " Wave 2, " + juce::String (dropped)
                       + " Pitch Drop, " + juce::String (noisy) + " Noise, " + juce::String (touched) + " Touch, " + juce::String (lfo2)
                       + " LFO 2, " + juce::String (phased) + " Phaser, " + juce::String (shimmered) + " Shimmer)");
        }

        // Share codes carry the new controls.
        {
            LapizAudioProcessor from, to;
            for (Setting s : { Setting { "osc2Level", 0.6f }, Setting { "osc2Table", 3.0f }, Setting { "osc2Pitch", 7.0f },
                               Setting { "pitchEnvAmount", 18.0f }, Setting { "noiseLevel", 0.3f }, Setting { "lfo2Amount", 0.4f },
                               Setting { "phaserOn", 1.0f }, Setting { "reverbShimmer", 0.5f }, Setting { "velBright", 0.5f } })
                setParam (from, s.first, s.second);
            const bool loaded = to.loadShareCode (from.getShareCode());
            bool same = true;
            for (auto* id : { "osc2Level", "osc2Table", "osc2Pitch", "pitchEnvAmount", "noiseLevel", "lfo2Amount", "phaserOn",
                              "reverbShimmer", "velBright" })
                same = same && std::abs (from.getState().getParameter (id)->getValue() - to.getState().getParameter (id)->getValue()) < 1.0e-3f;
            check (loaded && same, "a share code carries Wave 2, Pitch Drop, Noise, Touch, LFO 2, the Phaser and Shimmer");
        }
    }

    // ---- Updates ----
    if (inThisPart())
    {
        using namespace UpdateLogic;
        check (isNewer ("1.2.0", "1.1.0") && isNewer ("v1.10", "1.9.0") && isNewer ("2.0", "1.99.99"),
               "a later version counts as newer (including 1.10 after 1.9)");
        check (! isNewer ("1.1.0", "1.1.0") && ! isNewer ("v1.1", "1.1.0") && ! isNewer ("1.0.9", "1.1.0"),
               "the same or an earlier version doesn't count as newer");
        check (! isNewer ("", "1.0.0") && ! isNewer ("1.2.x", "1.0.0") && ! isNewer ("banana", "1.0.0"),
               "an unreadable version is never treated as newer");
        check (later ("1.2.0", "1.10.0") == "1.10.0" && later ("", "1.1.0") == "1.1.0", "the later of two versions is picked");

        const juce::String hash = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789ABCDEF";
        const auto good = parseManifest (R"({"version": "1.2.0", "url": "https://github.com/callofguns/HELiX-LAPiZ/releases/download/v1.2.0/LAPiZ-1.2.0-update.zip", "sha256": ")" + hash + "\"}");
        check (good.has_value() && good->version == "1.2.0" && good->sha256 == hash.toLowerCase(), "a correct update.json is read");

        auto manifestWith = [&hash] (const juce::String& url, const juce::String& sha)
        {
            return parseManifest ("{\"version\": \"1.2.0\", \"url\": \"" + url + "\", \"sha256\": \"" + sha + "\"}").has_value();
        };
        check (! manifestWith ("https://example.com/LAPiZ.zip", hash)
                   && ! manifestWith ("http://github.com/callofguns/HELiX-LAPiZ/releases/download/v1.2.0/u.zip", hash)
                   && ! manifestWith ("https://github.com/callofguns/HELiX-LAPiZ/releases/download/../../evil/u.zip", hash)
                   && ! manifestWith ("https://github.com/callofguns/HELiX-LAPiZ/releases/download/v1.2.0/u.exe", hash),
               "update.json is refused unless the download is a zip from this repository's releases");
        check (! manifestWith ("https://github.com/callofguns/HELiX-LAPiZ/releases/download/v1.2.0/u.zip", "abc")
                   && ! parseManifest ("not json").has_value(),
               "update.json is refused if the checksum is missing or the file is garbled");
    }

    std::cout << (failures == 0 ? "\nAll checks passed." : "\nSome checks FAILED.") << std::endl;
    return failures;
}
