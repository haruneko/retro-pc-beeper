#include "rpb/beeper.h"

#include <algorithm>

namespace rpb {

void Beeper::render(float* out, int numSamples) { std::fill_n(out, numSamples, 0.0f); }

}  // namespace rpb
