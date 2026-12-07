#pragma once

#include "Types.h"

namespace bf
{

enum DrumVoice { kick = 0, snare, hatClosed, hatOpen, rim, numDrumVoices };

struct DrumHit
{
    double time = 0;     // samples
    int voice = kick;
    float velocity = 1.0f;
};

/** Plays the user's own one-shots (BeatFlip has no built-in drum sounds).
    Every variation of a voice is used in turn (round robin); voices the kit lacks stay silent. */
class DrumKit
{
public:
    DrumKit() = default;                                   // silent
    DrumKit (const CustomKit& custom, double sampleRate);

    /** Name of a user kit id. */
    static juce::String kitName (int kitId);

    bool isEmpty() const;
    float defaultSwing() const noexcept { return swing; }
    float hatPan() const noexcept { return pan; }

    /** Renders hits into a stereo buffer (adds). */
    void render (const std::vector<DrumHit>& hits, juce::AudioBuffer<float>& out) const;

private:
    std::array<std::vector<juce::AudioBuffer<float>>, numDrumVoices> variations;
    float swing = 0.56f;
    float pan = 0.15f;
};

} // namespace bf
