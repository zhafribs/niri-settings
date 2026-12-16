#pragma once

#include "core/backend.h"

namespace app {

  // Installs the runtime palette and the shared Noctalia style defaults.
  // The palette rendered by Noctalia's Umbriel template is shared by both
  // compositors so the window matches Noctalia Settings.
  void installPalette(const backend::State& state);

} // namespace app
