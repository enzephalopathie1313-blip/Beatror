#pragma once

// Thin, Eigen-free interface to demucs.cpp for BeatFlip.
// Compiled into the separately optimised static library, so the plugin code never sees Eigen.

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bfdemucs
{

constexpr int sampleRate = 44100;
constexpr int numSources = 4;   // drums, bass, other, vocals (htdemucs 4-source model)

struct Model;

/** Loads a ggml htdemucs 4-source model. Returns nullptr and fills error on failure. */
std::shared_ptr<Model> loadModel (const std::string& utf8Path, std::string& error);

/** Progress callback: called from the calling thread with 0..1; return false to cancel. */
using Progress = std::function<bool (float)>;

/** Separates stereo audio at 44.1 kHz.
    out receives numSources * 2 planar channels: out[source * 2 + channel].
    Runs numThreads worker threads on overlapping segments. Returns false on error or cancel. */
bool separate (const Model& model,
               const float* left, const float* right, int numSamples,
               int numThreads,
               std::vector<std::vector<float>>& out,
               const Progress& progress,
               std::string& error);

} // namespace bfdemucs
