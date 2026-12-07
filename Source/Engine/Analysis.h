#pragma once

#include "Types.h"

namespace bf
{

/** Decodes an audio file, resamples it to engineRate and runs beat/bar analysis.
    minBpm: detected tempo is folded into [minBpm, 2 * minBpm).
    Returns nullptr and fills `error` on failure or when cancelled. */
std::unique_ptr<Analysis> loadAndAnalyse (const juce::File& file,
                                          juce::AudioFormatManager& formats,
                                          double engineRate,
                                          double minBpm,
                                          const ExitCheck& shouldExit,
                                          juce::String& error);

/** Runs the analysis on audio that is already decoded. */
std::unique_ptr<Analysis> analyse (const juce::AudioBuffer<float>& audio,
                                   double audioRate,
                                   double engineRate,
                                   double minBpm,
                                   const ExitCheck& shouldExit);

/** Resamples every channel of a buffer (Lagrange interpolation). */
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromRate, double toRate);

} // namespace bf
