#pragma once

#include "Types.h"

namespace bf
{

/** Names for GenParams::structure (index 0 = Auto). */
juce::StringArray structureNames();
/** Names for Groove (index 0 = Auto). */
juce::StringArray grooveNames();
/** Display names of the Lab parameters, in Lab order. */
juce::StringArray labNames();

/** Builds a beat from an analysed sample. Deterministic for the same analysis + params. */
std::unique_ptr<Render> generate (const Analysis& analysis, const GenParams& params, const ExitCheck& shouldExit);

} // namespace bf
