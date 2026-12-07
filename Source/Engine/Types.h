#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace bf
{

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
    std::vector<float> beatDrumness;  // normalised low-band onset strength (kick presence)

    int numBars() const noexcept { return (int) barBeat.size(); }
};

//==============================================================================
enum class Mode      { beat = 0, chops = 1 };
enum class DrumsMode { kit = 0, breakbeat = 1, none = 2 };

/** Everything that defines one generation. Together with the seed it is fully deterministic. */
struct GenParams
{
    Mode mode = Mode::beat;
    DrumsMode drums = DrumsMode::kit;
    int kit = 0;            // 0 = random, 1..numKits
    int bpm = 0;            // 0 = detected tempo, otherwise varispeed to this tempo
    int loopBars = 0;       // 0 = auto, 1, 2 or 4
    int variation = 8;      // 0 = none, 4 or 8 (every Nth bar)
    int structure = 0;      // 0 = auto, see Generator.cpp for the list
    int totalBars = 32;     // 16, 32 or 64
    bool stereo = true;
    int swing = 0;          // 0 = kit default, otherwise percent 50..66
    bool lowCut = true;     // high-pass the sample under the drums
    bool ducking = true;    // duck the sample with the kick
    juce::uint32 seed = 1;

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

struct Render
{
    GenParams params;
    double sampleRate = 44100.0;
    double bpm = 0;
    int kit = 1;
    int numBars = 32;
    double samplesPerBeat = 0;

    juce::AudioBuffer<float> beat;      // full mix
    juce::AudioBuffer<float> noDrums;   // sample part only
    juce::AudioBuffer<float> chops;     // every distinct chop, back to back

    std::vector<Section> sections;
    std::vector<Chop> chopList;
    std::vector<double> chopFileOffsets;   // start of every chop inside `chops`
    std::vector<ChopUse> uses;

    juce::String sampleName;

    double samplesPerBar() const noexcept { return samplesPerBeat * 4.0; }
};

using ExitCheck = std::function<bool()>;

} // namespace bf
