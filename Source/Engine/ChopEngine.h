#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

/** Real chopping, the way a beatmaker flips a record on an MPC:

    1. find the attacks (note / chord onsets) in a region of the sample,
    2. put the best of them on 4..8 pads: tonal, clearly different from each other, in key with the first one,
    3. play the pads in a short melodic rhythm (one or two bars) that repeats like a hook,
       every hit cut off by the next one (choke), so a new phrase comes out of the old record.

    Nothing here is random noise: rhythms come from a list of classic chop rhythms, pad order
    follows a melodic walk that keeps coming back to the home pad. */
namespace bf::chop
{

struct Onset
{
    double pos = 0;          // samples in the source
    float strength = 0;      // spectral flux peak, normalised 0..1
    float novelty = 0;       // how much the harmony changes here (0..1)
    std::array<float, 12> chroma {};   // harmony just after the onset
};

/** Onsets of the source between `from` and `to` (samples), with a little lead-in so a chop starts
    just before its attack. */
std::vector<Onset> detectOnsets (const juce::AudioBuffer<float>& src, double sampleRate, double from, double to);

struct Pad
{
    double start = 0;        // samples in the source
    double length = 0;       // natural length in the source (up to the next attack), samples
};

struct Hit
{
    int step = 0;            // 16th step inside the pattern
    int pad = 0;
    int lengthSteps = 1;     // until the next hit (choke)
};

struct Pattern
{
    std::vector<Pad> pads;
    std::vector<Hit> hits;
    int steps = 32;          // 16 steps per bar
    int home = 0;            // the pad the hook keeps coming back to
    juce::String rhythmName;
};

/** Pads and a hook rhythm from the onsets between regionStart and regionEnd.
    srcBeat = one beat of the source in samples. Returns an empty pattern if the region has
    too few attacks (the caller then plays it as a loop). */
Pattern makePattern (const std::vector<Onset>& onsets, double regionStart, double regionEnd,
                     double srcBeat, int bars, juce::Random& rng);

/** A second pattern on the same pads (for a B section): another rhythm, another start pad. */
Pattern variantOf (const Pattern& base, juce::Random& rng);

} // namespace bf::chop
