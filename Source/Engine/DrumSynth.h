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

/** A procedurally synthesised drum kit (no samples are shipped with the plugin). */
class DrumKit
{
public:
    DrumKit (int kitNumber, double sampleRate);

    static int numKits();
    static juce::String kitName (int kitNumber);

    const juce::AudioBuffer<float>& sound (int voice) const { return sounds[(size_t) voice]; }
    float defaultSwing() const noexcept { return swing; }
    float hatPan() const noexcept { return pan; }

    /** Renders hits into a stereo buffer (adds). */
    void render (const std::vector<DrumHit>& hits, juce::AudioBuffer<float>& out) const;

private:
    std::array<juce::AudioBuffer<float>, numDrumVoices> sounds;
    float swing = 0.55f;
    float pan = 0.15f;
};

} // namespace bf
