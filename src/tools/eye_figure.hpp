// The eye model's figure for the documentation (PLUGINS-SPEC 8.5.3): `openiris2-render
// --eye-model-figure FILE` writes it as one SVG, from the code's own numbers.
#pragma once

#include <string>

namespace oi {

/// Writes the figure to `path` (docs/images/eye-model.svg); prints what it drew. 0 when written.
int write_eye_model_figure(const std::string& path);

}  // namespace oi
