#pragma once

#include "Types.h"

namespace bf
{

/** The user's learned taste.

    Every automatic choice the generator makes (kit, groove, hat style, form, loop length,
    sample source, LAB levels, which bars of the sample) is a "decision" with a small set of
    options. For each option the profile keeps a Beta(pos, neg) belief that the user likes it.
    Feedback (stars, drags into the DAW, "nope", deletes, quick skips, re-rolls) adds evidence
    to the options that were used in that beat. When generating, options are drawn with
    Thompson sampling, so liked options come up more often, but nothing is ever ruled out. */
class Taste
{
public:
    struct Belief { float pos = 1.0f, neg = 1.0f; };

    /** Mean belief 0..1 (0.5 = no opinion). */
    float preference (const juce::String& decision, int option) const;

    /** Multiplier for an option's base weight: Thompson draw mapped through exp().
        amount 0 = no effect, 1 = strong. */
    float weight (const juce::String& decision, int option, float amount, juce::Random&) const;

    /** Which decisions a feedback applies to. */
    enum class Part { all, drums, sample };
    static bool isDrumDecision (const juce::String& decision);

    /** amount > 0 = liked, < 0 = disliked (about -1..1 per signal). */
    void reward (const std::map<juce::String, int>& decisions, float amount, Part = Part::all);

    /** Per-sample preference for regions of the source, -1..1. */
    float regionPreference (const juce::String& sampleKey, int startBar, int numBars) const;

    int getNumSignals() const noexcept { return signals; }
    void reset();

    /** Human-readable strongest likes (positive = likes, negative = dislikes). */
    struct Insight { juce::String text; float score; };
    std::vector<Insight> insights (int maxItems) const;

    juce::var toVar() const;
    void fromVar (const juce::var&);

private:
    std::map<juce::String, std::map<int, Belief>> table;
    std::map<juce::String, std::map<int, float>> regions;   // sample key -> bar -> score
    int signals = 0;
};

/** Beta(a, b) random draw. */
float betaSample (float a, float b, juce::Random&);

} // namespace bf
