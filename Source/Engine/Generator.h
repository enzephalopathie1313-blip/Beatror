#pragma once

#include "Types.h"

namespace bf
{

/** Names for GenParams::structure (index 0 = Auto). */
juce::StringArray structureNames();

/** Builds a beat from an analysed sample. Deterministic for the same analysis + params. */
std::unique_ptr<Render> generate (const Analysis& analysis, const GenParams& params, const ExitCheck& shouldExit);

} // namespace bf
