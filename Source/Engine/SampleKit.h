#pragma once

#include "Types.h"

namespace bf
{

/** Finds clean kick / snare / hat / open hat / rim hits in a separated drum stem and cuts them
    out as one-shots (mono, peak-normalised). Voices that are not found stay empty. */
std::shared_ptr<SampleKitSounds> extractSampleKit (const juce::AudioBuffer<float>& drumStem, double sampleRate);

} // namespace bf
