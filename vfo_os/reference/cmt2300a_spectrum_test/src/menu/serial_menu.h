#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "radio/sweep_engine.h"
#include "ui/spectrum_ui.h"

namespace menu {

class SerialMenu {
public:
    SerialMenu(radio::SweepEngine& sweeper, ui::SpectrumUi& ui);

    // Call periodically from main loop (non-blocking)
    void poll();

    // Print banner and help text to stdout
    void print_help();
    void print_status();

private:
    void execute_command(char* cmd_line);

    radio::SweepEngine& sweeper_;
    ui::SpectrumUi& ui_;

    static constexpr size_t CMD_BUF_LEN = 128;
    char rx_buf_[CMD_BUF_LEN];
    size_t rx_idx_ = 0;
};

} // namespace menu
