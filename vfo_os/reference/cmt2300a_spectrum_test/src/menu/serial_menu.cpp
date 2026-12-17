#include "menu/serial_menu.h"
#include "pico/stdlib.h"
#include "radio/cmt2300a_defs.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>

namespace menu {

static bool parse_uint(const char* str, uint32_t& val) {
    if (!str || !*str) return false;
    char* endptr = nullptr;
    int base = 10;
    if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X')) {
        base = 16;
    }
    unsigned long res = strtoul(str, &endptr, base);
    if (endptr == str) return false;
    val = static_cast<uint32_t>(res);
    return true;
}

static void dump_all_regs() {
    printf("\r\n--- CMT2300A Full Register Map (0x00 - 0x71) ---\r\n");
    printf("        00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F\r\n");
    printf("--------------------------------------------------------\r\n");
    for (uint8_t base = 0x00; base <= 0x70; base += 0x10) {
        printf("0x%02X:  ", base);
        for (uint8_t offset = 0; offset < 16; ++offset) {
            uint8_t addr = base + offset;
            if (addr > 0x71) {
                printf("   ");
            } else {
                printf("%02X ", CMT2300A_ReadReg(addr));
            }
            if (offset == 7) printf(" ");
        }
        printf("\r\n");
    }
    printf("--------------------------------------------------------\r\n");
}

static void dump_named_bank(const char* name, uint8_t start, uint8_t end) {
    printf("\r\n--- Bank: %s (0x%02X - 0x%02X) ---\r\n", name, start, end);
    for (uint16_t addr = start; addr <= end; ++addr) {
        if ((addr - start) % 8 == 0) {
            if (addr != start) printf("\r\n");
            printf("  [0x%02X]: ", addr);
        }
        printf("%02X ", CMT2300A_ReadReg(static_cast<uint8_t>(addr)));
    }
    printf("\r\n");
}

SerialMenu::SerialMenu(radio::SweepEngine& sweeper, ui::SpectrumUi& ui)
    : sweeper_(sweeper)
    , ui_(ui)
    , rx_idx_(0)
{
    rx_buf_[0] = '\0';
}

void SerialMenu::poll() {
    int ch = getchar_timeout_us(0);
    while (ch != PICO_ERROR_TIMEOUT) {
        char c = static_cast<char>(ch);

        if (c == '\r' || c == '\n') {
            if (rx_idx_ > 0) {
                rx_buf_[rx_idx_] = '\0';
                printf("\r\n");
                execute_command(rx_buf_);
                rx_idx_ = 0;
                printf("\r\nspec> ");
            } else {
                printf("\r\nspec> ");
            }
        } else if (c == '\b' || c == 0x7F) {
            if (rx_idx_ > 0) {
                rx_idx_--;
                rx_buf_[rx_idx_] = '\0';
                printf("\b \b");
            }
        } else if (c >= 32 && c <= 126) {
            if (rx_idx_ < CMD_BUF_LEN - 1) {
                rx_buf_[rx_idx_++] = c;
                putchar(c); // Echo
            }
        }

        ch = getchar_timeout_us(0);
    }
}

void SerialMenu::print_help() {
    printf("\r\n============================================================\r\n");
    printf("       CMT2300A Sub-GHz Spectrum Analyzer & Diagnostic CLI  \r\n");
    printf("============================================================\r\n");
    printf("Spectrum & Sweep Commands:\r\n");
    printf("  freq <start> <stop>       - Set sweep start/stop in MHz (e.g. freq 430 440)\r\n");
    printf("  center <mhz>              - Set center frequency (e.g. center 433.92)\r\n");
    printf("  span <mhz>                - Set span in MHz (e.g. span 10.0)\r\n");
    printf("  points <num>              - Set sweep points (e.g. 71, 142, 284)\r\n");
    printf("  rbw [50|100|200|500|auto] - Set Resolution Bandwidth (e.g. rbw 50 or rbw auto)\r\n");
    printf("  dwell <us>                - Set dwell time in us (e.g. dwell 400)\r\n");
    printf("  hop <fast|pll>            - Select hopping method (fast register or pll retune)\r\n");
    printf("  pause                     - Pause continuous RF sweep (frees chip for manual debug)\r\n");
    printf("  run                       - Resume continuous RF sweep\r\n");
    printf("  status                    - Show live status, FPS, and peak metrics\r\n");
    printf("  scheme <0-5>              - Color scheme (0:Amber .. 5:Cyberpunk)\r\n");
    printf("  softkeys <on|off>         - Toggle bottom 12px button bar\r\n");
    printf("\r\nReal-Time Hardware Diagnostic & Control Commands:\r\n");
    printf("  reset                     - Reset CMT2300A hardware and reload register banks\r\n");
    printf("  r <addr> [count]          - Read register in hex/dec (e.g. r 0x70 or r 0x18 8)\r\n");
    printf("  w <addr> <val>            - Write register in hex/dec (e.g. w 0x16 0x01)\r\n");
    printf("  dump [all|cmt|sys|rf|rate|bb|tx|ctl] - Dump register contents\r\n");
    printf("  mode <stby|rx|tx|sleep>   - Manually command chip state machine\r\n");
    printf("  tune <mhz>                - Park receiver at exact MHz, enter RX and read RSSI\r\n");
    printf("  rssi [count] [ms]         - Read real-time RSSI (0x70, 0x6F) once or stream N times\r\n");
    printf("  scan [start] [stop] [pts] - Perform one manual sweep and stream CSV data over serial\r\n");
    printf("  help or ?                 - Show this help menu\r\n");
    printf("============================================================\r\n");
}

void SerialMenu::print_status() {
    const auto& cfg = sweeper_.config();
    printf("\r\n--- Spectrum Analyzer Status ---\r\n");
    printf("  Sweep State:     %s\r\n", sweeper_.is_running() ? "RUNNING" : "PAUSED (Manual Mode)");
    printf("  Hardware Ready:  %s (%s)\r\n", sweeper_.is_ready() ? "YES" : "NO", sweeper_.error_message());
    printf("  Chip Mode:       %s (STA=0x%02X)\r\n", sweeper_.chip_status_str(), (unsigned)sweeper_.chip_status());
    printf("  Hopping Engine:  %s\r\n", sweeper_.is_fast_hopping_active() ? "FAST (Register Hopping)" : "PLL (Direct Synthesizer Retune)");
    printf("  Range:           %.3f MHz -> %.3f MHz\r\n", cfg.start_freq_mhz, cfg.stop_freq_mhz);
    printf("  Center / Span:   %.3f MHz / %.3f MHz\r\n", sweeper_.center_freq_mhz(), sweeper_.span_mhz());
    printf("  Points:          %u\r\n", (unsigned)cfg.num_points);
    printf("  Resolution BW:   %lu kHz (%s)\r\n",
           (unsigned long)(sweeper_.active_rbw_hz() / 1000),
           sweeper_.rbw_mode() == radio::RbwMode::AUTO ? "AUTO" : "MANUAL");
    printf("  Dwell Time:      %lu us\r\n", (unsigned long)cfg.dwell_us);
    printf("  Sweep Duration:  %lu us (~%.1f FPS)\r\n", (unsigned long)sweeper_.last_sweep_time_us(), sweeper_.actual_fps());
    printf("  Peak Signal:     %d dBm @ %.3f MHz\r\n", (int)sweeper_.peak_dbm(), sweeper_.peak_freq_mhz());
    printf("  Current Signal:  %d dBm (dbm_reg=0x%02X, code=0x%02X)\r\n",
           sweeper_.current_rssi_dbm(), (unsigned)sweeper_.raw_rssi_dbm_reg(), (unsigned)sweeper_.raw_rssi_code());
    printf("  Softkeys Bar:    %s (12px reserved)\r\n", ui_.show_softkeys() ? "ENABLED" : "DISABLED");
    printf("  Color Scheme:    #%u (%s)\r\n", (unsigned)ui_.color_scheme_index(), tft::SCHEMES[ui_.color_scheme_index()].name);
    printf("--------------------------------\r\n");
}

void SerialMenu::execute_command(char* cmd_line) {
    while (*cmd_line && isspace((unsigned char)*cmd_line)) {
        cmd_line++;
    }
    if (*cmd_line == '\0') return;

    char* token = strtok(cmd_line, " \t");
    if (!token) return;

    for (char* p = token; *p; ++p) *p = tolower((unsigned char)*p);

    if (strcmp(token, "help") == 0 || strcmp(token, "?") == 0) {
        print_help();
    } else if (strcmp(token, "status") == 0) {
        print_status();
    } else if (strcmp(token, "reset") == 0 || strcmp(token, "init") == 0) {
        sweeper_.set_running(false);
        printf("Resetting CMT2300A hardware and reloading register banks...\r\n");
        bool ok = sweeper_.init();
        printf("Result: %s\r\n", ok ? "SUCCESS (OK)" : "FAILED");
        printf("  Chip Detected:    %s\r\n", CMT2300A_IsExist() ? "YES" : "NO");
        printf("  Chip Status 0x61: 0x%02X (%s)\r\n", CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA), sweeper_.chip_status_str());
        printf("  (Continuous sweep is paused. Type 'run' to resume)\r\n");
    } else if (strcmp(token, "r") == 0 || strcmp(token, "read") == 0) {
        char* arg1 = strtok(nullptr, " \t");
        char* arg2 = strtok(nullptr, " \t");
        uint32_t addr = 0, count = 1;
        if (arg1 && parse_uint(arg1, addr)) {
            if (arg2) parse_uint(arg2, count);
            if (addr > 0x7F) {
                printf("ERR: addr must be <= 0x7F\r\n");
            } else if (count <= 1) {
                uint8_t val = CMT2300A_ReadReg(static_cast<uint8_t>(addr));
                char bin[9];
                for (int i = 7; i >= 0; --i) bin[7 - i] = (val & (1 << i)) ? '1' : '0';
                bin[8] = '\0';
                printf("REG[0x%02X] = 0x%02X (%3u decimal, 0b%s)\r\n", (unsigned)addr, (unsigned)val, (unsigned)val, bin);
            } else {
                printf("Reading %u registers from 0x%02X:\r\n", (unsigned)count, (unsigned)addr);
                for (uint32_t a = addr; a < addr + count && a <= 0x7F; ++a) {
                    uint8_t val = CMT2300A_ReadReg(static_cast<uint8_t>(a));
                    printf("  [0x%02X] = 0x%02X (%3u)\r\n", (unsigned)a, (unsigned)val, (unsigned)val);
                }
            }
        } else {
            printf("Usage: r <addr> [count] (e.g. r 0x70 or r 0x18 8)\r\n");
        }
    } else if (strcmp(token, "w") == 0 || strcmp(token, "write") == 0) {
        char* arg1 = strtok(nullptr, " \t");
        char* arg2 = strtok(nullptr, " \t");
        uint32_t addr = 0, val = 0;
        if (arg1 && arg2 && parse_uint(arg1, addr) && parse_uint(arg2, val)) {
            if (addr > 0x7F || val > 0xFF) {
                printf("ERR: addr must be <= 0x7F, val must be <= 0xFF\r\n");
            } else {
                sweeper_.set_running(false); // Pause auto sweep so it doesn't overwrite
                CMT2300A_WriteReg(static_cast<uint8_t>(addr), static_cast<uint8_t>(val));
                uint8_t rb = CMT2300A_ReadReg(static_cast<uint8_t>(addr));
                printf("OK: Wrote REG[0x%02X] = 0x%02X -> Readback: 0x%02X %s (Auto-sweep paused)\r\n",
                       (unsigned)addr, (unsigned)val, (unsigned)rb, (rb == val) ? "(OK)" : "(MISMATCH)");
            }
        } else {
            printf("Usage: w <addr> <val> (e.g. w 0x16 0x01 or w 0x60 0x05)\r\n");
        }
    } else if (strcmp(token, "dump") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            for (char* p = arg; *p; ++p) *p = tolower((unsigned char)*p);
            if (strcmp(arg, "cmt") == 0) dump_named_bank("CMT Bank", 0x00, 0x0B);
            else if (strcmp(arg, "sys") == 0) dump_named_bank("System Bank", 0x0C, 0x17);
            else if (strcmp(arg, "rf") == 0) dump_named_bank("Frequency Bank", 0x18, 0x1F);
            else if (strcmp(arg, "rate") == 0 || strcmp(arg, "fsk") == 0) dump_named_bank("Data Rate Bank", 0x20, 0x37);
            else if (strcmp(arg, "bb") == 0) dump_named_bank("Baseband Bank", 0x38, 0x54);
            else if (strcmp(arg, "tx") == 0) dump_named_bank("TX Bank", 0x55, 0x5F);
            else if (strcmp(arg, "ctl") == 0 || strcmp(arg, "control") == 0) dump_named_bank("Control Banks", 0x60, 0x71);
            else dump_all_regs();
        } else {
            dump_all_regs();
        }
    } else if (strcmp(token, "mode") == 0 || strcmp(token, "state") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            for (char* p = arg; *p; ++p) *p = tolower((unsigned char)*p);
            sweeper_.set_running(false); // Pause auto sweep
            bool ok = false;
            if (strcmp(arg, "stby") == 0) ok = CMT2300A_GoStby();
            else if (strcmp(arg, "rx") == 0) ok = CMT2300A_GoRx();
            else if (strcmp(arg, "tx") == 0) ok = CMT2300A_GoTx();
            else if (strcmp(arg, "sleep") == 0) ok = CMT2300A_GoSleep();
            else if (strcmp(arg, "rfs") == 0) ok = CMT2300A_GoRFS();
            else if (strcmp(arg, "tfs") == 0) ok = CMT2300A_GoTFS();
            else {
                printf("Usage: mode <stby|rx|tx|sleep|rfs|tfs>\r\n");
                return;
            }
            sleep_ms(2);
            uint8_t sta = CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA);
            printf("OK: Command 'GO_%s' sent. Result: %s. Current STA (0x61): 0x%02X (%s)\r\n",
                   arg, ok ? "OK" : "TIMEOUT", sta, sweeper_.chip_status_str());
        } else {
            uint8_t sta = CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA);
            printf("Current Chip State (0x61): 0x%02X (%s)\r\n", sta, sweeper_.chip_status_str());
        }
    } else if (strcmp(token, "tune") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            double f = atof(arg);
            sweeper_.set_running(false); // Pause auto sweep
            CMT2300A_GoStby();
            if (sweeper_.apply_base_pll_freq(f)) {
                CMT2300A_ClearInterruptFlags();
                CMT2300A_GoRx();
                sleep_ms(3);
                uint8_t sta = CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA);
                uint8_t dbm_reg = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM);
                uint8_t code = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE);
                printf("OK: Tuned to %.4f MHz (RX LO = %.4f MHz)\r\n", f, f + 0.2824);
                printf("  Chip Status (0x61): 0x%02X (%s)\r\n", sta, sweeper_.chip_status_str());
                printf("  RSSI: %d dBm (dbm_reg=0x%02X [%d dBm], code=0x%02X [%d dBm])\r\n",
                       (dbm_reg > 0) ? (int)dbm_reg - 128 : -128,
                       dbm_reg, (int)dbm_reg - 128, code, ((int)code / 2) - 128);
                printf("  (Auto-sweep is paused. Type 'run' to resume)\r\n");
            } else {
                printf("ERR: Failed to tune to %.4f MHz (out of supported bands)\r\n", f);
            }
        } else {
            printf("Usage: tune <mhz> (e.g. tune 433.92)\r\n");
        }
    } else if (strcmp(token, "rssi") == 0 || strcmp(token, "meas") == 0) {
        char* arg1 = strtok(nullptr, " \t");
        char* arg2 = strtok(nullptr, " \t");
        uint32_t count = 1, interval_ms = 50;
        if (arg1) parse_uint(arg1, count);
        if (arg2) parse_uint(arg2, interval_ms);

        if (count <= 1) {
            uint8_t sta = CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA);
            uint8_t dbm_reg = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM);
            uint8_t code = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE);
            printf("\r\n--- Real-Time RSSI Measurement ---\r\n");
            printf("  Chip Mode (0x61): 0x%02X (%s)\r\n", sta, sweeper_.chip_status_str());
            printf("  RSSI_DBM (0x70):  0x%02X (%3u -> %d dBm)\r\n", dbm_reg, (unsigned)dbm_reg, (int)dbm_reg - 128);
            printf("  RSSI_CODE (0x6F): 0x%02X (%3u -> %d dBm)\r\n", code, (unsigned)code, ((int)code / 2) - 128);
            printf("  Signal dBm:       %d dBm\r\n", (dbm_reg > 0 && dbm_reg < 0x7F) ? (int)dbm_reg - 128 : (code > 0 && code != 0x80) ? ((int)code / 2) - 128 : -128);
            printf("----------------------------------\r\n");
        } else {
            printf("Streaming %u RSSI samples (%lu ms interval)...\r\n", (unsigned)count, (unsigned long)interval_ms);
            printf("# i, timestamp_ms, status_0x61, dbm_reg_0x70, code_0x6F, calc_dbm\r\n");
            for (uint32_t i = 1; i <= count; ++i) {
                uint8_t sta = CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA);
                uint8_t dbm_reg = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM);
                uint8_t code = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE);
                int sig = (dbm_reg > 0 && dbm_reg < 0x7F) ? (int)dbm_reg - 128 : (code > 0 && code != 0x80) ? ((int)code / 2) - 128 : -128;
                printf("[%03u] %8lu ms | STA=0x%02X | DBM_REG=0x%02X (%4d dBm) | CODE=0x%02X (%4d dBm) -> %d dBm\r\n",
                       (unsigned)i, (unsigned long)to_ms_since_boot(get_absolute_time()),
                       sta, dbm_reg, (int)dbm_reg - 128, code, ((int)code / 2) - 128, sig);
                sleep_ms(interval_ms);
            }
        }
    } else if (strcmp(token, "scan") == 0) {
        char* arg1 = strtok(nullptr, " \t");
        char* arg2 = strtok(nullptr, " \t");
        char* arg3 = strtok(nullptr, " \t");
        double start_f = sweeper_.config().start_freq_mhz;
        double stop_f = sweeper_.config().stop_freq_mhz;
        uint32_t pts = 20; // default 20 points for quick serial scan
        if (arg1) start_f = atof(arg1);
        if (arg2) stop_f = atof(arg2);
        if (arg3) parse_uint(arg3, pts);

        if (start_f >= stop_f || pts < 2 || pts > 500) {
            printf("Usage: scan [start_mhz] [stop_mhz] [points] (e.g. scan 433.0 434.0 20)\r\n");
        } else {
            sweeper_.set_running(false);
            printf("# SCAN START: %.4f to %.4f MHz, %u points\r\n", start_f, stop_f, (unsigned)pts);
            printf("# freq_mhz,rssi_dbm,dbm_reg,code_reg,status\r\n");
            double step = (stop_f - start_f) / static_cast<double>(pts - 1);
            for (uint32_t i = 0; i < pts; ++i) {
                double f = start_f + static_cast<double>(i) * step;
                CMT2300A_GoStby();
                sweeper_.apply_base_pll_freq(f);
                CMT2300A_ClearInterruptFlags();
                CMT2300A_GoRx();
                sleep_us(sweeper_.config().dwell_us + 400);

                uint8_t sta = CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA);
                uint8_t dbm_reg = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM);
                uint8_t code = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE);
                int sig = (dbm_reg > 0 && dbm_reg < 0x7F) ? (int)dbm_reg - 128 : (code > 0 && code != 0x80) ? ((int)code / 2) - 128 : -128;

                printf("%.4f,%d,0x%02X,0x%02X,0x%02X\r\n", f, sig, dbm_reg, code, sta);
            }
            printf("# SCAN COMPLETE (Auto-sweep paused. Type 'run' to resume)\r\n");
        }
    } else if (strcmp(token, "regs") == 0) {
        printf("\r\n--- CMT2300A Register Diagnostic Dump ---\r\n");
        printf("  Chip Mode (0x61):      0x%02X (%s)\r\n", CMT2300A_ReadReg(CMT2300A_CUS_MODE_STA), sweeper_.chip_status_str());
        printf("  Mode Control (0x60):   0x%02X\r\n", CMT2300A_ReadReg(CMT2300A_CUS_MODE_CTL));
        printf("  RF Switch (0x66):      0x%02X (SWT1=%d, SWT2=%d)\r\n",
               CMT2300A_ReadReg(CMT2300A_CUS_INT1_CTL),
               (CMT2300A_ReadReg(CMT2300A_CUS_INT1_CTL) & CMT2300A_MASK_RF_SWT1_EN) ? 1 : 0,
               (CMT2300A_ReadReg(CMT2300A_CUS_INT1_CTL) & CMT2300A_MASK_RF_SWT2_EN) ? 1 : 0);
        printf("  FH Channel (0x63):     0x%02X (%u)\r\n", CMT2300A_ReadReg(CMT2300A_CUS_FREQ_CHNL), CMT2300A_ReadReg(CMT2300A_CUS_FREQ_CHNL));
        printf("  FH Step (0x64):        0x%02X (%u = %.2f kHz)\r\n",
               CMT2300A_ReadReg(CMT2300A_CUS_FREQ_OFS),
               CMT2300A_ReadReg(CMT2300A_CUS_FREQ_OFS),
               CMT2300A_ReadReg(CMT2300A_CUS_FREQ_OFS) * 2.5);
        printf("  RSSI DBM (0x70):       0x%02X (%d dBm)\r\n",
               CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM),
               (int)CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM) - 128);
        printf("  RSSI Code (0x6F):      0x%02X (%u)\r\n",
               CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE),
               (unsigned)CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE));
        printf("  CUS_SYS10 (0x15):      0x%02X\r\n", CMT2300A_ReadReg(CMT2300A_CUS_SYS10));
        printf("  CUS_SYS11 (0x16):      0x%02X (RSSI_DET_SEL=%u, AVG=%u)\r\n",
               CMT2300A_ReadReg(CMT2300A_CUS_SYS11),
               (CMT2300A_ReadReg(CMT2300A_CUS_SYS11) & CMT2300A_MASK_RSSI_DET_SEL) >> 3,
               CMT2300A_ReadReg(CMT2300A_CUS_SYS11) & CMT2300A_MASK_RSSI_AVG_MODE);
        printf("  CUS_PKT1 (0x38):       0x%02X (data_mode=%u)\r\n",
               CMT2300A_ReadReg(CMT2300A_CUS_PKT1),
               (CMT2300A_ReadReg(CMT2300A_CUS_PKT1) & CMT2300A_MASK_DATA_MODE) >> 4);
        printf("  RX LO 0x18..0x1B:     %02X %02X %02X %02X\r\n",
               CMT2300A_ReadReg(0x18), CMT2300A_ReadReg(0x19), CMT2300A_ReadReg(0x1A), CMT2300A_ReadReg(0x1B));
        printf("  TX LO 0x1C..0x1F:     %02X %02X %02X %02X\r\n",
               CMT2300A_ReadReg(0x1C), CMT2300A_ReadReg(0x1D), CMT2300A_ReadReg(0x1E), CMT2300A_ReadReg(0x1F));
        printf("-----------------------------------------\r\n");
    } else if (strcmp(token, "hop") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            for (char* p = arg; *p; ++p) *p = tolower((unsigned char)*p);
            if (strcmp(arg, "fast") == 0) {
                sweeper_.set_force_pll(false);
                printf("OK: Hopping mode set to FAST register hopping\r\n");
            } else if (strcmp(arg, "pll") == 0) {
                sweeper_.set_force_pll(true);
                printf("OK: Hopping mode set to direct PLL synthesizer retuning\r\n");
            } else {
                printf("Usage: hop <fast|pll>\r\n");
            }
        } else {
            printf("Current hopping mode: %s\r\n", sweeper_.is_fast_hopping_active() ? "FAST" : "PLL");
        }
    } else if (strcmp(token, "freq") == 0 || strcmp(token, "sweep") == 0) {
        char* arg1 = strtok(nullptr, " \t");
        char* arg2 = strtok(nullptr, " \t");
        if (arg1 && arg2) {
            double start_f = atof(arg1);
            double stop_f = atof(arg2);
            if (sweeper_.set_frequency_range(start_f, stop_f)) {
                printf("OK: Sweep set to %.3f - %.3f MHz\r\n", start_f, stop_f);
            } else {
                printf("ERR: Invalid frequency range (supported: 126 - 1020 MHz, start < stop)\r\n");
            }
        } else {
            printf("Usage: %s <start_mhz> <stop_mhz>\r\n", token);
        }
    } else if (strcmp(token, "center") == 0) {
        char* arg1 = strtok(nullptr, " \t");
        char* arg2 = strtok(nullptr, " \t");
        if (arg1) {
            double c = atof(arg1);
            double s = sweeper_.span_mhz();
            if (arg2) s = atof(arg2); // optional span parameter
            if (sweeper_.set_center_span(c, s)) {
                printf("OK: Center frequency set to %.3f MHz (Span: %.3f MHz: %.3f - %.3f MHz)\r\n",
                       c, sweeper_.span_mhz(), sweeper_.config().start_freq_mhz, sweeper_.config().stop_freq_mhz);
            } else {
                printf("ERR: %s\r\n", sweeper_.error_message());
            }
        } else {
            printf("Usage: center <mhz> [span_mhz] (e.g. center 130 or center 433.92 2.0)\r\n");
        }
    } else if (strcmp(token, "span") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            double s = atof(arg);
            if (sweeper_.set_center_span(sweeper_.center_freq_mhz(), s)) {
                printf("OK: Span set to %.3f MHz (%.3f - %.3f MHz)\r\n",
                       sweeper_.span_mhz(), sweeper_.config().start_freq_mhz, sweeper_.config().stop_freq_mhz);
            } else {
                printf("ERR: %s\r\n", sweeper_.error_message());
            }
        } else {
            printf("Usage: span <mhz>\r\n");
        }
    } else if (strcmp(token, "points") == 0 || strcmp(token, "pts") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            int pts = atoi(arg);
            if (sweeper_.set_points((uint16_t)pts)) {
                printf("OK: Points set to %d\r\n", pts);
            } else {
                printf("ERR: Points must be between 10 and %u\r\n", (unsigned)radio::MAX_SWEEP_POINTS);
            }
        } else {
            printf("Usage: points <num>\r\n");
        }
    } else if (strcmp(token, "dwell") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            int d = atoi(arg);
            if (sweeper_.set_dwell_us((uint32_t)d)) {
                printf("OK: Dwell time set to %d us\r\n", d);
            } else {
                printf("ERR: Dwell time must be >= 50 us\r\n");
            }
        } else {
            printf("Usage: dwell <us>\r\n");
        }
    } else if (strcmp(token, "rbw") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (!arg) {
            printf("RBW: %lu kHz (%s, active=%lu Hz)\r\n",
                   (unsigned long)(sweeper_.active_rbw_hz() / 1000),
                   sweeper_.rbw_mode() == radio::RbwMode::AUTO ? "AUTO" : "MANUAL",
                   (unsigned long)sweeper_.active_rbw_hz());
        } else {
            for (char* p = arg; *p; ++p) *p = tolower((unsigned char)*p);
            if (strcmp(arg, "auto") == 0) {
                sweeper_.set_rbw_auto();
                printf("OK: RBW set to AUTO (Active: %lu kHz)\r\n",
                       (unsigned long)(sweeper_.active_rbw_hz() / 1000));
            } else {
                uint32_t val = 0;
                unsigned long parsed = strtoul(arg, nullptr, 10);
                if (parsed == 50 || parsed == 100 || parsed == 200 || parsed == 500) {
                    val = parsed * 1000;
                } else if (parsed == 50000 || parsed == 100000 || parsed == 200000 || parsed == 500000) {
                    val = parsed;
                }
                if (val > 0 && sweeper_.set_rbw_manual(val)) {
                    printf("OK: RBW set to MANUAL %lu kHz\r\n", (unsigned long)(val / 1000));
                } else {
                    printf("ERR: Unsupported RBW '%s'. Valid options: 50, 100, 200, 500 (kHz) or auto\r\n", arg);
                }
            }
        }
    } else if (strcmp(token, "softkeys") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            for (char* p = arg; *p; ++p) *p = tolower((unsigned char)*p);
            if (strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0 || strcmp(arg, "true") == 0) {
                ui_.set_show_softkeys(true);
                printf("OK: Softkeys reserved region ON\r\n");
            } else if (strcmp(arg, "off") == 0 || strcmp(arg, "0") == 0 || strcmp(arg, "false") == 0) {
                ui_.set_show_softkeys(false);
                printf("OK: Softkeys reserved region OFF (full 76px chart)\r\n");
            } else {
                printf("Usage: softkeys <on|off>\r\n");
            }
        } else {
            bool next_state = !ui_.show_softkeys();
            ui_.set_show_softkeys(next_state);
            printf("OK: Softkeys toggled to %s\r\n", next_state ? "ON" : "OFF");
        }
    } else if (strcmp(token, "scheme") == 0 || strcmp(token, "palette") == 0) {
        char* arg = strtok(nullptr, " \t");
        if (arg) {
            int s = atoi(arg);
            if (s >= 0 && (size_t)s < tft::NUM_SCHEMES) {
                ui_.set_color_scheme((size_t)s);
                printf("OK: Color scheme set to #%d (%s)\r\n", s, tft::SCHEMES[s].name);
            } else {
                printf("ERR: Scheme index must be 0 to %u\r\n", (unsigned)(tft::NUM_SCHEMES - 1));
            }
        } else {
            printf("Available schemes:\r\n");
            for (size_t i = 0; i < tft::NUM_SCHEMES; ++i) {
                printf("  %u: %s\r\n", (unsigned)i, tft::SCHEMES[i].name);
            }
        }
    } else if (strcmp(token, "trace") == 0) {
        uint16_t n = sweeper_.point_count();
        const int8_t* data = sweeper_.rssi_data();
        printf("Current Frame Trace (%u points):\r\n", (unsigned)n);
        for (uint16_t i = 0; i < n; ++i) {
            printf("%d ", (int)data[i]);
            if ((i + 1) % 16 == 0) printf("\r\n");
        }
        printf("\r\n");
    } else if (strcmp(token, "pause") == 0 || strcmp(token, "stop") == 0) {
        sweeper_.set_running(false);
        printf("OK: Sweep PAUSED (Manual Diagnostic Mode)\r\n");
    } else if (strcmp(token, "run") == 0 || strcmp(token, "resume") == 0) {
        sweeper_.set_running(true);
        printf("OK: Sweep RUNNING\r\n");
    } else {
        printf("ERR: Unknown command '%s'. Type 'help' for instructions.\r\n", token);
    }
}

} // namespace menu
