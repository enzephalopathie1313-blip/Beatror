#pragma once

#include "Types.h"

namespace bf
{

class Taste;

/** Names for GenParams::structure (index 0 = Auto). */
juce::StringArray structureNames();
/** Names for Groove (index 0 = Auto). */
juce::StringArray grooveNames();
/** Names for Source (index 0 = Auto). */
juce::StringArray sourceNames();
/** Names of the hat styles the drum programmer uses. */
juce::StringArray hatStyleNames();
/** Display names of the Lab parameters, in Lab order. */
juce::StringArray labNames();

/** LAB amount -> 0 (off), 1 (low), 2 (mid), 3 (high). */
int labBin (float amount);

/** Readable text for a decision/option pair, e.g. ("groove", 3) -> "Lazy groove". */
juce::String describeDecision (const juce::String& decision, int option);

/** Builds a beat from an analysed sample.
    Deterministic for the same analysis + params (+ the same taste profile). Automatic choices are
    stored in Render::params.decisions; userKits (the user's own drum kits, ids >= 1000) join the
    automatic kit choice and can be picked by id; when params.decisions is filled (recall), they are replayed
    instead of being chosen again, so a recalled beat never depends on the current taste. */
std::unique_ptr<Render> generate (const Analysis& analysis, const GenParams& params, const ExitCheck& shouldExit,
                                  const Taste* taste = nullptr, const CustomKitList* userKits = nullptr);

} // namespace bf
