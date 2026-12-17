#pragma once

namespace vfo {

class AppController;

// Renders the synchronized ANSI/VT100 terminal representation of the active AppController screen
void render_tui_screen(AppController& app);

} // namespace vfo
