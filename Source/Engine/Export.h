#pragma once

#include "Types.h"

namespace bf
{

enum class Stem { beat = 0, noDrums, chops, chopsMidi };

juce::String stemLabel (Stem);

/** Writes a 24-bit WAV. Adds tempo (acid chunk) and optional cue markers. */
bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate,
               double bpm, int numBeats, const std::vector<double>& cuePoints = {});

/** MIDI file that plays the chops (note 60 + chop index) in arrangement order. */
bool writeChopsMidi (const juce::File& file, const Render& render);

/** Writes one stem of the render into the folder (overwrites). Returns the file or {} on failure. */
juce::File writeStem (const Render& render, Stem stem, const juce::File& folder, const juce::String& baseName);

} // namespace bf
