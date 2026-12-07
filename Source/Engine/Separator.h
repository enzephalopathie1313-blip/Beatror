#pragma once

#include "Types.h"

namespace bf
{

/** AI stem separation (Demucs v4 "htdemucs" running on the CPU via demucs.cpp). */
namespace separator
{
    /** Name of the model file and where it can be downloaded. */
    juce::String modelFileName();
    juce::URL modelUrl();
    juce::int64 modelSizeBytes();

    /** Where a downloaded model is stored: <user app data>/BeatFlip/models/. */
    juce::File userModelFile();

    /** Looks for the model next to the plugin (bundle Resources), in the user folder and in
        $BEATFLIP_MODEL. Returns {} when it is not installed. */
    juce::File findModel();

    /** Cached stems of a sample (keyed by path, size and modification time). */
    std::shared_ptr<StemSet> loadCached (const juce::File& sample, juce::AudioFormatManager&);
    void saveCache (const juce::File& sample, const StemSet&);

    /** Runs the separation. audio may have any rate/channel count; the result is at audioRate.
        progress gets 0..1 and returns false to cancel. */
    std::shared_ptr<StemSet> separate (const juce::File& model,
                                       const juce::AudioBuffer<float>& audio, double audioRate,
                                       const std::function<bool (float)>& progress,
                                       juce::String& error);

    /** Returns a copy of the analysis that carries the stems and uses the drum stem for
        per-beat drum detection. */
    std::shared_ptr<const Analysis> attachStems (const Analysis&, std::shared_ptr<const StemSet>);
}

} // namespace bf
