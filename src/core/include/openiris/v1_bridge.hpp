// Step 2 of the move to the output store (PLUGINS-SPEC 3.10): plugins write the frame's sample
// block, while the consumers (recorder, remote clients, shared memory, the interface) still read
// v1's Sample structure. This fills one from the other. It goes away in step 4, once the consumers
// read the block through the field table.
#pragma once

#include "openiris/output_store.hpp"
#include "openiris/sample.hpp"

namespace oi {

/// v1's Sample from a block: timing, each eye's view, and every output v1 has a field for.
void fill_v1_sample(const SampleBlock& block, Sample& sample);

}  // namespace oi
