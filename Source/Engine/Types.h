#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <map>
#include <vector>

namespace bf
{

//==============================================================================
/** AI-separated stems of a sample (stereo, same rate and length as Analysis::audio). */
struct StemSet
{
    enum Index { drums = 0, bass, other, vocals, numStems };
    std::array<juce::AudioBuffer<float>, numStems> stems;
    double sampleRate = 44100.0;
    static juce::String name (int i) { const char* n[] = { "drums", "bass", "other", "vocals" }; return n[i]; }
};

/** Drum one-shots cut from the sample's own drum stem (empty buffer = not found). */
struct SampleKitSounds
{
    std::array<juce::AudioBuffer<float>, 5> sounds;   // kick, snare, hatClosed, hatOpen, rim (mono)
    double sampleRate = 44100.0;
    int numFound() const { int n = 0; for (auto& s : sounds) if (s.getNumSamples() > 0) ++n; return n; }
};

/** A drum kit made of the user's own one-shots. Every voice can hold several variations
    (round robin). Voices without sounds fall back to a synthesised kit. */
struct CustomKit
{
    juce::String name;
    int id = 0;                                                        // stable: from the name
    std::array<std::vector<juce::AudioBuffer<float>>, 5> sounds;       // kick, snare, hat, open hat, rim (mono)
    double sampleRate = 44100.0;
    int numVoices() const { int n = 0; for (auto& v : sounds) if (! v.empty()) ++n; return n; }
};
using CustomKitList = std::vector<std::shared_ptr<const CustomKit>>;

//==============================================================================
/** Result of analysing a loaded sample: audio at the engine rate plus beat grid and features. */
struct Analysis
{
    juce::String name;          // file name without extension
    juce::File file;
    double sampleRate = 44100.0;
    juce::AudioBuffer<float> audio;   // stereo, at sampleRate

    double bpm = 0.0;                 // detected tempo (folded into the preferred range)
    std::vector<double> beats;        // beat positions in samples
    int downbeatPhase = 0;            // index of the first beat that starts a bar
    std::vector<int> barBeat;         // for every bar: index into beats of its first beat

    // per-beat features
    std::vector<std::array<float, 12>> beatChroma;
    std::vector<float> beatEnergy;    // RMS
    std::vector<float> beatDrumness;  // how much the sample already has drums on this beat (0..~1.5)

    std::shared_ptr<const StemSet> stems;              // null until separated
    std::shared_ptr<const SampleKitSounds> sampleKit;  // null until separated

    int numBars() const noexcept { return (int) barBeat.size(); }
};

//==============================================================================
enum class Mode      { beat = 0, chops = 1 };
enum class DrumsMode { kit = 0, breakbeat = 1, none = 2 };
enum class Groove    { autoPick = 0, straight, swing, lazy, drunk, numGrooves };
/** Which part of the sample is used (needs AI stems for anything but full). */
enum class Source    { autoPick = 0, full, noDrums, melody, vocals, numSources };

/** Experimental processing. Every value is 0..1 (0 = off). */
struct Lab
{
    float reverse = 0, stutter = 0, pitch = 0, granular = 0;
    float tapeStop = 0, crush = 0, wobble = 0, drumChaos = 0;

    static constexpr int numParams = 8;
    float& operator[] (int i) noexcept       { return (&reverse)[i]; }
    float  operator[] (int i) const noexcept { return (&reverse)[i]; }
    bool isActive() const noexcept { for (int i = 0; i < numParams; ++i) if ((*this)[i] > 0.001f) return true; return false; }
};

/** Everything that defines one generation. Together with the seeds it is fully deterministic. */
struct GenParams
{
    Mode mode = Mode::chops;   // chops = a real flip (pads + hook), beat = loops of the sample
    DrumsMode drums = DrumsMode::kit;
    int kit = 0;            // 0 = random among the user's kits, else a user kit id (>= 1000)
    int bpm = 0;            // 0 = detected tempo, -1 = host tempo (resolved before generating), else varispeed
    int loopBars = 0;       // 0 = auto, 1, 2 or 4
    int variation = 8;      // 0 = none, 4 or 8 (every Nth bar)
    int structure = 0;      // 0 = auto, see structureNames()
    int totalBars = 32;     // 16, 32 or 64
    bool stereo = true;
    int swing = 0;          // 0 = groove default, otherwise percent 50..66
    Groove groove = Groove::autoPick;
    Source source = Source::autoPick;
    float taste = 0.5f;     // how strongly learned preferences steer the automatic choices
    bool lowCut = true;     // high-pass the sample under the drums
    bool ducking = true;    // duck the sample with the kick
    float pitch = 0.0f;     // semitones, -12 .. +12, applied to the sample
    bool pitchKeepsTempo = false;   // false = TAPE (tempo follows the pitch, like a record), true = KEY
    Lab lab;

    juce::uint32 seed = 1;        // sample arrangement
    juce::uint32 drumSeed = 1;    // drum programming
    std::vector<int> avoidBars;   // source bars used by recent generations (novelty)

    /** Automatic choices the generator made (name -> option). Filled by the generator; when a
        stored beat is recalled they are replayed, so the result does not depend on the taste
        profile at recall time. */
    std::map<juce::String, int> decisions;

    juce::var toVar() const;
    static GenParams fromVar (const juce::var&);
};

struct Section
{
    char letter = 'A';
    int startBar = 0;
    int numBars = 8;
};

/** A slice of the source used in the arrangement. */
struct Chop
{
    double srcStart = 0;   // samples in Analysis::audio
    double srcLength = 0;  // samples in Analysis::audio
};

/** One placement of a chop on the output timeline. */
struct ChopUse
{
    int chop = 0;
    double outStart = 0;   // samples
    double outLength = 0;  // samples
};

struct DrumEvent
{
    double time = 0;  // samples
    int voice = 0;
    float velocity = 1.0f;
};

struct Render
{
    GenParams params;
    double sampleRate = 44100.0;
    double bpm = 0;
    int kit = 1;
    int numBars = 32;
    double samplesPerBeat = 0;
    juce::String grooveName, structure;

    juce::AudioBuffer<float> beat;      // full mix (drums at 0 dB), through the master bus
    float busDriveDb = 0.0f;            // drive of the master bus for this beat (see MasterBus)
    juce::AudioBuffer<float> noDrums;   // sample part only
    juce::AudioBuffer<float> drums;     // drums only (beat = noDrums + drums)
    juce::AudioBuffer<float> chops;     // every distinct chop, back to back

    std::vector<Section> sections;
    std::vector<Chop> chopList;
    std::vector<double> chopFileOffsets;   // start of every chop inside `chops`
    std::vector<ChopUse> uses;
    std::vector<DrumEvent> drumEvents;
    std::vector<int> usedSegmentBars;      // source bars of the section loops
    int numFxSlots = 0;                    // slots changed by the lab
    juce::String sourceName;
    juce::String pitchMode;                // "", "TAPE" or "KEY"
    bool noKit = false;                    // drums were asked for, but the user has no kit yet               // "Full", "No drums", ...

    juce::String sampleName;

    double samplesPerBar() const noexcept { return samplesPerBeat * 4.0; }
};

using ExitCheck = std::function<bool()>;

} // namespace bf
