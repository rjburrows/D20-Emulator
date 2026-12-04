#pragma once

#include "startup_devices.h"

#include <iomanip>
#include <iostream>
#include <string>

namespace d20 {

// JSON Lines are consumed by the native harness and can be captured for replay.
class BootTrace {
public:
    explicit BootTrace(bool enabled) : enabled_(enabled) {}

    void event(const char* board, const std::string& message, unsigned pc) const {
        if (!enabled_) return;
        std::cout << "{\"type\":\"event\",\"board\":" << std::quoted(board)
                  << ",\"message\":" << std::quoted(message) << ",\"pc\":" << pc << "}\n";
    }

    void state(std::uint64_t ticks, unsigned abPc, unsigned cPc, unsigned bank,
               unsigned abInstructions, unsigned cInstructions, unsigned abToC,
               unsigned cToAb, const StartupLcd& lcd, std::uint64_t timerOverflows = 0, unsigned timerInterrupts = 0,
               std::uint64_t csioCompletions = 0, unsigned csioInterrupts = 0, unsigned lcdDmaBytes = 0,
               std::uint64_t abTimerOverflows = 0, unsigned abTimerHandlers = 0,
               unsigned batteryAdc = 0, unsigned factoryInitializations = 0, bool warm = false, unsigned midiTxBytes = 0) const {
        if (!enabled_) return;
        std::cout << "{\"type\":\"state\",\"time_ms\":" << ticks / 12000
                  << ",\"ab_pc\":" << abPc << ",\"c_pc\":" << cPc << ",\"bank\":" << bank
                  << ",\"ab_instructions\":" << abInstructions << ",\"c_instructions\":" << cInstructions
                  << ",\"timer_overflows\":" << timerOverflows << ",\"timer_irqs\":" << timerInterrupts
                  << ",\"csio_completions\":" << csioCompletions << ",\"csio_irqs\":" << csioInterrupts
                  << ",\"ab_timer_overflows\":" << abTimerOverflows << ",\"ab_timer_handlers\":" << abTimerHandlers
                  << ",\"battery_adc\":" << batteryAdc << ",\"factory_initializations\":" << factoryInitializations
                  << ",\"warm_boot\":" << (warm ? "true" : "false")
                  << ",\"midi_tx_bytes\":" << midiTxBytes
                  << ",\"lcd_dma_bytes\":" << lcdDmaBytes
                  << ",\"ab_to_c\":" << abToC << ",\"c_to_ab\":" << cToAb << ",\"lcd\":[";
        for (unsigned row = 0; row < 2; ++row) {
            const auto text = lcd.row(row);
            for (unsigned col = 0; col < 16; ++col) {
                if (row || col) std::cout << ',';
                std::cout << unsigned(static_cast<Byte>(text[col]));
            }
        }
        std::cout << "],\"glyphs\":[";
        for (unsigned i = 0; i < 64; ++i) {
            if (i) std::cout << ',';
            std::cout << unsigned(lcd.characterRam()[i]);
        }
        std::cout << "]}\n" << std::flush;
    }

    void ready() const {
        if (enabled_) std::cout << "{\"type\":\"ready\",\"message\":\"Ready for panel input; machine state retained.\"}\n" << std::flush;
    }

    void end(const std::string& message) const {
        if (enabled_)
            std::cout << "{\"type\":\"end\",\"message\":" << std::quoted(message) << "}\n" << std::flush;
    }

private:
    bool enabled_;
};

} // namespace d20
